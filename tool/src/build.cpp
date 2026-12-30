#include "build.h"
#include "audio.h"
#include "decrypt.h"
#include "download.h"
#include "iso.h"
#include "icon.h"
#include "terms.h"
#include "voices.h"
#include <algorithm>
#include <condition_variable>
#include <deque>
#include <map>
#include <mutex>
#include <set>
#include <sstream>
#include <thread>
#include <unordered_map>

extern "C" {
extern const uint8_t fc_lines_begin[], fc_lines_end[], fc_battle_begin[], fc_battle_end[], fc_eboot_begin[], fc_eboot_end[];
}

static const char* kDisc = "ULUS10540";
static const char* kPak = "voice.pak";
// The same files that the PC voice mod installer uses.
static const char* kVoicesUrl = "https://archive.org/download/trails-evo-voices/fc.7z";
static const char* kBattleUrl = "https://archive.org/download/trails-battle-voices-fc/";
static constexpr uint32_t kSector = Iso::kSector;

// ---------------------------------------------------------------- embedded data

struct Line { uint32_t key; std::vector<std::vector<std::string>> pages; };

static std::vector<Line> loadLines() {
    std::istringstream in(std::string(reinterpret_cast<const char*>(fc_lines_begin), size_t(fc_lines_end - fc_lines_begin)));
    std::vector<Line> out; std::set<uint32_t> seen; std::string row;
    while (std::getline(in, row)) {
        if (row.empty() || row[0] == '#') continue;
        const size_t a = row.find('\t'), b = row.find('\t', a + 1), c = row.find('\t', b + 1);
        Line line{uint32_t(std::stoul(row.substr(b + 1, c - b - 1), nullptr, 16)), {{}}};
        // A few scenes repeat the same text at the same place in two scripts; the first one wins.
        if (!seen.insert(line.key).second) continue;
        std::string id;
        for (size_t i = c + 1; i <= row.size(); i++) {
            const char ch = i < row.size() ? row[i] : '|';
            if (ch != ',' && ch != '|') { id += ch; continue; }
            if (!id.empty()) line.pages.back().push_back(id);
            id.clear();
            if (ch == '|' && i < row.size()) line.pages.emplace_back();
        }
        out.push_back(std::move(line));
    }
    return out;
}

static std::set<std::string> loadBattleNames() {
    std::istringstream in(std::string(reinterpret_cast<const char*>(fc_battle_begin), size_t(fc_battle_end - fc_battle_begin)));
    std::set<std::string> out; std::string row;
    while (std::getline(in, row)) if (!row.empty()) out.insert(row);
    return out;
}

// eboot.patch: "TSVP", u32 source size, u32 result size, source MD5 (32 chars), then operations:
// 0 end, 1 copy (u32 offset, u32 size) from the source, 2 literal (u32 size, bytes), 3 zeros (u32 size).
static Bytes patchEboot(const Bytes& src) {
    const uint8_t *p = fc_eboot_begin, *end = fc_eboot_end;
    if (end - p < 44 || memcmp(p, "TSVP", 4)) throw Error("Internal error: bad program patch.");
    if (src.size() != rd32(p + 4) || md5(src) != std::string(reinterpret_cast<const char*>(p + 12), 32))
        throw Error("This disc image has a modified game program. Use an original, unpatched US image (ULUS10540).");
    const uint32_t size = rd32(p + 8);
    Bytes out; out.reserve(size);
    for (p += 44; p < end;) {
        const uint8_t op = *p++;
        if (op == 0) break;
        if (op == 1) { const uint32_t o = rd32(p), n = rd32(p + 4); p += 8; if (uint64_t(o) + n > src.size()) break; out.insert(out.end(), src.begin() + o, src.begin() + o + n); }
        else if (op == 2) { const uint32_t n = rd32(p); p += 4; out.insert(out.end(), p, p + n); p += n; }
        else if (op == 3) { out.resize(out.size() + rd32(p)); p += 4; }
        else break;
    }
    if (out.size() != size) throw Error("Internal error: bad program patch.");
    return out;
}

// ---------------------------------------------------------------- PARAM.SFO

