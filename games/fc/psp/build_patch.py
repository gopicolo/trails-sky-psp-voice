#!/usr/bin/env python3
"""Compile the voice code and write ../eboot.patch.

usage: build_patch.py EBOOT.elf [--log] [--elf OUT.elf]

EBOOT.elf is the decrypted program of the US disc (trails-voice-cli eboot US.iso EBOOT.elf).
Needs psp-gcc and psp-nm from PSPDEV in PATH, or PSPDEV set.
--log builds a program that writes ms0:/VOICE_LOG.TXT. --elf also saves the patched program.
"""
import argparse, hashlib, os, struct, subprocess, tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
MD5 = 'aa7ff94487bcf1ca587c0794a7ffdf4f'
CODE = 0xC0            # file offset of address 0
SEG1 = 0x1FA140        # address of the data segment
SEG1_FILE, SEG1_SIZE = 0x1FA200, 0x2C98
BASE = 0x220D00        # address of the new code: right after the game's zeroed data
RELOCS, RELOCS_SIZE = 0x1FCEA0, 0x8D558
STUBS, STUBS_END = 0x1C8A9C, 0x1C8C68   # import table

# Firmware functions the game already imports, by NID.
IMPORTS = dict(
    k_AllocPart=0x237DBD4F, k_BlockAddr=0x9D9A5BA1, k_TotalFree=0xF919F628, k_CreateThread=0x446D8DE6,
    k_StartThread=0xF475845D, k_CreateSema=0xD6DA4BA1, k_SignalSema=0x3F53E640, k_WaitSema=0x4E3A1105,
    k_Open=0x109F50BC, k_Read=0x6A638D83, k_Write=0x42EC03AC, k_Close=0x810C4BC3, k_Lseek=0x27EB27B8,
    k_AtSet=0x7A20E7AF, k_AtDec=0x6A8C3CD5, k_AtRel=0x61EB33F5, k_ChReserve=0x5EC81C55, k_Out=0x13F592BC)
GAME = dict(game_open_window=0xB7A9C, game_open_narration=0xBCD48, game_draw_text=0xB7A94,
            game_clear_text=0xB82A0, game_play_sound=0x1AD54)
# (address of a jal in the game, function it calls, hook that takes its place)
HOOKS = [(0x10EC7C, 'game_open_window', 'h_chrtalk'), (0x10ED84, 'game_open_window', 'h_npctalk'),
         (0x10E6D8, 'game_open_narration', 'h_talk'), (0xB9E30, 'game_draw_text', 'h_draw'),
         (0xBA164, 'game_clear_text', 'h_clear'), (0xBB410, 'game_play_sound', 'h_advance'),
         (0xBB54C, 'game_play_sound', 'h_blip')]
SCRIPT = '''ENTRY(h_chrtalk) SECTIONS { . = 0x%x;
  .voice : { *(.text*) *(.rodata*) *(.data*) *(.sdata*) *(.bss*) *(.sbss*) *(COMMON) . = ALIGN(64); }
  /DISCARD/ : { *(.reginfo) *(.MIPS.*) *(.pdr) *(.comment) *(.gnu*) *(.eh_frame) } }''' % BASE


def tool(name):
    root = os.environ.get('PSPDEV')
    return os.path.join(root, 'bin', name) if root else name


