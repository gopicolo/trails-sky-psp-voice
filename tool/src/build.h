// Builds the voiced disc image from the user's own files.
#pragma once
#include "util.h"

struct Options {
    fs::path iso;          // original US disc image, never modified
    fs::path voices;       // PC voice mod folder, or its voice archive (fc.7z). Empty = download the archive
    fs::path downloads;    // folder for downloads, also searched for ED6_DT1A.dir and .dat (battle voices)
    fs::path output;       // new disc image
    bool newTerms = true;  // names and terms of the PC release (Zin, Sept-Terrion...) instead of the first PSP ones
    int threads = 0;       // 0 = one per processor
};

struct Report { size_t lines = 0, voices = 0, missing = 0, battleFiles = 0; };

Report build(const Options& options, const Progress& progress);

// Folder of the Steam version of the game when it is installed, or an empty path.
fs::path findPcGame();
