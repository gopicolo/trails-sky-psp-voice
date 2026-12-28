// Builds the voiced disc image from the user's own files.
#pragma once
#include "util.h"

struct Options {
    fs::path iso;          // original US disc image, never modified
    fs::path voices;       // PC voice mod folder, or its voice archive (fc.7z). Empty = download the archive
    fs::path downloads;    // where the archive is kept while downloading
    fs::path battle;       // battle_voices.pak, see packBattleVoices
    fs::path output;       // new disc image
    int threads = 0;       // 0 = one per processor
};

struct Report { size_t lines = 0, voices = 0, missing = 0, battleFiles = 0; };

Report build(const Options& options, const Progress& progress);

// Collect the Japanese battle voices of an undub image into one small file.
void packBattleVoices(const fs::path& undubIso, const fs::path& output);

// Folder of the Steam version of the game when it is installed, or an empty path.
fs::path findPcGame();
