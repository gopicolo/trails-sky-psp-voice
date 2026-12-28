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
trails-voice-cli build US.iso fc.7z battle_voices.pak output.iso
```

The voices can also come from a PC game folder with the voice mod. The command line version does not download them.

## battle_voices.pak

It is made from a US image with the Japanese battle voices ("undub"):

```
trails-voice-cli battle undub.iso battle_voices.pak
```

## The PSP code

Only needed after changing `games/fc/psp`. It needs Python 3 and [PSPDEV](https://github.com/pspdev/pspdev), with `PSPDEV` set or its tools in `PATH`.

```
trails-voice-cli eboot US.iso EBOOT.elf
python3 games/fc/psp/build_patch.py EBOOT.elf
```

This writes `games/fc/eboot.patch`; build the program again to include it. With `--log`, the game writes what it plays to `ms0:/VOICE_LOG.TXT`. Do not commit a patch built that way.