def compile_voice(symbols, log):
    """Return (linked bytes, [(address, relocation type)], symbol addresses)."""
    with tempfile.TemporaryDirectory() as tmp:
        script, out = os.path.join(tmp, 'voice.ld'), os.path.join(tmp, 'voice.elf')
        with open(script, 'w') as f:
            f.write(SCRIPT)
        subprocess.run(
            [tool('psp-gcc'), '-O2', '-G0', '-ffreestanding', '-fno-builtin', '-nostdlib', '-nostartfiles', '-Wall',
             '-Wl,--emit-relocs', '-Wl,-T,' + script] + ['-Wl,--defsym=%s=0x%x' % x for x in symbols.items()]
            + (['-DLOG'] if log else []) + ['voice.c', 'hooks.S', '-o', out], check=True, cwd=HERE)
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
            assert s[3] == BASE
            code = elf[s[4]:s[4] + s[5]]
        elif name == '.rel.voice':
            relocs = [struct.unpack_from('<II', elf, s[4] + 8 * i) for i in range(s[5] // 8)]
    # 32, 26, HI16 and LO16 are what the PSP loader handles; PC16 and NONE need nothing.
    assert all(i & 0xFF in (0, 2, 4, 5, 6, 10) for _, i in relocs)
    return code, [(o, i & 0xFF) for o, i in relocs if i & 0xFF in (2, 4, 5, 6)], addresses


def patch(src, log):
    d = bytearray(src)
    imports, a = {}, STUBS
    while a < STUBS_END:
        _, _, _, size, _, functions, nids, first = struct.unpack_from('<IHHBBHII', d, CODE + a)
        for i in range(functions):
            imports[struct.unpack_from('<I', d, CODE + nids + 4 * i)[0]] = first + 8 * i
        a += max(size, 5) * 4
    code, relocs, addresses = compile_voice({**{k: imports[n] for k, n in IMPORTS.items()}, **GAME}, log)

    for at, old, new in HOOKS:
        assert struct.unpack_from('<I', d, CODE + at)[0] == 3 << 26 | GAME[old] >> 2, hex(at)
        struct.pack_into('<I', d, CODE + at, 3 << 26 | addresses[new] >> 2)

    # The data segment now also stores its zeroed part, followed by the new code.
    segment = bytes(d[SEG1_FILE:SEG1_FILE + SEG1_SIZE]) + bytes(BASE - SEG1 - SEG1_SIZE) + code
    segment += bytes(-len(segment) % 16)
    extra = b''.join(struct.pack('<II', o - SEG1, t | 1 << 8) for o, t in relocs)
    out = d[:SEG1_FILE] + segment
    out += bytes(-len(out) % 16)
    new_relocs = len(out)
    old_end = RELOCS + RELOCS_SIZE
    out += d[RELOCS:old_end] + extra
    shift1, shift2 = new_relocs - RELOCS, len(out) - old_end
    out += d[old_end:]

    program, = struct.unpack_from('<I', d, 28)
    struct.pack_into('<II', out, program + 32 + 16, len(segment), len(segment))
    struct.pack_into('<I', out, program + 64 + 4, new_relocs)
    struct.pack_into('<I', out, program + 64 + 16, RELOCS_SIZE + len(extra))
    sections, = struct.unpack_from('<I', d, 32)
    count, = struct.unpack_from('<H', d, 48)
    struct.pack_into('<I', out, 32, sections + shift2)
    for i in range(count):
        f = list(struct.unpack_from('<10I', d, sections + 40 * i))
        if f[4] >= old_end:
            f[4] += shift2
        elif f[4] >= RELOCS and f[1] != 8:
            if f[4] + f[5] == old_end:
                f[5] += len(extra)
            f[4] += shift1
        struct.pack_into('<10I', out, sections + shift2 + 40 * i, *f)
    return bytes(out)


def make_delta(src, out):
    """Describe `out` as copies from `src` plus new bytes, so that no game code goes into the patch file."""
    index = {}
    for o in range(0, len(src) - 15, 4):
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
        if zeros - i >= 64:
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
    head = b'TSVP' + struct.pack('<II', len(src), len(out)) + hashlib.md5(src).hexdigest().encode()
    return head + b''.join(ops) + b'\0', sum(len(o) - 5 for o in ops if o[0] == 2)


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument('eboot')
    p.add_argument('--log', action='store_true')
    p.add_argument('--elf')
    a = p.parse_args()
    src = open(a.eboot, 'rb').read()
    if hashlib.md5(src).hexdigest() != MD5:
        raise SystemExit('This is not the decrypted EBOOT of the US version (ULUS10540).')
    out = patch(src, a.log)
    if a.elf:
        open(a.elf, 'wb').write(out)
    delta, new = make_delta(src, out)
    target = os.path.join(HERE, '..', 'eboot.patch')
    open(target, 'wb').write(delta)
    print('eboot.patch: %d bytes, %d of them new code and data' % (len(delta), new))


if __name__ == '__main__':
    main()
