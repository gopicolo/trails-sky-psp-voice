# Contributing

## Reporting a problem

Use the issue forms. The most useful reports say where you were, who was speaking, and quote the first words of the line. A PPSSPP save state or save file made just before it helps a lot.

## Changing the code

- Read [How it works](docs/how-it-works.md) first, then [Building from source](docs/building.md).
- Write code, comments and documentation in English.
- Never commit ISO files, game programs, audio, saves or extracted game data. `.gitignore` covers the usual names, but check `git status` before each commit.
- After changing anything in `games/fc/psp`, run `build_patch.py` and commit the new `eboot.patch` with it.
- Test on PPSSPP at least: the opening conversation, a battle, and East Block in Grancel, which uses the most memory.

## Fixing a voice

Voices are assigned in `games/fc/lines.tsv`: script, position, checksum and voice numbers. Commas separate voices played one after another, and `|` separates pages of the same window. Change only the last column, and say in the pull request where the line is.
