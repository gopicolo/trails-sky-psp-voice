// Builds the voiced disc image from the user's own files.
#pragma once
#include "game.h"

struct Options {
    fs::path iso;          // original US disc image, never modified
    fs::path voices;       // PC voice mod folder, or its voice archive (fc.7z, sc.7z). Empty = download the archive
    fs::path downloads;    // folder for downloads, also searched for the battle voices of the PC (ED6_DT1A, ED6_DT37)
    fs::path output;       // new disc image
    bool newTerms = true;  // names and terms of the PC release (Zin, Sept-Terrion...) instead of the first PSP ones
    bool keepDownloads = false;  // another disc of the same game comes next
    fs::path cache;        // file that keeps the converted voices for the next builds (for testing). Empty = none
    int threads = 0;       // 0 = one per processor
};

struct Report { size_t lines = 0, voices = 0, missing = 0, battleFiles = 0; };

Report build(const Options& options, const Progress& progress);

// The game of a disc image and the position of the disc in its list, or an error for anything else.
struct Disc { const Game* game; size_t index; bool voiced; };
Disc identify(const fs::path& iso);

// Folder of the Steam version of the game when it is installed, or an empty path.
fs::path findPcGame(const Game& game);
