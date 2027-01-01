#!/usr/bin/env python3
"""Compile the voice code for a game and write its eboot.patch.

usage: build_patch.py EBOOT.elf [--log] [--elf OUT.elf]

EBOOT.elf is the decrypted program of a supported disc (trails-voice-cli eboot game.iso EBOOT.elf).
Needs psp-gcc and psp-nm from PSPDEV in PATH, or PSPDEV set.
--log builds a program that writes ms0:/VOICE_LOG.TXT. --elf also saves the patched program.
"""
import argparse, hashlib, os, struct, subprocess, tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
GAMES = {
    'fc': dict(
        md5='aa7ff94487bcf1ca587c0794a7ffdf4f',
        seg1=0x1FA140, seg1_size=0x2C98,            # data segment: address, bytes in the file
        base=0x220D00,                              # address of the new code: right after the game's zeroed data
        relocs=0x1FCEA0, relocs_size=0x8D558,
        stubs=0x1C8A9C, stubs_end=0x1C8C68,         # import table
        calls=dict(game_open_window=0xB7A9C, game_open_narration=0xBCD48, game_draw_text=0xB7A94,
                   game_clear_text=0xB82A0, game_play_sound=0x1AD54),
        # (address of a jal in the game, function it calls, hook that takes its place)
        hooks=[(0x10EC7C, 'game_open_window', 'h_chrtalk'), (0x10ED84, 'game_open_window', 'h_npctalk'),
               (0x10E6D8, 'game_open_narration', 'h_talk'), (0xB9E30, 'game_draw_text', 'h_draw'),
               (0xBA164, 'game_clear_text', 'h_clear'), (0xBB410, 'game_play_sound', 'h_advance'),
               (0xBB54C, 'game_play_sound', 'h_blip')],
        defines=['-DCHRTALK_SCRIPT=$s0', '-DWINDOW=$s2']),
    'sc': dict(
        md5='92f5e1d5a3c5b8d4640e4a7e12578ff1',
        seg1=0x266380, seg1_size=0x2F40,
        base=0x28D740,
        relocs=0x269380, relocs_size=0xB13D8,
        stubs=0x22781C, stubs_end=0x2279E8,
        calls=dict(game_open_window=0xE0620, game_open_narration=0xE3F4C, game_draw_text=0xE0618,
                   game_clear_text=0xE0EB4, game_play_sound=0x1F9A4),
        hooks=[(0x1644C4, 'game_open_window', 'h_chrtalk'), (0x1645D0, 'game_open_window', 'h_npctalk'),
               (0x163DF8, 'game_open_narration', 'h_talk'), (0xE1214, 'game_draw_text', 'h_draw'),
               (0xE13B4, 'game_clear_text', 'h_clear'), (0xE2DD8, 'game_play_sound', 'h_advance'),
               (0xE2F18, 'game_play_sound', 'h_blip')],
        defines=['-DCHRTALK_SCRIPT=$s2', '-DWINDOW=$s3']),
    # Japanese disc. The fan translations change the text in the program, so only the parts that matter are checked.
    '3rd': dict(
        md5='9e3f47e514a8e1d02b2200e0e4cf29ea',
        seg1=0x273C00, seg1_size=0x2EA8,
        base=0x29A7C0,
        relocs=0x276B70, relocs_size=0xB01B0,
        stubs=0x234FAC, stubs_end=0x235178,
        calls=dict(game_open_window=0xE9464, game_open_narration=0xEF044, game_draw_text=0xE945C,
                   game_clear_text=0xEBEF8, game_play_sound=0x2AB50),
        hooks=[(0x17A190, 'game_open_window', 'h_chrtalk'), (0x17A29C, 'game_open_window', 'h_npctalk'),
               (0x179ACC, 'game_open_narration', 'h_talk'), (0xEC2A4, 'game_draw_text', 'h_draw'),
               (0xEC4E0, 'game_clear_text', 'h_clear'), (0xEDC74, 'game_play_sound', 'h_advance'),
               (0xEDDB4, 'game_play_sound', 'h_blip')],
        defines=['-DCHRTALK_SCRIPT=$s2', '-DWINDOW=$s2', '-DBUFSZ=(768*1024)'],   # a voice of 86 seconds
        translated=True),
}
CODE = 0xC0            # file offset of address 0

