#include "falcom.h"
#include <algorithm>

static constexpr size_t kChunk = 0x7FF0, kFar = 0x1FFF, kLongest = 269;
static const char* const kDamaged = "The disc image has a damaged data file.";

// Packed data: u32 size of what follows, u32 unpacked size, u32 chunks, then for each one {u16 size with these two bytes,
// data, u8 1 when another chunk follows}. The last chunk holds one byte that is not part of the data.
// Inside a chunk, single bits come from 16-bit words that are placed where the first of their bits is needed,
// between the whole bytes. The first word starts at bit 8.

namespace {

struct Reader {
    const uint8_t *p, *end; uint32_t word = 0; int left = 0;
    uint8_t byte() { if (p >= end) throw Error(kDamaged); return *p++; }
    void load() { word = byte(); word |= uint32_t(byte()) << 8; left = 16; }
    bool bit() { if (!left) load(); const bool v = word & 1; word >>= 1; left--; return v; }
    size_t bits(int n) {
        size_t v = 0;
        for (int i = 0; i < n % 8; i++) v = v << 1 | size_t(bit());
        for (int i = 0; i < n / 8; i++) v = v << 8 | byte();
        return v;
    }
    size_t count() {
        for (size_t n = 2; n < 6; n++) if (bit()) return n;
        return bit() ? 6 + bits(3) : 14 + bits(8);
    }
};

struct Writer {
    Bytes& out; size_t word; int used = 8;
    explicit Writer(Bytes& o) : out(o), word(o.size()) { out.insert(out.end(), 2, 0); }
    void bit(bool v) {
        if (used == 16) { word = out.size(); out.insert(out.end(), 2, 0); used = 0; }
        if (v) out[word + size_t(used / 8)] |= uint8_t(1 << used % 8);
        used++;
    }
    void bits(int n, size_t v) {
        for (int i = n; i-- > n / 8 * 8;) bit(v >> i & 1);
        for (int i = n / 8; i-- > 0;) out.push_back(uint8_t(v >> 8 * i));
    }
    void count(size_t n) {
        for (size_t i = 2; i < 6; i++) { bit(n == i); if (n == i) return; }
        bit(n < 14);
        if (n < 14) bits(3, n - 6); else bits(8, n - 14);
    }
};

}

static void unpackChunk(Reader& r, Bytes& out) {
    const size_t start = out.size();
    r.load(); r.word >>= 8; r.left = 8;
    auto copy = [&](size_t from, size_t n) {
        if (!from || from > out.size() - start) throw Error(kDamaged);
        while (n--) out.push_back(out[out.size() - from]);
    };
    for (;;) {
        if (!r.bit()) { out.push_back(r.byte()); continue; }
        if (!r.bit()) { const size_t from = r.bits(8); copy(from, r.count()); continue; }
        const size_t from = r.bits(13);
        if (from == 0) return;
        if (from == 1) { const size_t n = 14 + (r.bit() ? r.bits(12) : r.bits(4)); out.insert(out.end(), n, r.byte()); }
        else copy(from, r.count());
    }
}

Bytes unpackFalcom(const uint8_t* data, size_t size) {
    if (size < 12 || rd32(data) != size - 4) throw Error(kDamaged);
    const uint32_t total = rd32(data + 4), chunks = rd32(data + 8);
    Reader r{data + 12, data + size};
    Bytes out; out.reserve(size_t(total) + 1);
    for (uint32_t i = 0; i < chunks; i++) {
        r.byte(); r.byte();
        unpackChunk(r, out);
        r.byte();
    }
    if (out.size() < total) throw Error(kDamaged);
    out.resize(total);
    return out;
}

static int countBits(size_t n) { return n < 6 ? int(n) - 1 : n < 14 ? 8 : 13; }

