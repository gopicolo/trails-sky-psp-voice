# Building from source

Clone with submodules:

```
git clone --recurse-submodules <repository>
```

## The program

It needs CMake 3.16, a C++17 compiler (GCC or MinGW-w64) and GNU assembler. It does not build with MSVC.

On Linux, the command line version:

```
cmake -S tool -B build
cmake --build build
```

For Windows, from Linux with MinGW-w64:

```
cmake -S tool -B build-win -DCMAKE_TOOLCHAIN_FILE=$PWD/tool/mingw-w64.cmake
cmake --build build-win
```

On Windows, use the same commands as on Linux inside an MSYS2 MinGW 64-bit shell.

The result is `TrailsVoice.exe`, with the window, and `trails-voice-cli`:

```
trails-voice-cli build US.iso fc.7z "folder with ED6_DT1A" output.iso
```

`fc.7z` and the two `ED6_DT1A` files are the voices of the PC mod; a PC game folder with the mod installed also works in place of `fc.7z`. For SC, build each disc with `sc.7z` and the `ED6_DT37` files. For the 3rd, use `3rd.7z` and any folder in place of the battle voices. The command line version does not download them. Add `--old-terms` at the end to keep the names of the PSP version. `trails-voice-cli update voiced.iso output.iso` changes the names in a finished image.

Converting the voices takes most of the time. When testing, `--cache voices.bin` keeps them in a file for the next builds, and `trails-voice-cli folder <folder> <PC game folder or 7z> <work folder>` builds every original image of a folder that way.

## The PSP code

The three games share it. Only needed after changing `games/psp`. It needs Python 3 and [PSPDEV](https://github.com/pspdev/pspdev), with `PSPDEV` set or its tools in `PATH`.

```
trails-voice-cli eboot US.iso EBOOT.elf
python3 games/psp/build_patch.py EBOOT.elf
```

For the 3rd, use `PSP_GAME/SYSDIR/BOOT.BIN` of the Japanese disc, which is the program without encryption. The script recognises the game and writes its `eboot.patch`; build the program again to include it. With `--log`, the game writes what it plays to `ms0:/VOICE_LOG.TXT`. Do not commit a patch built that way.
