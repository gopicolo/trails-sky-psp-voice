// The names and terms of the later PC release, for the scripts and text tables of the game.
#pragma once
#include "game.h"
#include "iso.h"
#include <map>

struct Terms {
    struct Change { uint32_t offset; Bytes bytes; };
    struct Target { uint32_t size, checksum, newSize, newChecksum; std::vector<Change> changes; };
    std::map<std::string, Target> files;        // "data/scenario/0/c0403.bin" -> changes
    std::multimap<uint32_t, uint32_t> keys;     // line key -> key of the same line with the new words
};

Terms loadTerms(const Game& game);
void applyTerms(Iso& iso, const Game& game, const Terms& terms, const Progress& progress);
bool hasTerms(Iso& iso, const Terms& terms);      // the image already has the new names
void applyTermsToProgram(Bytes& eboot);