// Ask the firmware for the additional memory of the PSP-2000 and later (MEMSIZE = 1).
static Bytes addMemsize(const Bytes& sfo) {
    if (sfo.size() < 20 || memcmp(sfo.data(), "\0PSF", 4)) throw Error("The disc image has an invalid PARAM.SFO.");
    struct Item { std::string key; uint16_t format; uint32_t used; Bytes data; };
    std::vector<Item> items;
    const uint32_t keys = rd32(&sfo[8]), values = rd32(&sfo[12]), count = rd32(&sfo[16]);
    for (uint32_t i = 0; i < count; i++) {
        const size_t e = 20 + 16 * size_t(i);
        if (e + 16 > sfo.size()) throw Error("The disc image has an invalid PARAM.SFO.");
        const size_t k = keys + rd16(&sfo[e]), v = values + size_t(rd32(&sfo[e + 12])), n = rd32(&sfo[e + 8]);
        if (k >= sfo.size() || v + n > sfo.size()) throw Error("The disc image has an invalid PARAM.SFO.");
        items.push_back({std::string(reinterpret_cast<const char*>(&sfo[k]), strnlen(reinterpret_cast<const char*>(&sfo[k]), sfo.size() - k)),
                         rd16(&sfo[e + 2]), rd32(&sfo[e + 4]), Bytes(sfo.begin() + long(v), sfo.begin() + long(v + n))});
    }
    items.erase(std::remove_if(items.begin(), items.end(), [](const Item& i) { return i.key == "MEMSIZE"; }), items.end());
    items.push_back({"MEMSIZE", 0x0404, 4, {1, 0, 0, 0}});
    std::sort(items.begin(), items.end(), [](const Item& a, const Item& b) { return a.key < b.key; });
    std::string names; Bytes data, out(20 + 16 * items.size());
    for (size_t i = 0; i < items.size(); i++) {
        uint8_t* e = &out[20 + 16 * i];
        wr16(e, uint16_t(names.size())); wr16(e + 2, items[i].format); wr32(e + 4, items[i].used);
        wr32(e + 8, uint32_t(items[i].data.size())); wr32(e + 12, uint32_t(data.size()));
        names += items[i].key + '\0';
        data.insert(data.end(), items[i].data.begin(), items[i].data.end());
    }
    while (names.size() % 4) names += '\0';
    memcpy(&out[0], sfo.data(), 8);
    wr32(&out[8], uint32_t(out.size())); wr32(&out[12], uint32_t(out.size() + names.size())); wr32(&out[16], uint32_t(items.size()));
    out.insert(out.end(), names.begin(), names.end());
    out.insert(out.end(), data.begin(), data.end());
    return out;
}

static std::string discId(Iso& iso) {
    const Bytes sfo = iso.read("PSP_GAME/PARAM.SFO");
    const std::string text(sfo.begin(), sfo.end());
    for (const char* id : {"ULUS10540", "ULJM05170"}) if (text.find(id) != std::string::npos) return id;
    return "";
}

// ---------------------------------------------------------------- battle voices

using VagMap = std::map<std::string, Bytes>;   // "ed6t1000.vag" -> file

// A .bcc pack: u32 count four times, count x {name[16], u32 offset, u32 size, 8 zeros}, then the files.
static bool isPack(const uint8_t* p, size_t size) {
    if (size < 48) return false;
    const uint32_t n = rd32(p);
    if (!n || n > 2000 || n != rd32(p + 4) || n != rd32(p + 8) || n != rd32(p + 12) || 16 + 32 * uint64_t(n) > size) return false;
    for (uint32_t i = 0; i < n; i++)
        if (uint64_t(rd32(p + 32 + 32 * i)) + rd32(p + 36 + 32 * i) > size) return false;
    return true;
}

static Bytes rebuildPack(const uint8_t* p, size_t size, const VagMap& vags, bool& changed) {
    if (!isPack(p, size)) throw Error("A battle file in the disc image has an unexpected layout.");
    const uint32_t n = rd32(p);
    Bytes out(p, p + 16 + 32 * size_t(n));
    for (uint32_t i = 0; i < n; i++) {
        const uint8_t* e = p + 16 + 32 * size_t(i);
        const std::string name = lower(std::string(reinterpret_cast<const char*>(e), strnlen(reinterpret_cast<const char*>(e), 16)));
        const uint8_t* data = p + rd32(e + 16); size_t count = rd32(e + 20);
        const auto v = vags.find(name);
        if (v != vags.end()) { data = v->second.data(); count = v->second.size(); changed = true; }
        wr32(&out[32 + 32 * size_t(i)], uint32_t(out.size())); wr32(&out[36 + 32 * size_t(i)], uint32_t(count));
        out.insert(out.end(), data, data + count);
    }
    return out;
}