// Finds the cheapest way to write the chunk, going from its end to its start.
static void packChunk(const uint8_t* in, size_t size, Bytes& out) {
    struct Step { uint32_t cost = 0; uint16_t length = 0, from = 0; };   // from 0 = a run of one byte
    struct Match { uint16_t nearLength = 0, nearFrom = 0, farLength = 0, farFrom = 0; };
    std::vector<Match> matches(size);
    std::vector<int32_t> head(0x10000, -1), previous(size, -1);
    for (size_t i = 0; i + 1 < size; i++) {
        const size_t pair = in[i] | size_t(in[i + 1]) << 8, most = std::min(kLongest, size - i);
        Match& m = matches[i];
        for (int32_t p = head[pair]; p >= 0 && i - size_t(p) <= kFar; p = previous[size_t(p)]) {
            const size_t from = i - size_t(p); size_t n = 2;
            while (n < most && in[size_t(p) + n] == in[i + n]) n++;
            if (from < 256) { if (n > m.nearLength) { m.nearLength = uint16_t(n); m.nearFrom = uint16_t(from); } }
            else if (n > m.farLength) { m.farLength = uint16_t(n); m.farFrom = uint16_t(from); }
            if (n == kLongest) break;
        }
        previous[i] = head[pair]; head[pair] = int32_t(i);
    }
    std::vector<Step> best(size + 1);
    size_t run = 0;
    for (size_t i = size; i-- > 0;) {
        run = i + 1 < size && in[i] == in[i + 1] ? run + 1 : 1;
        Step s{best[i + 1].cost + 9, 1, 0};
        auto consider = [&](size_t n, size_t from, int bits) {
            const uint32_t c = best[i + n].cost + uint32_t(bits);
            if (c < s.cost) s = {c, uint16_t(n), uint16_t(from)};
        };
        const Match& m = matches[i];
        for (size_t n = 2; n <= std::min<size_t>(13, m.nearLength); n++) consider(n, m.nearFrom, 10 + countBits(n));
        for (size_t n = 2; n <= std::min<size_t>(13, m.farLength); n++) consider(n, m.farFrom, 15 + countBits(n));
        if (m.nearLength > 13) consider(m.nearLength, m.nearFrom, 23);
        if (m.farLength > 13) consider(m.farLength, m.farFrom, 28);
        if (run >= 14) { const size_t n = std::min<size_t>(run, 14 + 0xFFF); consider(n, 0, n < 30 ? 28 : 36); }
        best[i] = s;
    }
    const size_t start = out.size();
    out.insert(out.end(), 2, 0);
    {
        Writer w(out);
        for (size_t i = 0; i < size; i += best[i].length) {
            const Step& s = best[i];
            w.bit(s.length > 1);
            if (s.length == 1) out.push_back(in[i]);
            else if (!s.from) {
                w.bit(true); w.bits(13, 1);
                const size_t n = size_t(s.length) - 14;
                w.bit(n >= 16); w.bits(n >= 16 ? 12 : 4, n);
                out.push_back(in[i]);
            } else {
                w.bit(s.from >= 256); w.bits(s.from >= 256 ? 13 : 8, s.from);
                w.count(s.length);
            }
        }
        w.bit(true); w.bit(true); w.bits(13, 0);
    }
    wr16(&out[start], uint16_t(out.size() - start));
}

Bytes packFalcom(const Bytes& data) {
    Bytes out(12);
    uint32_t chunks = 1; size_t last = 0;
    for (size_t o = 0; o < data.size(); o += kChunk, chunks++) { packChunk(&data[o], std::min(kChunk, data.size() - o), out); out.push_back(1); last = o; }
    const uint8_t extra[7] = {6, 0, 0, 6, data.empty() ? uint8_t(0) : data[last], 0, 0};   // one packed byte, no more chunks
    out.insert(out.end(), extra, extra + 7);
    wr32(&out[0], uint32_t(out.size() - 4)); wr32(&out[4], uint32_t(data.size())); wr32(&out[8], chunks);
    if (unpackFalcom(out.data(), out.size()) != data) throw Error("Internal error: the packed data is wrong.");
    return out;
}

// ---------------------------------------------------------------- containers

bool Container::matches(const Bytes& f) {
    if (f.size() < 48) return false;
    const uint32_t n = rd32(&f[0]);
    return n && n < 1000 && n == rd32(&f[4]) && n == rd32(&f[8]) && n == rd32(&f[12]) && 16 + 32 * size_t(n) <= f.size();
}

Container::Container(const Bytes& f) {
    if (!matches(f)) throw Error(kDamaged);
    for (uint32_t i = 0; i < rd32(&f[0]); i++) {
        const uint8_t* r = &f[16 + 32 * size_t(i)];
        const size_t at = rd32(r + 16), size = rd32(r + 20);
        if (at + size > f.size()) throw Error(kDamaged);
        Entry e;
        e.name = std::string(reinterpret_cast<const char*>(r), strnlen(reinterpret_cast<const char*>(r), 16));
        memcpy(e.record, r, 32);
        e.data.assign(f.begin() + long(at), f.begin() + long(at + size));
        entries.push_back(std::move(e));
    }
}

Container::Entry* Container::find(const std::string& name) {
    for (auto& e : entries) if (e.name == name) return &e;
    return nullptr;
}

Bytes Container::content(const Entry& e) { return rd32(e.record + 24) ? unpackFalcom(e.data.data(), e.data.size()) : e.data; }

void Container::replace(Entry& e, const Bytes& data) {
    if (rd32(e.record + 24)) { e.data = packFalcom(data); wr32(e.record + 24, uint32_t(data.size())); }
    else e.data = data;
}

Bytes Container::save() const {
    Bytes out(16 + 32 * entries.size());
    for (int i = 0; i < 4; i++) wr32(&out[size_t(4 * i)], uint32_t(entries.size()));
    for (size_t i = 0; i < entries.size(); i++) {
        uint8_t* r = &out[16 + 32 * i];
        memcpy(r, entries[i].record, 32);
        wr32(r + 16, uint32_t(out.size())); wr32(r + 20, uint32_t(entries[i].data.size()));
        out.insert(out.end(), entries[i].data.begin(), entries[i].data.end());
    }
    return out;
}