# Firmware functions the game already imports, by NID.
IMPORTS = dict(
    k_AllocPart=0x237DBD4F, k_BlockAddr=0x9D9A5BA1, k_TotalFree=0xF919F628, k_CreateThread=0x446D8DE6,
    k_StartThread=0xF475845D, k_CreateSema=0xD6DA4BA1, k_SignalSema=0x3F53E640, k_WaitSema=0x4E3A1105,
    k_Open=0x109F50BC, k_Read=0x6A638D83, k_Write=0x42EC03AC, k_Close=0x810C4BC3, k_Lseek=0x27EB27B8,
    k_AtSet=0x7A20E7AF, k_AtDec=0x6A8C3CD5, k_AtRel=0x61EB33F5, k_ChReserve=0x5EC81C55, k_Out=0x13F592BC)
SCRIPT = '''ENTRY(h_chrtalk) SECTIONS { . = 0x%x;
  .voice : { *(.text*) *(.rodata*) *(.data*) *(.sdata*) *(.bss*) *(.sbss*) *(COMMON) . = ALIGN(64); }
  /DISCARD/ : { *(.reginfo) *(.MIPS.*) *(.pdr) *(.comment) *(.gnu*) *(.eh_frame) } }'''


def tool(name):
    root = os.environ.get('PSPDEV')
    return os.path.join(root, 'bin', name) if root else name