// A .bcm map holds packs as {u32 size, name[32] ending in ".bcc", pack}.
static Bytes rebuildMap(const Bytes& in, const VagMap& vags, bool& changed) {
    Bytes out; size_t done = 0;
    static const uint8_t tag[] = {'.', 'b', 'c', 'c', 0};
    for (auto it = in.begin();;) {
        it = std::search(it, in.end(), tag, tag + 5);
        if (it == in.end()) break;
        const size_t at = size_t(it - in.begin());
        ++it;
        if (at < done + 12) continue;
        const size_t name = at - 8, body = name + 32;
        if (body > in.size()) break;
        const uint32_t size = rd32(&in[name - 4]);
        if (body + uint64_t(size) > in.size() || !isPack(&in[body], size)) continue;
        const Bytes pack = rebuildPack(&in[body], size, vags, changed);
        out.insert(out.end(), in.begin() + long(done), in.begin() + long(name - 4));
        uint8_t n[4]; wr32(n, uint32_t(pack.size()));
        out.insert(out.end(), n, n + 4);
        out.insert(out.end(), in.begin() + long(name), in.begin() + long(body));
        out.insert(out.end(), pack.begin(), pack.end());
        done = body + size;
        it = in.begin() + long(done);
    }
    out.insert(out.end(), in.begin() + long(done), in.end());
    return out;
}

static bool endsWith(const std::string& s, const char* e) { const size_t n = strlen(e); return s.size() >= n && !s.compare(s.size() - n, n, e); }

static bool isSilent(const Pcm& pcm) {
    return std::all_of(pcm.samples.begin(), pcm.samples.end(), [](float v) { return v > -0.01f && v < 0.01f; });
}

// ED6_DT1A, the PC archive of battle voices. The .dir file is "LB DIR\x1a\0", u64 count, then 36-byte records:
// name[12], u32, size, size, size, time, offset in the .dat file.
static VagMap loadBattleVoices(const fs::path& folder) {
    const char* const damaged = "The battle voice files (ED6_DT1A) are damaged. Delete them and try again.";
    const auto names = loadBattleNames();
    const Bytes dir = readFile(folder / "ED6_DT1A.dir");
    File dat(folder / "ED6_DT1A.dat", "rb");
    const uint64_t size = dat.size();
    if (dir.size() < 16 || memcmp(dir.data(), "LB DIR", 6)) throw Error(damaged);
    VagMap out; size_t found = 0;
    for (size_t o = 16; o + 36 <= dir.size(); o += 36) {
        std::string name = lower(std::string(reinterpret_cast<const char*>(&dir[o]), strnlen(reinterpret_cast<const char*>(&dir[o]), 12)));
        name = name.substr(0, name.find_first_of(". "));
        if (!names.count(name)) continue;
        const uint32_t n = rd32(&dir[o + 16]), at = rd32(&dir[o + 32]);
        if (uint64_t(at) + n > size) throw Error(damaged);
        Bytes wav(n);
        dat.read(at, wav.data(), n);
        const Pcm pcm = decodeWav(wav);
        found++;
        // Three of Joshua's entries are empty here and in the US version alike: leave those as they are.
        if (!isSilent(pcm)) out[name + ".vag"] = encodeVag(pcm, name);
    }
    if (found != names.size()) throw Error(damaged);
    return out;
}

// The PC game also has an ED6_DT1A with the English voices, so only the known Japanese one counts.
static bool hasJapaneseBattleVoices(const fs::path& folder) {
    std::error_code ec;
    return fs::is_regular_file(folder / "ED6_DT1A.dir", ec) && fs::file_size(folder / "ED6_DT1A.dat", ec) == 69639246 &&
           md5(readFile(folder / "ED6_DT1A.dir")) == "d23d71326ad6546ba9683d9506397f91";
}

