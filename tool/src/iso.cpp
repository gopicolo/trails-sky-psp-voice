#include "iso.h"

static const char* kUserDir = "PSP_GAME/USRDIR/";

Iso::Iso(const fs::path& path, bool writable) : f_(path, writable ? "r+b" : "rb") {
    uint8_t pvd[kSector];
    if (f_.size() < 17 * kSector) throw Error("This is not a PSP disc image (.iso):\n" + pathText(path));
    f_.read(16 * kSector, pvd, kSector);
    if (memcmp(pvd, "\1CD001", 6)) throw Error("This is not a PSP disc image (.iso). CSO files must be converted to ISO first:\n" + pathText(path));
    lstEntry_ = find(std::string(kUserDir) + "data.lst");
    lst_ = read(lstEntry_);
    parseListed();
}

std::vector<std::pair<std::string, Iso::Entry>> Iso::list(uint32_t sector, uint32_t size) {
    Bytes d(size);
    f_.read(uint64_t(sector) * kSector, d.data(), size);
    std::vector<std::pair<std::string, Entry>> out;
    for (uint32_t o = 0; o + 34 <= size;) {
        if (!d[o]) { o = (o / kSector + 1) * kSector; continue; }
        if (o + 33 + d[o + 32] > size) break;
        std::string name(reinterpret_cast<char*>(&d[o + 33]), d[o + 32]);
        name = lower(name.substr(0, name.find(';')));
        out.push_back({name, {uint64_t(sector) * kSector + o, rd32(&d[o + 2]), rd32(&d[o + 10])}});
        o += d[o];
    }
    return out;
}

Iso::Entry Iso::find(const std::string& path) {
    uint8_t pvd[kSector];
    f_.read(16 * kSector, pvd, kSector);
    Entry e{16 * kSector + 156, rd32(pvd + 158), rd32(pvd + 166)};
    size_t start = 0;
    while (start < path.size()) {
        const size_t end = std::min(path.find('/', start), path.size());
        const std::string part = lower(path.substr(start, end - start));
        bool found = false;
        for (auto& [name, entry] : list(e.sector, e.size))
            if (name == part) { e = entry; found = true; break; }
        if (!found) throw Error("The disc image does not have the file " + path + ".");
        start = end + 1;
    }
    return e;
}

Bytes Iso::read(const Entry& e) {
    if (uint64_t(e.sector) * kSector + e.size > f_.size()) throw Error("The disc image is incomplete.");
    Bytes b(e.size);
    if (e.size) f_.read(uint64_t(e.sector) * kSector, b.data(), b.size());
    return b;
}

// data.lst: u32 header, 3-character extensions up to an empty one, then 16-byte records from 0x100 in
// pre-order: name[8], u32 size, u32 (extension << 24 | sector). Directories have a zero last word and
// their size field holds the number of descendants.
void Iso::parseListed() {
    std::vector<std::string> ext;
    for (size_t o = 4; o + 4 <= 0x100 && lst_.size() >= 0x100 && lst_[o]; o += 4) ext.emplace_back(reinterpret_cast<char*>(&lst_[o]), 3);
    std::function<void(size_t, size_t, const std::string&)> walk = [&](size_t i, size_t end, const std::string& prefix) {
        while (i < end) {
            const size_t o = 0x100 + 16 * i;
            if (o + 16 > lst_.size()) return;
            const char* p = reinterpret_cast<char*>(&lst_[o]);
            const std::string name(p, strnlen(p, 8));
            const uint32_t size = rd32(&lst_[o + 8]), where = rd32(&lst_[o + 12]);
            if (!where && !name.empty()) {
                walk(i + 1, i + 1 + size, prefix + name + "/");
                i += 1 + size;
                continue;
            }
            const uint32_t x = where >> 24;
            if (!name.empty()) listed_[lower(prefix + name + (x && x <= ext.size() ? "." + ext[x - 1] : ""))] = {uint32_t(o), where & 0xffffff, size};
            i++;
        }
    };
    if (lst_.size() > 0x100) walk(0, (lst_.size() - 0x100) / 16, "");
}

Bytes Iso::readListed(const std::string& name) {
    const auto it = listed_.find(name);
    if (it == listed_.end()) throw Error("The disc image does not have the file " + name + ".");
    return read(Entry{0, it->second.sector, it->second.size});
}

uint32_t Iso::endSector() { return uint32_t((f_.size() + kSector - 1) / kSector); }

