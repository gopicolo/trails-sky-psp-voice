# Third-party material

The project is distributed under the GNU GPL v3. It includes or uses the following work, each under its own terms.

| Component | Where | Use | License |
| --- | --- | --- | --- |
| [atracdenc](https://github.com/dcherednik/atracdenc) | `third_party/atracdenc` (submodule) | ATRAC3 encoder | LGPL 2.1 or later |
| KissFFT | inside atracdenc | Fourier transform | BSD |
| libkirk, from [PPSSPP](https://github.com/hrydgard/ppsspp) `f7a0120c` | `third_party/libkirk` | PSP cryptography | GPL 3 |
| PPSSPP `PrxDecrypter.cpp` | adapted in `tool/src/decrypt.cpp` | Program decryption | GPL 2 or later |
| [stb](https://github.com/nothings/stb) `21866938` | `third_party/stb` | Ogg Vorbis decoding, PNG icon | Public domain / MIT |
| [LZMA SDK](https://github.com/ip7z/7zip) 26.06 | `third_party/lzma` | Reading the voice archive | Public domain |
| [SoraVoice](https://github.com/ZhenjianYang/SoraVoice) | data in `games/fc/lines.tsv` | Voice numbering | GPL 3 |
| [SoraVoiceScripts](https://github.com/ZhenjianYang/SoraVoiceScripts) | data in `games/fc/lines.tsv` | Which voice belongs to which line | No license stated |

`lines.tsv` holds script names, positions, checksums and voice numbers. It has no game text.

`terms.tsv` holds the lines of dialogue and the table entries where a name or a term changes, with the wording of the PC release for those words. That text belongs to its owners.

`eboot.patch` holds only the compiled code of this project and instructions to copy the rest from the user's own disc.

## Not included

The games, their programs, text and audio are not in this repository and are not covered by its license. The cover picture `games/fc/cover.jpg` and the game scenes in the README video belong to their owners and are shown only to identify the game.