// ---------------------------------------------------------------- dialogue voices

// voice.pak, all integers u32 unless noted. Header (one sector): magic, voices, lines, items, index bytes,
// version, 0, 0. Index at sector 1: lines x {key, first item} sorted by key; (voices + 1) x {sector, size},
// entry 0 unused; items as u16 (voice numbers, 0xFFFF end of page, 0 end of line). Voices follow, one per
// group of sectors.
static uint64_t writePak(File& f, uint64_t base, const std::vector<Line>& lines, VoiceSource& source, int threads, Report& report, const Progress& progress) {
    std::vector<std::string> ids; std::unordered_map<std::string, uint16_t> number;
    std::set<std::string> missing;
    std::map<uint32_t, uint32_t> table; std::vector<uint16_t> items;
    for (const auto& line : lines) {
        std::vector<uint16_t> own; bool any = false;
        for (const auto& page : line.pages) {
            for (const auto& id : page) {
                auto it = number.find(id);
                if (it == number.end()) {
                    if (!source.ids().count(id)) { missing.insert(id); continue; }
                    ids.push_back(id);
                    it = number.emplace(id, uint16_t(ids.size())).first;
                }
                own.push_back(it->second); any = true;
            }
            own.push_back(0xFFFF);
        }
        if (!any) continue;
        own.push_back(0);
        table[line.key] = uint32_t(items.size());
        items.insert(items.end(), own.begin(), own.end());
    }
    report.lines = table.size(); report.voices = ids.size(); report.missing = missing.size();
    if (missing.size() > 100 || ids.size() > 0xFFF0) throw Error("Too many voice files are missing.");

    uint32_t indexBytes = uint32_t(8 * table.size() + 8 * (ids.size() + 1) + 2 * items.size());
    indexBytes = (indexBytes + 63) / 64 * 64;
    uint32_t sector = 1 + (indexBytes + kSector - 1) / kSector;
    std::vector<std::pair<uint32_t, uint32_t>> places(ids.size() + 1);

    // One thread reads the recordings, the workers convert them, and this thread writes the results in reading order.
    struct Job { std::string id; Bytes data; bool ready = false; };
    std::deque<std::shared_ptr<Job>> pending, order;
    std::mutex m; std::condition_variable cv;
    bool stop = false, finished = false; std::string failure;
    const size_t window = size_t(threads) * 8;
    auto fail = [&](const std::string& why) { { std::lock_guard<std::mutex> l(m); if (failure.empty()) failure = why; } cv.notify_all(); };
    std::vector<std::thread> pool;
    struct Join {
        std::vector<std::thread>& p; bool& s; std::condition_variable& c; std::mutex& m;
        ~Join() { { std::lock_guard<std::mutex> l(m); s = true; } c.notify_all(); for (auto& t : p) t.join(); }
    } join{pool, stop, cv, m};
    pool.emplace_back([&] {
        try {
            source.each(std::set<std::string>(ids.begin(), ids.end()), [&](const std::string& id, Bytes data) {
                auto job = std::make_shared<Job>();
                job->id = id; job->data = std::move(data);
                std::unique_lock<std::mutex> l(m);
                cv.wait(l, [&] { return stop || order.size() < window; });
                if (stop) return false;
                order.push_back(job); pending.push_back(job);
                l.unlock(); cv.notify_all();
                return true;
            });
        } catch (const std::exception& e) { fail(e.what()); return; }
        { std::lock_guard<std::mutex> l(m); finished = true; }
        cv.notify_all();
    });
    for (int t = 0; t < threads; t++) pool.emplace_back([&] {
        for (;;) {
            std::shared_ptr<Job> job;
            {
                std::unique_lock<std::mutex> l(m);
                cv.wait(l, [&] { return stop || finished || !pending.empty(); });
                if (stop || pending.empty()) return;
                job = pending.front(); pending.pop_front();
            }
            Bytes out;
            try { out = encodeAtrac3(decodeOgg(job->data)); }
            catch (const std::exception& e) { fail(std::string(e.what()) + "\nch" + job->id + ".ogg"); return; }
            { std::lock_guard<std::mutex> l(m); job->data = std::move(out); job->ready = true; }
            cv.notify_all();
        }
    });
    for (size_t i = 0; i < ids.size(); i++) {
        std::shared_ptr<Job> job;
        {
            std::unique_lock<std::mutex> l(m);
            cv.wait(l, [&] { return !failure.empty() || (!order.empty() && order.front()->ready) || (finished && order.empty()); });
            if (!failure.empty()) throw Error(failure);
            if (order.empty()) throw Error("Some voices could not be read.");
            job = order.front(); order.pop_front();
        }
        cv.notify_all();
        Bytes& b = job->data;
        if (b.size() > 512 * 1024) throw Error("A voice file is too long: ch" + job->id + ".ogg");
        places[number.at(job->id)] = {sector, uint32_t(b.size())};
        b.resize((b.size() + kSector - 1) / kSector * kSector);
        f.write(base + uint64_t(sector) * kSector, b.data(), b.size());
        sector += uint32_t(b.size() / kSector);
        if (i % 25 == 0 && !progress("voices", double(i) / double(ids.size()))) throw Cancelled();
    }

    Bytes index(indexBytes, 0);
    uint8_t* p = index.data();
    for (auto& [key, first] : table) { wr32(p, key); wr32(p + 4, first); p += 8; }
    for (auto& [s, n] : places) { wr32(p, s); wr32(p + 4, n); p += 8; }
    for (uint16_t v : items) { wr16(p, v); p += 2; }
    index.resize((index.size() + kSector - 1) / kSector * kSector);
    Bytes head(kSector);
    const uint32_t h[6] = {0x4B50565A, uint32_t(ids.size()), uint32_t(table.size()), uint32_t(items.size()), indexBytes, 2};
    for (int i = 0; i < 6; i++) wr32(&head[size_t(4 * i)], h[i]);
    f.write(base, head.data(), head.size());
    f.write(base + kSector, index.data(), index.size());
    return uint64_t(sector) * kSector;
}

