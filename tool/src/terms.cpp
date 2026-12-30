#include "terms.h"
#include "falcom.h"
#include <algorithm>
#include <sstream>

extern "C" { extern const uint8_t fc_terms_begin[], fc_terms_end[]; }

static uint32_t fnv(const Bytes& b) {
    uint32_t h = 0x811c9dc5;
    for (uint8_t c : b) h = (h ^ c) * 0x01000193;
    return h;
}

static uint32_t hex(const std::string& s) { return uint32_t(std::stoul(s, nullptr, 16)); }

Terms loadTerms() {
    std::istringstream in(std::string(reinterpret_cast<const char*>(fc_terms_begin), size_t(fc_terms_end - fc_terms_begin)));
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
    if (data.size() != t.size || fnv(data) != t.checksum) throw Error("This disc image has modified text files. Use an original, unpatched US image (ULUS10540), or turn off the PC names.\n" + name);
    data.resize(t.newSize);
    for (const auto& c : t.changes) {
        if (c.offset + c.bytes.size() > data.size()) throw Error("Internal error: bad term list.");
        std::copy(c.bytes.begin(), c.bytes.end(), data.begin() + long(c.offset));
    }
    if (fnv(data) != t.newChecksum) throw Error("Internal error: bad term list.");
    return data;
}

// The scripts of a map: {u32 size, name[32], script} until a zero size.
static Bytes rebuildScripts(const Bytes& in, const Terms& terms, bool& changed) {
    Bytes out; size_t o = 0;
    while (o + 4 <= in.size() && rd32(&in[o])) {
        const size_t size = rd32(&in[o]);
        if (o + 36 + size > in.size()) throw Error("The disc image has a damaged data file.");
        const char* p = reinterpret_cast<const char*>(&in[o + 4]);
        const auto t = terms.files.find("data/scenario/0/" + lower(std::string(p, strnlen(p, 32))));
        Bytes script(in.begin() + long(o + 36), in.begin() + long(o + 36 + size));
        if (t != terms.files.end()) { script = apply(t->first, t->second, std::move(script)); changed = true; }
        uint8_t n[4]; wr32(n, uint32_t(script.size()));
        out.insert(out.end(), n, n + 4);
        out.insert(out.end(), in.begin() + long(o + 4), in.begin() + long(o + 36));
        out.insert(out.end(), script.begin(), script.end());
        o += 36 + size;
    }
    out.insert(out.end(), in.begin() + long(o), in.end());
    return out;
}

static void replaceTables(Container& c, const Terms& terms) {
    for (auto& e : c.entries) {
        const auto t = terms.files.find("data/text/" + lower(e.name));
        if (t != terms.files.end()) Container::replace(e, apply(t->first, t->second, Container::content(e)));
    }
}

void applyTerms(Iso& iso, const Terms& terms, const Progress& progress) {
    for (const auto& [name, t] : terms.files) iso.replaceListed(name, apply(name, t, iso.readListed(name)));

    // The game reads its tables from copies in first.dat and in a second pack inside it.
    Container first(iso.readListed("data/first.dat"));
    replaceTables(first, terms);
    auto* inner = first.find("joutyum.dat");
    if (!inner) throw Error("The disc image has a damaged data file.");
    Container pack(Container::content(*inner));
    replaceTables(pack, terms);
    Container::replace(*inner, pack.save());
    iso.replaceListed("data/first.dat", first.save());

    // And its scripts from copies in the maps.
    std::vector<std::string> maps;
    for (auto& [name, l] : iso.listed()) if (name.rfind("data/map3/", 0) == 0) maps.push_back(name);
    for (size_t i = 0; i < maps.size(); i++) {
        if (i % 4 == 0 && !progress("terms", double(i) / double(maps.size()))) throw Cancelled();
        const Bytes file = iso.readListed(maps[i]);
        if (!Container::matches(file)) continue;
        Container map(file);
        bool changed = false;
        for (auto& e : map.entries) {
            if (e.name.size() < 4 || lower(e.name).compare(e.name.size() - 4, 4, ".ccm")) continue;
            const Bytes scripts = rebuildScripts(Container::content(e), terms, changed);
            if (changed) Container::replace(e, scripts);
        }
        if (changed) iso.replaceListed(maps[i], map.save());
    }
}

void applyTermsToProgram(Bytes& eboot) {
    static const char old[] = "Zane\0\0\0\0Estelle";
    const auto at = std::search(eboot.begin(), eboot.end(), old, old + sizeof old);
    if (at == eboot.end()) throw Error("Internal error: bad term list.");
    memcpy(&*at, "Zin\0", 4);
}
