// What changes from one game to another.
#pragma once
#include "util.h"

struct Blob {
    const uint8_t *begin = nullptr, *end = nullptr;
    std::string text() const { return begin ? std::string(begin, end) : std::string(); }
};

struct Game {
    const char* name;                          // "Trails in the Sky FC", also the folder of the Steam version
    const char* code;                          // "fc", the folder under games/ and the name of the voice archive
    std::vector<const char*> discs;            // disc IDs of the supported images, in order
    std::vector<const char*> outputs;          // suggested names for the new images, one per disc
    Blob lines, battleVoices, eboot, terms;    // see docs/how-it-works.md; some games have no terms or battle voices
    const char* data;                          // folder of the game files in the image: "data/"
    std::vector<const char*> battlePacks;      // files with battle voices besides the .bcc and .bcm ones
    std::vector<const char*> textPacks;        // files with copies of the scripts and text tables
    const char* battleFile;                    // PC archive of battle voices, without extension; null when the disc has Japanese ones
    uint64_t battleSize; const char* battleMd5;// size of its .dat and MD5 of its .dir, for the Japanese version
    unsigned voiceMegabytes;                   // room needed for voice.pak
    unsigned maxVoice = 512 * 1024;            // size of the buffer in the game, see games/psp/voice.c
    bool translated = false;                   // Japanese disc with a fan translation: the lines are looked up in its scripts
};

extern const std::vector<Game> kGames;
const Game& findGame(const std::string& code);