// ---------------------------------------------------------------- build

static void copyFile(const fs::path& from, const fs::path& to, const Progress& progress) {
    File in(from, "rb"), out(to, "wb");
    const uint64_t size = in.size(); Bytes b(4 << 20);
    for (uint64_t o = 0; o < size;) {
        const size_t n = size_t(std::min<uint64_t>(b.size(), size - o));
        in.read(o, b.data(), n); out.write(o, b.data(), n); o += n;
        if (!progress("copy", double(o) / double(size))) throw Cancelled();
    }
    out.flush();
}

static bool hasVoices(Iso& iso) {
    try { iso.find(std::string("PSP_GAME/USRDIR/") + kPak); return true; } catch (const Error&) { return false; }
}

// Add keys to the line table of a finished voice.pak. The voices move forward when the table needs more room.
static uint64_t extendPak(File& out, uint64_t outBase, File& in, uint64_t inBase, uint64_t size, const Terms& terms, Report& report, const Progress& progress) {
    Bytes head(kSector);
    in.read(inBase, head.data(), head.size());
    const uint32_t voices = rd32(&head[4]), count = rd32(&head[8]), items = rd32(&head[12]), oldBytes = rd32(&head[16]);
    if (rd32(&head[0]) != 0x4B50565A || rd32(&head[20]) != 2 || 8 * uint64_t(count) + 8 * (uint64_t(voices) + 1) + 2 * uint64_t(items) > oldBytes || oldBytes > 4 << 20)
        throw Error("The voices in this disc image come from another version of the program. Use the original US image.");
    Bytes old(oldBytes);
    in.read(inBase + kSector, old.data(), old.size());
    std::map<uint32_t, uint32_t> table;
    for (uint32_t i = 0; i < count; i++) table[rd32(&old[8 * size_t(i)])] = rd32(&old[8 * size_t(i) + 4]);
    const auto original = table;
    for (const auto& [from, to] : terms.keys) { const auto t = original.find(from); if (t != original.end()) table[to] = t->second; }
    report.lines = original.size(); report.voices = voices;

    const uint32_t bytes = uint32_t((8 * table.size() + 8 * (size_t(voices) + 1) + 2 * size_t(items) + 63) / 64 * 64);
    const uint32_t first = 1 + (bytes + kSector - 1) / kSector, oldFirst = 1 + (oldBytes + kSector - 1) / kSector, shift = first - oldFirst;
    Bytes index((first - 1) * size_t(kSector));
    uint8_t* p = index.data();
    for (auto& [key, item] : table) { wr32(p, key); wr32(p + 4, item); p += 8; }
    for (uint32_t i = 0; i <= voices; i++, p += 8) {
        const uint8_t* v = &old[8 * (size_t(count) + i)];
        wr32(p, i ? rd32(v) + shift : 0); wr32(p + 4, rd32(v + 4));
    }
    memcpy(p, &old[8 * (size_t(count) + voices + 1)], 2 * size_t(items));
    wr32(&head[8], uint32_t(table.size())); wr32(&head[16], bytes);
    out.write(outBase, head.data(), head.size());
    out.write(outBase + kSector, index.data(), index.size());
    const uint64_t body = size - uint64_t(oldFirst) * kSector;
    Bytes b(4 << 20);
    for (uint64_t o = 0; o < body;) {
        const size_t n = size_t(std::min<uint64_t>(b.size(), body - o));
        in.read(inBase + uint64_t(oldFirst) * kSector + o, b.data(), n);
        out.write(outBase + uint64_t(first) * kSector + o, b.data(), n);
        o += n;
        if (!progress("voices", double(o) / double(body))) throw Cancelled();
    }
    return uint64_t(first) * kSector + body;
}

