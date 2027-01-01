# How it works

This describes Trails in the Sky FC, `ULUS10540`; the last sections have the differences in [SC](#trails-in-the-sky-sc) and in [the 3rd](#trails-in-the-sky-the-3rd). Addresses are relative to the start of the game program.

## Recognising a line

The game shows dialogue through three script commands: ChrTalk, NpcTalk and Talk (narration). The code in [`games/psp`](../games/psp) redirects the calls they make to open a window, and computes a 32-bit FNV-1a checksum of:

1. the text, up to its final zero, including the parameter byte that follows code `0x07` (color);
2. the position of the command in its script, two bytes, low byte first.

That key is looked up in a table inside `voice.pak`. The same method works with other text by building another table.

## Hooks

| Address | Original call | Purpose |
| --- | --- | --- |
| `0x10EC7C` | open window | ChrTalk: a line is about to open |
| `0x10ED84` | open window | NpcTalk: same |
| `0x10E6D8` | open narration | Talk: same |
| `0xB9E30` | draw text | First drawing starts the voice of page 1 |
| `0xBA164` | clear text | Next page |
| `0xBB410` | play sound | The player pressed advance: stop the voice |
| `0xBB54C` | play sound | Text sound, skipped on voiced pages |

## Playback

A thread reads one voice at a time from the disc, decodes it with the ATRAC3+ library that the game already loads, and plays it on its own audio channel. All firmware functions come from the game's own import table.

The new code goes right after the zeroed data of the program, whose data segment is extended. It needs about 3.5 MB of free memory to start, for the table, a 512 KB read buffer and some room to spare. The original game leaves only about 150 KB free, so the additional memory of the PSP-2000 and later is required. The tool sets `MEMSIZE = 1` in `PARAM.SFO`, which PPSSPP follows. ARK-4 and PRO only read that value for homebrew, so on a real PSP the user has to turn the memory on in the firmware settings. Without it the voices stay off and the game runs normally (checked at the start of the game on PPSSPP).

## voice.pak

All integers are little-endian and 32-bit unless noted.

| Part | Contents |
| --- | --- |
| Sector 0 | Magic `0x4B50565A`, voice count, line count, item count, index size, version (2), two zeros |
| Sector 1 | Lines: `{key, first item}`, sorted by key |
| | Voices: `{sector, size}`, count + 1 entries, entry 0 unused |
| | Items, 16-bit: voice numbers, `0xFFFF` ends a page, `0` ends the line |
| Then | The voices, each starting at a sector |

Voices are ATRAC3 LP4 (66 kbit/s, 44.1 kHz) in RIFF files. The sample count in the `fact` chunk must not exceed what the frames can give, or the firmware refuses the file with `0x80630008`.

## Battle voices

Battle voices are VAG files, found loose in `data/se`, inside the `.bcc` packs of `data/battle2`, and inside the packs stored in its `.bcm` maps. The tool replaces the 357 voices that differ between the languages and rebuilds the packs around them.

The recordings come from `ED6_DT1A`, the battle voice archive of the PC mod, whose file numbers match those of the PSP. They are resampled to 22.05 kHz. A `.bcc` pack has the file count four times, then `{name[16], offset, size, 0, 0}` for each file, then the files. Three of Joshua's entries (`ed6t1067` to `ed6t1069`) are empty in both the PC and US versions.

## Names and terms

[`games/fc/terms.tsv`](../games/fc/terms.tsv) lists the changes to 142 scripts and 7 text tables, with a checksum of each file before and after. It was made by comparing every line with the same line of the PC release and replacing only names, titles, ranks and misspelled words.

- A shorter text is filled with spaces up to its old length, so nothing else in the script moves.
- A longer text does not fit in its place. The dialogue command moves to an unused space or to the end of the script, followed by a jump back, and a jump takes its old place.
- The lines that change have a new key. The list has the old and new keys, and the tool adds the new ones to the table of `voice.pak`.

The game does not read these files from where they appear to be. Scripts come from the `.ccm` entry of each `data/map3` map, and tables from `data/first.dat` and the `joutyum.dat` pack inside it. The tool changes the loose files and the copies. `tool/src/falcom.cpp` has the container and compression formats.

Memory is tight in Grancel's East Block: the scripts of `t4101.map` take 174,222 bytes unpacked in the original, and 179,063 made the game stop. They must not grow. With the current list they are 3 bytes smaller, and no other map grows by more than 390 bytes.

## Disc image

The game opens most files by sector through its own table, `data.lst`, so the tool updates both that table and the ISO 9660 directories. Files that no longer fit in place move to the end of the image.

## Trails in the Sky SC

SC uses the same engine and the same method. Both discs (`NPUH10191` and `NPUH10197`) have the same game program, so they share one patch; `voice.pak` has only the lines of its disc, 21,019 and 17,864 of the 29,357.

| FC | SC |
| --- | --- |
| `0x10EC7C` | `0x1644C4` |
| `0x10ED84` | `0x1645D0` |
| `0x10E6D8` | `0x163DF8` |
| `0xB9E30` | `0xE1214` |
| `0xBA164` | `0xE13B4` |
| `0xBB410` | `0xE2DD8` |
| `0xBB54C` | `0xE2F18` |

- Files are in `data_sc`. Scripts exist only as `.bin` entries of the `data_sc/map4/*.mc1` packs, and the copies of the text tables are in `data_sc/start.dat` and `data_sc/map5/dt0001.dat`.
- The battle voices come from `ED6_DT37`, and the VAG files inside the battle packs are compressed.
- With the additional memory on, 33.6 MB were free in the opening, before the voice code took its 3.5 MB.

## Trails in the Sky the 3rd

The base is the Japanese disc, `ULJM05353`, which a fan translation can have changed. The program does not have the checksums of its lines: it reads the scripts of the chosen image and computes them.

[`games/3rd/lines.tsv`](../games/3rd/lines.tsv) has the position of each voiced command in the **Japanese** script. The English patch keeps every command in its place, as saves store script positions, and text that does not fit is moved. So at a known position there is one of these:

- the text command (`0x54`, `0x5B` or `0x5C`);
- a jump (`0x03`) to the text, later in the same script;
- a call (`0x05`, slot 6) to a function of `sub000.bin`, the shared script of the scene, in the scenes that reach 64 KB.

Then the text on the screen decides. The table also has a checksum of the letters of each line of the PC release. When the text found is another voiced line of that scene, its voice is used, because a few lines of the patch have the text of their neighbour; otherwise the position gives the voice, which works with any wording and with the Japanese text. Line breaks, punctuation and face codes are ignored.

A translation that moves the commands would need new positions; the program stops with a message when it finds less than 90% of the lines.

The table was made by aligning the PC scripts of the voice mod with the Japanese ones by their commands, text and face codes. The face codes of both versions are the same in 14,453 of the 14,456 lines where commands and text agree.

| FC | 3rd |
| --- | --- |
| `0x10EC7C` | `0x17A190` |
| `0x10ED84` | `0x17A29C` |
| `0x10E6D8` | `0x179ACC` |
| `0xB9E30` | `0xEC2A4` |
| `0xBA164` | `0xEC4E0` |
| `0xBB410` | `0xEDC74` |
| `0xBB54C` | `0xEDDB4` |

- The translation changes text inside the game program. `eboot.patch` copies every byte of the program except the hooks from the chosen image, and checks only the parts that it depends on.
- `EBOOT.BIN` is encrypted in the Japanese disc, and the program uses the plain copy in `BOOT.BIN`. The patch replaces `EBOOT.BIN` with a plain one.
- The read buffer has 768 KB, as one voice lasts 86 seconds. 33.6 MB were free in the opening, before the voice code took its memory.