def compile_voice(game, symbols, log):
    """Return (linked bytes, [(address, relocation type)], symbol addresses)."""
    with tempfile.TemporaryDirectory() as tmp:
        script, out = os.path.join(tmp, 'voice.ld'), os.path.join(tmp, 'voice.elf')
        with open(script, 'w') as f:
            f.write(SCRIPT % game['base'])
        subprocess.run(
            [tool('psp-gcc'), '-O2', '-G0', '-ffreestanding', '-fno-builtin', '-nostdlib', '-nostartfiles', '-Wall',
             '-Wl,--emit-relocs', '-Wl,-T,' + script] + ['-Wl,--defsym=%s=0x%x' % x for x in symbols.items()]
            + game['defines'] + (['-DLOG'] if log else []) + ['voice.c', 'hooks.S', '-o', out], check=True, cwd=HERE)
        elf = open(out, 'rb').read()
        names = subprocess.run([tool('psp-nm'), out], check=True, capture_output=True, text=True).stdout
    addresses = {p[2]: int(p[0], 16) for p in map(str.split, names.splitlines()) if len(p) == 3}
    table, = struct.unpack_from('<I', elf, 32)
    count, strings = struct.unpack_from('<HH', elf, 48)
    sections = [struct.unpack_from('<10I', elf, table + 40 * i) for i in range(count)]
    base = sections[strings][4]
    code, relocs = b'', []
    for s in sections:
        name = elf[base + s[0]:elf.index(b'\0', base + s[0])].decode()
        if name == '.voice':
            assert s[3] == game['base']
            code = elf[s[4]:s[4] + s[5]]
        elif name == '.rel.voice':
            relocs = [struct.unpack_from('<II', elf, s[4] + 8 * i) for i in range(s[5] // 8)]
    # 32, 26, HI16 and LO16 are what the PSP loader handles; PC16 and NONE need nothing.
    assert all(i & 0xFF in (0, 2, 4, 5, 6, 10) for _, i in relocs)
    return code, [(o, i & 0xFF) for o, i in relocs if i & 0xFF in (2, 4, 5, 6)], addresses


def patch(game, src, log):
    d = bytearray(src)
    seg1, seg1_file, seg1_size = game['seg1'], game['seg1'] + CODE, game['seg1_size']
    relocs_at = game['relocs']
    imports, a = {}, game['stubs']
    while a < game['stubs_end']:
        _, _, _, size, _, functions, nids, first = struct.unpack_from('<IHHBBHII', d, CODE + a)
        for i in range(functions):
            imports[struct.unpack_from('<I', d, CODE + nids + 4 * i)[0]] = first + 8 * i
        a += max(size, 5) * 4
    code, relocs, addresses = compile_voice(game, {**{k: imports[n] for k, n in IMPORTS.items()}, **game['calls']}, log)

    for at, old, new in game['hooks']:
        assert struct.unpack_from('<I', d, CODE + at)[0] == 3 << 26 | game['calls'][old] >> 2, hex(at)
        struct.pack_into('<I', d, CODE + at, 3 << 26 | addresses[new] >> 2)

    # The data segment now also stores its zeroed part, followed by the new code.
    segment = bytes(d[seg1_file:seg1_file + seg1_size]) + bytes(game['base'] - seg1 - seg1_size) + code
    segment += bytes(-len(segment) % 16)
    extra = b''.join(struct.pack('<II', o - seg1, t | 1 << 8) for o, t in relocs)
    out = d[:seg1_file] + segment
    out += bytes(-len(out) % 16)
    new_relocs = len(out)
    old_end = relocs_at + game['relocs_size']
    out += d[relocs_at:old_end] + extra
    shift1, shift2 = new_relocs - relocs_at, len(out) - old_end
    out += d[old_end:]

    program, = struct.unpack_from('<I', d, 28)
    struct.pack_into('<II', out, program + 32 + 16, len(segment), len(segment))
    struct.pack_into('<I', out, program + 64 + 4, new_relocs)
    struct.pack_into('<I', out, program + 64 + 16, game['relocs_size'] + len(extra))
    sections, = struct.unpack_from('<I', d, 32)
    count, = struct.unpack_from('<H', d, 48)
    struct.pack_into('<I', out, 32, sections + shift2)
    for i in range(count):
        f = list(struct.unpack_from('<10I', d, sections + 40 * i))
        if f[4] >= old_end:
            f[4] += shift2
        elif f[4] >= relocs_at and f[1] != 8:
            if f[4] + f[5] == old_end:
                f[5] += len(extra)
            f[4] += shift1
        struct.pack_into('<10I', out, sections + shift2 + 40 * i, *f)
    return bytes(out)


def checks(game, src):
    """Parts of the program that must be the expected ones: [(start, end)]."""
    if not game.get('translated'):
        return [(0, len(src))]
    around = [a for a, _, _ in game['hooks']] + list(game['calls'].values())
    sections, = struct.unpack_from('<I', src, 32)
    return [(0, CODE + 0x24), (CODE + game['stubs'], CODE + game['stubs_end'])] \
        + [(CODE + a - 64, CODE + a + 64) for a in sorted(around)] + [(game['relocs'], len(src))]


def make_delta(src, out, parts):
    """Describe `out` as copies from `src` plus new bytes, so that no game code goes into the patch file."""
    # In a program that can have other text, a part can only be copied to its own place.
    index = {}
    if parts == [(0, len(src))]:
        for o in range(0, len(src) - 15, 4):
            index.setdefault(src[o:o + 16], o)
    else:
        for o in range(parts[-1][0], len(src) - 15, 4):
            index.setdefault(src[o:o + 16], o)
    ops, literal, i, guess = [], bytearray(), 0, 0

    def flush():
        nonlocal literal
        if literal:
            ops.append(struct.pack('<BI', 2, len(literal)) + bytes(literal))
            literal = bytearray()

    while i < len(out):
        zeros = i
        while zeros < len(out) and out[zeros] == 0:
            zeros += 1
        if zeros - i >= 64 and out[i:zeros] != src[i:zeros]:
            flush()
            ops.append(struct.pack('<BI', 3, zeros - i))
            i = zeros
            continue
        block = out[i:i + 16]
        o = i + guess if len(block) == 16 and src[max(i + guess, 0):i + guess + 16] == block else index.get(block)
        if o is None or len(block) < 16:
            literal.append(out[i])
            i += 1
            continue
        n = 16
        while i + n < len(out) and o + n < len(src) and out[i + n] == src[o + n]:
            n += 1
        flush()
        ops.append(struct.pack('<BII', 1, o, n))
        guess = o - i
        i += n
    flush()
    head = b'TSVP' + struct.pack('<III', len(src), len(out), len(parts))
    head += b''.join(struct.pack('<II', a, b) + hashlib.md5(src[a:b]).digest() for a, b in parts)
    return head + b''.join(ops) + b'\0', sum(len(o) - 5 for o in ops if o[0] == 2)


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument('eboot')
    p.add_argument('--log', action='store_true')
    p.add_argument('--elf')
    a = p.parse_args()
    src = open(a.eboot, 'rb').read()
    name = next((n for n, g in GAMES.items() if g['md5'] == hashlib.md5(src).hexdigest()), None)
    if not name:
        raise SystemExit('This is not the decrypted EBOOT of a supported game.')
    out = patch(GAMES[name], src, a.log)
    if a.elf:
        open(a.elf, 'wb').write(out)
    delta, new = make_delta(src, out, checks(GAMES[name], src))
    target = os.path.join(HERE, '..', name, 'eboot.patch')
    open(target, 'wb').write(delta)
    print(name + '/eboot.patch: %d bytes, %d of them new code and data' % (len(delta), new))


if __name__ == '__main__':
    main()