// An image that already has the voices only needs the new names, so nothing is downloaded or converted.
static Report update(const Options& opt, const Progress& progress) {
    Report report;
    const std::string pak = std::string("PSP_GAME/USRDIR/") + kPak, program = "PSP_GAME/SYSDIR/EBOOT.BIN", icon = "PSP_GAME/ICON0.PNG";
    const Terms terms = loadTerms();
    std::error_code ec;
    Iso source(opt.iso, false);
    if (!opt.newTerms) throw Error("This disc image already has the voices.");
    Bytes eboot = source.read(program);
    const Bytes picture = source.read(icon);
    if (!applyTermsToProgram(eboot)) throw Error("This disc image already has the voices and the names of the PC version.");
    // The images of this program have the voices, then the game program and the icon, which make room for a longer table.
    const Iso::Entry voices = source.find(pak);
    if (source.find(program).sector != voices.sector + (voices.size + kSector - 1) / kSector) throw Error("This disc image was changed after it got the voices. Use the original US image.");
    const auto space = fs::space(fs::absolute(opt.output).parent_path(), ec);
    if (!ec && space.available < fs::file_size(opt.iso) + (16ull << 20)) throw Error("There is not enough free disk space. The new image needs about 2.4 GB.");
    const fs::path temp = fs::path(opt.output).concat(".part");
    try {
        copyFile(opt.iso, temp, progress);
        Iso iso(temp, true);
        applyTerms(iso, terms, progress);
        {
            File in(opt.iso, "rb");
            iso.rewrite(pak, [&](File& f, uint64_t base) { return extendPak(f, base, in, uint64_t(voices.sector) * kSector, voices.size, terms, report, progress); });
        }
        // These two come after the voices, which now take their place.
        iso.moveToEnd(program, eboot);
        iso.moveToEnd(icon, picture);
        iso.finish();
    } catch (...) {
        fs::remove(temp, ec);
        throw;
    }
    fs::rename(temp, opt.output, ec);
    if (ec) { fs::remove(opt.output, ec); fs::rename(temp, opt.output); }
    progress("done", 1);
    return report;
}

