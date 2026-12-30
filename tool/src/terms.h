// The names and terms of the later PC release, for the scripts and text tables of the game.
#pragma once
#include "iso.h"
#include <map>

struct Terms {
    struct Change { uint32_t offset; Bytes bytes; };
    struct Target { uint32_t size, checksum, newSize, newChecksum; std::vector<Change> changes; };
    std::map<std::string, Target> files;        // "data/scenario/0/c0403.bin" -> changes
    std::multimap<uint32_t, uint32_t> keys;     // line key -> key of the same line with the new words
};

Terms loadTerms();
void applyTerms(Iso& iso, const Terms& terms, const Progress& progress);
bool applyTermsToProgram(Bytes& eboot);          // false when the program does not have the old name