void Iso::setRecord(uint64_t record, uint32_t sector, uint32_t size) {
    uint8_t b[16];
    wr32(b, sector); wr32be(b + 4, sector); wr32(b + 8, size); wr32be(b + 12, size);
    f_.write(record + 2, b, 16);
}

uint32_t Iso::store(const Entry& e, const Bytes& data) {
    const uint64_t room = (uint64_t(e.size) + kSector - 1) / kSector * kSector;
    const uint32_t sector = data.size() > room ? endSector() : e.sector;
    Bytes padded = data;
    padded.resize((data.size() + kSector - 1) / kSector * kSector);
    f_.write(uint64_t(sector) * kSector, padded.data(), padded.size());
    setRecord(e.record, sector, uint32_t(data.size()));
    return sector;
}

void Iso::replace(const std::string& path, const Bytes& data) { store(find(path), data); }

void Iso::replaceListed(const std::string& name, const Bytes& data) {
    auto& l = listed_.at(name);
    const Entry e = find(kUserDir + name);
    if (e.sector != l.sector || e.size != l.size) throw Error("The disc image is not consistent: " + name + ".");
    l.sector = store(e, data);
    l.size = uint32_t(data.size());
    wr32(&lst_[l.record + 8], l.size);
    wr32(&lst_[l.record + 12], uint32_t(lst_[l.record + 15]) << 24 | l.sector);
}

void Iso::append(const std::string& directory, const std::string& name, const std::function<uint64_t(File&, uint64_t)>& write) {
    const uint32_t sector = endSector();
    const uint64_t size = write(f_, uint64_t(sector) * kSector);
    const uint64_t end = uint64_t(sector) * kSector + size;
    if (end % kSector) { const Bytes pad(size_t(kSector - end % kSector)); f_.write(end, pad.data(), pad.size()); }

    // The new record copies the form of the data.lst one, which every image of these games has.
    const Entry dir = find(directory);
    Bytes d = read(dir);
    uint32_t o = 0; Bytes model;
    while (o < dir.size && d[o]) {
        std::string n(reinterpret_cast<char*>(&d[o + 33]), d[o + 32]);
        if (lower(n).compare(0, 8, "data.lst") == 0) model.assign(d.begin() + o, d.begin() + o + d[o]);
        o += d[o];
    }
    if (model.empty()) throw Error("The disc image is not consistent: " + directory + ".");
    const uint8_t oldLen = model[32];
    const std::string suffix(reinterpret_cast<char*>(&model[33 + 8]), size_t(oldLen) - 8);
    const std::string full = name + suffix;
    Bytes rec(model.begin(), model.begin() + 32);
    rec.push_back(uint8_t(full.size()));
    rec.insert(rec.end(), full.begin(), full.end());
    if (full.size() % 2 == 0) rec.push_back(0);
    rec.insert(rec.end(), model.begin() + 33 + oldLen + (oldLen % 2 == 0), model.end());
    if (o + rec.size() > dir.size) throw Error("There is no room for a new file in the disc directory.");
    rec[0] = uint8_t(rec.size());
    f_.write(uint64_t(dir.sector) * kSector + o, rec.data(), rec.size());
    setRecord(uint64_t(dir.sector) * kSector + o, sector, uint32_t(size));
}

void Iso::rewrite(const std::string& path, const std::function<uint64_t(File&, uint64_t)>& write) {
    const Entry e = find(path);
    const uint64_t base = uint64_t(e.sector) * kSector, size = write(f_, base);
    if (size > UINT32_MAX) throw Error("The voice file is too large.");
    setRecord(e.record, e.sector, uint32_t(size));
}

void Iso::moveToEnd(const std::string& path, const Bytes& data) {
    const Entry e = find(path);
    const uint32_t sector = endSector();
    Bytes padded = data;
    padded.resize((data.size() + kSector - 1) / kSector * kSector);
    f_.write(uint64_t(sector) * kSector, padded.data(), padded.size());
    setRecord(e.record, sector, uint32_t(data.size()));
}

void Iso::finish() {
    f_.write(uint64_t(lstEntry_.sector) * kSector, lst_.data(), lst_.size());
    const uint64_t size = f_.size();
    if (size % kSector) { const Bytes pad(size_t(kSector - size % kSector)); f_.write(size, pad.data(), pad.size()); }
    uint8_t b[8];
    wr32(b, endSector()); wr32be(b + 4, endSector());
    f_.write(16 * kSector + 80, b, 8);
    f_.flush();
}