Report build(const Options& opt, const Progress& progress) {
    Report report;
    std::error_code ec;
    if (fs::equivalent(opt.iso, opt.output, ec)) throw Error("Choose a different name for the new image. The original one is never changed.");
    if (!progress("check", 0)) throw Cancelled();

    // Check everything and prepare the small parts before writing 2 GB.
    auto lines = loadLines();
    const size_t originalLines = lines.size();
    const Terms terms = opt.newTerms ? loadTerms() : Terms();
    // A line with new words has a new key. The old one stays, as another script may have the same text.
    for (size_t i = 0; i < originalLines; i++) {
        const auto t = terms.keys.equal_range(lines[i].key);
        for (auto k = t.first; k != t.second; ++k) { Line copy = lines[i]; copy.key = k->second; lines.push_back(std::move(copy)); }
    }
    Bytes eboot;
    {
        Iso source(opt.iso, false);
        if (discId(source) != kDisc) throw Error("This is not the US version of Trails in the Sky FC (ULUS10540).");
        if (hasVoices(source)) return update(opt, progress);
        eboot = patchEboot(decryptEboot(source.read("PSP_GAME/SYSDIR/EBOOT.BIN")));
        if (opt.newTerms) applyTermsToProgram(eboot);
    }
    const auto space = fs::space(fs::absolute(opt.output).parent_path(), ec);
    if (!ec && space.available < fs::file_size(opt.iso) + (1100ull << 20)) throw Error("There is not enough free disk space. The new image needs about 2.4 GB.");

    if (!progress("battle", 0)) throw Cancelled();
    const bool own = opt.voices.empty();
    const fs::path archive = own ? opt.downloads / "voices-fc.7z" : opt.voices;
    // Battle voices: from the PC folder, from files placed next to the program, or downloaded.
    const bool pcBattle = !own && hasJapaneseBattleVoices(opt.voices), ownBattle = !pcBattle && !hasJapaneseBattleVoices(opt.downloads);
    const fs::path battle = pcBattle ? opt.voices : opt.downloads;
    if (ownBattle) for (const char* file : {"ED6_DT1A.dir", "ED6_DT1A.dat"}) download(std::string(kBattleUrl) + file, battle / file, progress);
    const VagMap vags = loadBattleVoices(battle);
    if (own) download(kVoicesUrl, archive, progress);
    auto source = openVoices(archive);

    const fs::path temp = fs::path(opt.output).concat(".part");
    try {
        copyFile(opt.iso, temp, progress);
        Iso iso(temp, true);
        std::vector<std::string> targets;
        for (auto& [name, l] : iso.listed())
            if (name.rfind("data/se/ed6t", 0) == 0 || endsWith(name, ".bcc") || endsWith(name, ".bcm")) targets.push_back(name);
        for (size_t i = 0; i < targets.size(); i++) {
            const std::string& name = targets[i];
            bool changed = false; Bytes data;
            if (endsWith(name, ".vag")) {
                const auto v = vags.find(name.substr(8));
                if (v != vags.end()) { data = v->second; changed = true; }
            } else {
                const Bytes old = iso.readListed(name);
                data = endsWith(name, ".bcm") ? rebuildMap(old, vags, changed) : isPack(old.data(), old.size()) ? rebuildPack(old.data(), old.size(), vags, changed) : old;
            }
            if (changed) { iso.replaceListed(name, data); report.battleFiles++; }
            if (i % 20 == 0 && !progress("battle", double(i) / double(targets.size()))) throw Cancelled();
        }
        if (opt.newTerms) applyTerms(iso, terms, progress);
        const int threads = opt.threads > 0 ? opt.threads : std::max(1u, std::thread::hardware_concurrency());
        iso.append("PSP_GAME/USRDIR", kPak, [&](File& f, uint64_t base) { return writePak(f, base, lines, *source, threads, report, progress); });
        iso.replace("PSP_GAME/SYSDIR/EBOOT.BIN", eboot);
        iso.replace("PSP_GAME/PARAM.SFO", addMemsize(iso.read("PSP_GAME/PARAM.SFO")));
        iso.replace("PSP_GAME/ICON0.PNG", labelIcon(iso.read("PSP_GAME/ICON0.PNG")));
        iso.finish();
    } catch (...) {
        fs::remove(temp, ec);
        throw;
    }
    fs::rename(temp, opt.output, ec);
    if (ec) { fs::remove(opt.output, ec); fs::rename(temp, opt.output); }
    report.lines -= lines.size() - originalLines;
    source.reset();
    // The downloaded files are no longer needed.
    if (own) fs::remove(archive, ec);
    if (ownBattle) for (const char* file : {"ED6_DT1A.dir", "ED6_DT1A.dat"}) fs::remove(battle / file, ec);
    progress("done", 1);
    return report;
}
