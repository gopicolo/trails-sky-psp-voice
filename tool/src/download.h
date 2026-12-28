#pragma once
#include "util.h"
// Download a file, continuing a previous partial download. Returns when `to` is complete.
void download(const std::string& url, const fs::path& to, const Progress& progress);
