// The voiced lines of a disc.
#pragma once
#include "game.h"
#include "iso.h"

using Pages = std::vector<std::vector<std::string>>;   // the voice numbers of each page of a line
struct Line { uint32_t key; Pages pages; };            // the key is what the game program computes from a line

std::vector<Line> loadLines(const Game& game, size_t disc, Iso& iso);
