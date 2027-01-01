#include "terms.h"
#include "falcom.h"
#include <algorithm>
#include <sstream>

static uint32_t fnv(const Bytes& b) {
    uint32_t h = 0x811c9dc5;
    for (uint8_t c : b) h = (h ^ c) * 0x01000193;
    return h;
}

static uint32_t hex(const std::string& s) { return uint32_t(std::stoul(s, nullptr, 16)); }

Terms loadTerms(const Game& game) {
    std::istringstream in(game.terms.text());
    Terms out; Terms::Target* target = nullptr; std::string row;
    while (std::getline(in, row)) {
        if (row.empty() || row[0] == '#') continue;
        std::vector<std::string> cell; std::string c; std::istringstream r(row);
        while (std::getline(r, c, '\t')) cell.push_back(c);
        if (cell[0] == "@") {
            target = &out.files[cell.at(1)];
            *target = {uint32_t(std::stoul(cell.at(2))), hex(cell.at(3)), uint32_t(std::stoul(cell.at(4))), hex(cell.at(5)), {}};
        } else if (cell[0] == "=") {
            out.keys.emplace(hex(cell.at(1)), hex(cell.at(2)));
        } else {
            Terms::Change change{hex(cell[0]), {}};
            const std::string& t = cell.at(1);
            for (size_t i = 0; i < t.size(); i++) {
                if (t[i] == '\\') { change.bytes.push_back(uint8_t(hex(t.substr(i + 1, 2)))); i += 2; }
                else change.bytes.push_back(uint8_t(t[i]));
            }
            target->changes.push_back(std::move(change));
        }
    }
    return out;
}

static Bytes apply(const std::string& name, const Terms::Target& t, Bytes data) {
    if (data.size() != t.size || fnv(data) != t.checksum) throw Error("This disc image has modified text files. Use an original, unpatched US image, or turn off the PC names.\n" + name);
    data.resize(t.newSize);
    for (const auto& c : t.changes) {
        if (c.offset + c.bytes.size() > data.size()) throw Error("Internal error: bad term list.");
        std::copy(c.bytes.begin(), c.bytes.end(), data.begin() + long(c.offset));
    }
    if (fnv(data) != t.newChecksum) throw Error("Internal error: bad term list.");
    return data;
}

namespace {

// The game does not read scripts and tables from the loose files but from copies inside packs, and packs inside those.
class Copies {
public:
    explicit Copies(const Terms& terms) {
        for (const auto& f : terms.files) byName_[f.first.substr(f.first.rfind('/') + 1)] = &f;
    }

    bool replaceIn(Container& pack) const {
        bool changed = false;
        for (auto& e : pack.entries) {
            const std::string name = lower(e.name), extension = name.substr(std::min(name.rfind('.'), name.size()));
            Bytes data; bool here = false;
            if (const auto* f = find(name)) { data = apply(f->first, f->second, Container::content(e)); here = true; }
            else if (extension == ".ccm") data = scripts(Container::content(e), here);
            else if (extension == ".dat") {
                const Bytes inner = Container::content(e);
                if (!Container::matches(inner)) continue;
                Container c(inner);
                here = replaceIn(c);
                if (here) data = c.save();
            }
            if (here) { Container::replace(e, data); changed = true; }
        }
        return changed;
    }

private:
    const std::pair<const std::string, Terms::Target>* find(const std::string& name) const {
        const auto f = byName_.find(name);
        return f == byName_.end() ? nullptr : f->second;
    }

    // All the scripts of a map in FC: {u32 size, name[32], script} until a zero size.
    Bytes scripts(const Bytes& in, bool& changed) const {
        Bytes out; size_t o = 0;
        while (o + 4 <= in.size() && rd32(&in[o])) {
            const size_t size = rd32(&in[o]);
            if (o + 36 + size > in.size()) throw Error("The disc image has a damaged data file.");
            const char* p = reinterpret_cast<const char*>(&in[o + 4]);
            Bytes script(in.begin() + long(o + 36), in.begin() + long(o + 36 + size));
            if (const auto* f = find(lower(std::string(p, strnlen(p, 32))))) { script = apply(f->first, f->second, std::move(script)); changed = true; }
            uint8_t n[4]; wr32(n, uint32_t(script.size()));
            out.insert(out.end(), n, n + 4);
            out.insert(out.end(), in.begin() + long(o + 4), in.begin() + long(o + 36));
            out.insert(out.end(), script.begin(), script.end());
            o += 36 + size;
        }
        out.insert(out.end(), in.begin() + long(o), in.end());
        return out;
    }

    std::map<std::string, const std::pair<const std::string, Terms::Target>*> byName_;
};

}

void applyTerms(Iso& iso, const Game& game, const Terms& terms, const Progress& progress) {
    // SC has no loose scripts.
    for (const auto& [name, t] : terms.files) if (iso.listed().count(name)) iso.replaceListed(name, apply(name, t, iso.readListed(name)));

    const Copies copies(terms);
    std::vector<std::string> packs;
    for (const auto& [name, l] : iso.listed())
        for (const char* pattern : game.textPacks) {
            const std::string p = pattern; const size_t star = p.find('*');   // "folder/*.ext" or a whole name
            if (star == std::string::npos ? name == p : name.compare(0, star, p, 0, star) == 0 && name.size() > p.size() && name.compare(name.size() - (p.size() - star - 1), std::string::npos, p, star + 1) == 0) packs.push_back(name);
        }
    for (size_t i = 0; i < packs.size(); i++) {
        if (i % 4 == 0 && !progress("terms", double(i) / double(packs.size()))) throw Cancelled();
        const Bytes file = iso.readListed(packs[i]);
        if (!Container::matches(file)) continue;
        Container pack(file);
        if (copies.replaceIn(pack)) iso.replaceListed(packs[i], pack.save());
    }
}

bool hasTerms(Iso& iso, const Terms& terms) {
    for (const auto& [name, t] : terms.files) {
        if (!iso.listed().count(name)) continue;
        const Bytes data = iso.readListed(name);
        return data.size() == t.newSize && fnv(data) == t.newChecksum;
    }
    return false;
}

// Only FC has a name in the program.
void applyTermsToProgram(Bytes& eboot) {
    static const char old[] = "Zane\0\0\0\0Estelle";
    const auto at = std::search(eboot.begin(), eboot.end(), old, old + sizeof old);
    if (at != eboot.end()) memcpy(&*at, "Zin\0", 4);
}
