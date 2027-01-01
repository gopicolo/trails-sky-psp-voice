# Trails in the Sky PSP Voice

Japanese voice acting for the English PSP version of **The Legend of Heroes: Trails in the Sky**.

Story dialogue plays the voices of the *Sora no Kiseki Evolution* games (PS Vita), the same ones used by the PC voice mod, and battles use the Japanese battle voices of the PC mod. The English text can also be brought closer to the later PC release.

| Game | Disc | Status |
| --- | --- | --- |
| Trails in the Sky FC | `ULUS10540` | Working |
| Trails in the Sky SC | `NPUH10191`, `NPUH10197` | Beta |
| Trails in the Sky the 3rd | `ULJM05353` (Japanese) | Beta, needs the [English patch](#trails-in-the-sky-the-3rd) |

This repository has no audio and no game files, only the few lines of text that it corrects. The program builds the voiced ISO on your computer from your own copy of the game.

<img src="docs/images/window-fc.png" width="32%" alt="The program window with FC selected"> <img src="docs/images/window-sc.png" width="32%" alt="The program window with SC selected"> <img src="docs/images/window-3rd.png" width="32%" alt="The program window with the 3rd selected">

## What you need

- Your own ISO of the US version, unmodified; for SC, the ISOs of both discs; for the 3rd, your Japanese ISO with the English patch applied. CSO files must be converted to ISO first.
- Windows 7 or later, 64-bit. While it works it needs 4.5 GB of free disk space for FC and the 3rd, and 8 GB for SC. Each finished ISO has 2.2 to 2.4 GB.
- An Internet connection. The [dialogue](https://archive.org/details/trails-evo-voices) (FC 1.8 GB, SC 2.6 GB, the 3rd 1.5 GB) and battle ([FC](https://archive.org/details/trails-battle-voices-fc), [SC](https://archive.org/details/trails-battle-voices-sc); up to 100 MB) voices are downloaded from the Internet Archive, the same files that the PC voice mod uses.

You do not need the PC version of the games. If it is installed with the voice mod, the program finds it and skips the download.

## How to use

1. Download the program from the Releases page and extract it to a folder.
2. Open `TrailsVoice.exe`, choose the game at the top, and choose your ISO. For SC, the other disc is found by itself if it is in the same folder.
3. Click **Create the voiced ISO**. About 25,000 to 29,000 voices are converted for each disc, which took 30 minutes per disc on a 2-core computer; more cores make it faster. If the download stops, open the program again and it continues.

Your original ISOs are never changed.

If you already have a voiced ISO of FC or SC from an earlier version, choose it instead of the US one. Its voices are kept, so the program only updates the names, with no download, in a few minutes.

If the download is slow, get the files by hand: `fc.7z`, `sc.7z` or `3rd.7z` from the Voice Files link in the [Falcom Mod Compendium](https://github.com/Red-BY/FalcomModCompendium), and the battle voices from their page (`ED6_DT1A.dat` and `.dir` for FC, `ED6_DT37.dat` and `.dir` for SC; the 3rd does not need them). Put them next to the program.

## Trails in the Sky the 3rd

This game was never released in English on PSP. There is a [fan translation](https://gbatemp.net/threads/release-trails-in-the-sky-the-3rd-english-patch-translation-port.685900/) by TheGreatDS, based on the text of the PC release. It is a separate project, and it is not included here:

1. Apply the English patch to your Japanese ISO, as its author explains.
2. Choose the result in this program.

The Japanese ISO without a translation also works.

The text and the scenes stay exactly as they are in the translation. This program only adds the voices.

### When a new version of the patch comes out

It does not matter if the patch is updated, and you do not need a new version of this program. It does not include the translation or a list made for one version: it looks for the lines in the ISO that you choose.

1. Apply the new patch to your **Japanese** ISO, not to the one that already has voices.
2. Choose the result in this program.

Changes to the text, menus and images are fine. If an update ever reorganizes the game scripts, the program stops with a message instead of using wrong voices; please open an issue in that case. Tested with version 5.5.

Normal saves should keep working. Do not load a save state made with another version.

The battle voices of this disc are already Japanese. Please report translation mistakes and freezes that also happen without the voices to the author of the patch.

## Compatibility

**PPSSPP:** set *Settings > System > PSP model* to PSP-2000/3000. Trails in the Sky FC was played from start to finish on PPSSPP 2.0.1. If the game pauses for a moment when you advance the dialogue, your disk is slow to answer: close the game, turn on *Settings > System > Cache full ISO in RAM*, and open it again.

**PSP-2000, PSP-3000 and PSP Go:** the voices use the additional memory of these models, and custom firmware only gives it to a game ISO when you turn it on:

- **ARK-4:** set *Use Extra Memory* to *Forced* in the custom firmware settings, or add the line `ULUS10540, highmem, on` to its `SETTINGS.TXT` to turn it on for one game only (the IDs are in the table above).
- **PRO:** turn on *Force High Memory Layout* in the recovery menu.

Without it the game runs with no story voices.

**PS Vita, with Adrenaline:** it also runs PSP games without the additional memory unless you turn it on. Restart the game after changing it:

- **Adrenaline 8:** set *High memory layout* to *Force Stable* in the custom firmware settings or in the recovery menu. If the voices do not play, try *Force Max*.
- **Older versions:** turn on the option to force the high memory layout.

None of this has been **tested on real hardware yet**; reports are welcome.

**PSP-1000:** not supported, because it does not have the additional memory.

## Names and terms

This is for FC and SC. XSEED's PSP translation came first, and some names changed in the later PC release and the rest of the series. The program can use the newer ones, and does so unless you clear *Use the names of the PC version*:

| PSP | PC |
| --- | --- |
| Zane | Zin |
| Septillion | Sept-Terrion |
| His Excellency (Duke Dunan) | His Grace |
| Matilda | Mrs. Mao |
| Karen | Karin |
| Grand Chevalier | Divine Blade |
| full bracer | senior bracer |

It covers dialogue, name plates, quests, items and shops, and also includes military ranks, a few place names and some spelling mistakes. Sentences that were rewritten for the PC keep their PSP version.

## What is voiced

22,908 lines have a voice in FC, 29,357 in SC and 15,624 in the 3rd, across the prologue and all chapters. Lines that were not voiced in *Evolution* stay silent. The voices of the quizzes of the 3rd are not used.

If a line has the wrong voice, no voice, or the game stops, please [open an issue](../../issues/new/choose) with the place and the text of the line.

## Video

https://github.com/user-attachments/assets/ff8336ae-42a1-4bc2-bc88-d72a874c794b

[Watch the full opening on YouTube](https://youtu.be/3QZsoDIJFx8) (17 minutes).

## How it works

A small piece of code added to the game program recognises each line when its window opens and plays the matching recording from `PSP_GAME/USRDIR/voice.pak`. See [How it works](docs/how-it-works.md) and [Building from source](docs/building.md).

## Credits

- **Voice data and line identification:** the authors of the PC voice mod, [SoraVoice](https://github.com/ZhenjianYang/SoraVoice) and [SoraVoiceScripts](https://github.com/ZhenjianYang/SoraVoiceScripts). This project would not exist without their work.
- **sky-vc-upload**, who keeps the voice files at the Internet Archive.
- **[SkyInstaller](https://github.com/chyyran/skyinstaller)**, the PC mod installer that inspired this program, and the [Falcom Mod Compendium](https://github.com/Red-BY/FalcomModCompendium).
- **[atracdenc](https://github.com/dcherednik/atracdenc)**, the ATRAC3 encoder; **[PPSSPP](https://github.com/hrydgard/ppsspp)**, for testing and for the program decryption code; **[Aureole](https://github.com/Kyuuhachi/Aureole)** and **[EDDecompiler](https://github.com/ZhenjianYang/EDDecompiler)**, for the script format of the 3rd; **[stb](https://github.com/nothings/stb)**; **[LZMA SDK](https://github.com/ip7z/7zip)**; **[PSPDEV](https://github.com/pspdev)**.
- Project layout inspired by [persona4-psp](https://github.com/dreikk91/persona4-psp).

## License

The code is available under the [GNU General Public License v3](LICENSE); third-party parts are listed in [THIRD_PARTY.md](THIRD_PARTY.md). The license does not cover the games, their text, their audio or the cover art.

This is an unofficial fan project, not affiliated with or endorsed by Nihon Falcom, XSEED Games or Sony. All names and assets belong to their owners.
