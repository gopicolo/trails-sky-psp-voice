#include "build.h"
#ifdef _WIN32
#include <windows.h>
#include <fstream>

fs::path findPcGame(const Game& g) {
    wchar_t buffer[MAX_PATH]; DWORD size = sizeof buffer;
    if (RegGetValueW(HKEY_CURRENT_USER, L"Software\\Valve\\Steam", L"SteamPath", RRF_RT_REG_SZ, nullptr, buffer, &size)) return {};
    const fs::path steam = buffer; std::vector<fs::path> libraries{steam};
    std::ifstream f(steam / "steamapps" / "libraryfolders.vdf"); std::string row;
    while (std::getline(f, row)) {
        size_t p = row.find("\"path\"");
        if (p == std::string::npos || (p = row.find('"', p + 6)) == std::string::npos) continue;
        std::string s;
        for (size_t i = p + 1; i < row.size() && row[i] != '"'; i++) { if (row[i] == '\\' && i + 1 < row.size()) i++; s += row[i]; }
        libraries.push_back(fs::u8path(s));
    }
    std::error_code ec;
    for (auto& l : libraries) {
        const fs::path game = l / "steamapps" / "common" / g.name;
        if (fs::exists(game / "voice" / "ogg", ec)) return game;
    }
    return {};
}
#else
fs::path findPcGame(const Game&) { return {}; }
#endif
