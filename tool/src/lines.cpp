#include "lines.h"
#include "falcom.h"
#include <algorithm>
#include <map>
#include <set>
#include <sstream>

static Pages parsePages(const std::string& s) {
    Pages out{{}}; std::string id;
    for (size_t i = 0; i <= s.size(); i++) {
        const char c = i < s.size() ? s[i] : '|';
        if (c != ',' && c != '|') { id += c; continue; }
        if (!id.empty()) out.back().push_back(id);
        id.clear();
        if (c == '|' && i < s.size()) out.emplace_back();
    }
    return out;
}

static std::vector<std::string> columns(const std::string& row) {
    std::vector<std::string> out; std::istringstream in(row); std::string c;
    while (std::getline(in, c, '\t')) out.push_back(c);
    if (!row.empty() && row.back() == '\t') out.emplace_back();   // getline drops an empty last column
    return out;
}

// script, offset, key, voices, and the discs that have the line when there is more than one.
static std::vector<Line> fixedLines(const Game& game, size_t disc) {
    std::istringstream in(game.lines.text());
    std::vector<Line> out; std::set<uint32_t> seen; std::string row;
    while (std::getline(in, row)) {
        if (row.empty() || row[0] == '#') continue;
        const auto c = columns(row);
        if (c.size() > 4 && c[4].find(char('1' + disc)) == std::string::npos) continue;
        // A few scenes repeat the same text at the same place in two scripts; the first one wins.
        const uint32_t key = uint32_t(std::stoul(c[2], nullptr, 16));
        if (seen.insert(key).second) out.push_back({key, parsePages(c[3])});
    }
    return out;
}

// ---------------------------------------------------------------- lines of a translated disc

namespace {

constexpr uint32_t kHashStart = 0x811C9DC5u, kHashFactor = 0x01000193u;
enum : uint8_t { kReturn = 0x01, kJump = 0x03, kCall = 0x05, kTalk = 0x54, kChrTalk = 0x5B, kNpcTalk = 0x5C };

// A position in a script. Reading outside of it gives zeros, so a damaged script finds nothing instead of crashing.
struct Place {
    const Bytes* script; uint32_t offset;
    uint8_t byte(uint32_t n = 0) const { return offset + n < script->size() ? (*script)[offset + n] : 0; }
    uint16_t word(uint32_t n) const { return uint16_t(byte(n) | byte(n + 1) << 8); }
};

// The text command of a position. Translations move the text that does not fit: the original place has a jump to
// it, or a call to a function of the shared script of the scene (slot 6).
bool follow(Place& p, const Bytes* shared) {
    for (int i = 0; i < 8; i++) {
        const uint8_t op = p.byte();
        if (op == kTalk || op == kChrTalk || op == kNpcTalk) return true;
        if (op == kJump) p.offset = p.word(1);
        else if (op == kCall && p.byte(1) == 6 && shared) {
            const Place table{shared, Place{shared, 96}.word(0)};
            p = {shared, table.word(2u * p.word(2))};
        } else return false;
    }
    return false;
}

struct Text { uint32_t key, letters; size_t count, pages; };

// The key has to be the same as in voice_open() of games/psp/voice.c. `letters` is a hash of the letters and digits
// alone, which does not change when a translation breaks the lines in other places.
Text readText(Place p) {
    const uint32_t offset = p.offset;
    const uint8_t op = p.byte();
    p.offset += op == kTalk ? 1 : 3;
    if (op == kNpcTalk) { while (p.byte()) p.offset += p.byte() == 0x1F ? 3 : p.byte() == 7 ? 2 : 1; p.offset++; }
    Text t{kHashStart, kHashStart, 0, 1};
    auto add = [](uint32_t& h, uint8_t c) { h = (h ^ c) * kHashFactor; };
    bool open = false;   // something after the last page break
    for (int n = 0; p.byte() && n < 4096; n++) {
        uint8_t c = p.byte();
        add(t.key, c);
        if (c == 7) { p.offset++; n++; add(t.key, p.byte()); }
        else if (c == 0x1F) { for (int i = 0; i < 2 && p.byte(1); i++, n++) { p.offset++; add(t.key, p.byte()); } open = true; }   // an item name
        else if (c == 3) { t.pages++; open = false; }
        else if (c == '#') {   // "#123F": a face, a size...
            uint32_t d = 1;
            if (p.byte(d) == '-') d++;
            const uint32_t digits = d;
            while (p.byte(d) >= '0' && p.byte(d) <= '9') d++;
            if (d > digits && isalpha(p.byte(d))) { for (; d; d--, n++) { p.offset++; add(t.key, p.byte()); } }
            open = true;
        } else if (c > 0x20) {
            open = true;
            if (c < 0x80 && isalnum(c)) { add(t.letters, uint8_t(tolower(c))); t.count++; }
        }
        p.offset++;
    }
    if (t.pages > 1 && !open) t.pages--;
    add(t.key, uint8_t(offset)); add(t.key, uint8_t(offset >> 8));
    return t;
}

// The voices of a line whose text has another number of pages are spread over them in order.
Pages fitPages(const Pages& from, size_t count) {
    if (from.size() == count) return from;
    Pages out(count);
    for (size_t i = 0; i < from.size(); i++) { auto& p = out[i * count / from.size()]; p.insert(p.end(), from[i].begin(), from[i].end()); }
    return out;
}

std::string family(const std::string& scene) { return scene.substr(0, scene.find('_')); }

}

