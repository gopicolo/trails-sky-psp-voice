# Contributing

## Reporting a problem

Use the issue forms. The most useful reports say where you were, who was speaking, and quote the first words of the line. A PPSSPP save state or save file made just before it helps a lot.

## Changing the code

- Read [How it works](docs/how-it-works.md) first, then [Building from source](docs/building.md).
- Write code, comments and documentation in English.
- Never commit ISO files, game programs, audio, saves or extracted game data. `.gitignore` covers the usual names, but check `git status` before each commit.
- After changing anything in `games/psp`, run `build_patch.py` for each game and commit the new `eboot.patch` files with it.
- Test on PPSSPP at least: the opening conversation, a battle, and East Block in Grancel, which uses the most memory.

## Fixing a voice

Voices are assigned in `games/fc/lines.tsv`, `games/sc/lines.tsv` and `games/3rd/lines.tsv`: script, position, checksum and voice numbers, and in SC the discs that have the line. Commas separate voices played one after another, and `|` separates pages of the same window. Change only the voice numbers, and say in the pull request where the line is.