// scene, offset in the Japanese script ("-" when the PSP version does not have the line), hash of the English text of
// the PC version, voices (none when that text is not spoken).
static std::vector<Line> linesOfScripts(Iso& iso, const Game& game) {
    struct Row { uint32_t offset, letters; Pages pages; };
    std::map<std::string, std::vector<Row>> scenes;
    std::map<std::pair<std::string, uint32_t>, const Pages*> texts;   // null when two lines have the same text
    std::istringstream in(game.lines.text()); std::string line;
    while (std::getline(in, line)) {
        if (line.empty() || line[0] == '#') continue;
        const auto c = columns(line);
        scenes[c[0]].push_back({c[1] == "-" ? 0 : uint32_t(std::stoul(c[1], nullptr, 16)), uint32_t(std::stoul(c[2], nullptr, 16)), parsePages(c[3])});
    }
    for (const auto& [scene, rows] : scenes)
        for (const auto& r : rows) if (r.letters) {
            const auto t = texts.try_emplace({family(scene), r.letters}, &r.pages);
            if (!t.second && t.first->second && *t.first->second != r.pages) t.first->second = nullptr;
        }

    std::vector<Line> out; std::set<uint32_t> seen; size_t expected = 0;
    for (const auto& s : scenes) for (const auto& r : s.second) expected += r.offset != 0;
    for (const auto& [name, l] : iso.listed()) {
        if (name.size() < 4 || name.compare(name.size() - 4, 4, ".mc1")) continue;
        const Bytes file = iso.readListed(name);
        if (!Container::matches(file)) continue;
        Container pack(file);
        const auto* entry = pack.find("sub000.bin");
        const Bytes shared = entry ? Container::content(*entry) : Bytes();
        for (const auto& e : pack.entries) {
            const std::string file = lower(e.name);
            const auto scene = scenes.find(file.substr(0, file.rfind('.')));
            if (scene == scenes.end() || file.compare(file.size() - 4, 4, ".bin")) continue;
            const Bytes script = Container::content(e);
            for (const auto& r : scene->second) {
                Place p{&script, r.offset};
                if (!r.offset || !follow(p, entry ? &shared : nullptr)) continue;
                const Text t = readText(p);
                // What the player reads decides the voice; the position does when the translation is not the PC one.
                const Pages* pages = &r.pages;
                if (t.count >= 10 && t.letters != r.letters) {
                    const auto other = texts.find({family(scene->first), t.letters});
                    if (other != texts.end() && other->second) pages = other->second;
                }
                if (seen.insert(t.key).second) out.push_back({t.key, fitPages(*pages, t.pages)});
            }
        }
    }
    // A translation that moved the commands would get wrong voices, or none.
    if (out.size() < expected * 9 / 10) throw Error("The scripts of this disc image were changed in a way that this version does not support.\n\nLook for a newer version of Trails Voice.");
    return out;
}

std::vector<Line> loadLines(const Game& game, size_t disc, Iso& iso) {
    return game.translated ? linesOfScripts(iso, game) : fixedLines(game, disc);
}
