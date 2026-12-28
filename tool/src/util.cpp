#include "util.h"
#include <algorithm>
#include <cmath>
#include <cstdio>

static FILE* openPath(const fs::path& path, const char* mode) {
#ifdef _WIN32
    std::wstring m(mode, mode + strlen(mode));
    return _wfopen(path.c_str(), m.c_str());
#else
    return fopen(path.c_str(), mode);
#endif
}

static bool seek(FILE* f, int64_t offset, int origin) {
#ifdef _WIN32
    return _fseeki64(f, offset, origin) == 0;
#else
    return fseeko(f, offset, origin) == 0;
#endif
}

std::string pathText(const fs::path& path) {
    auto s = path.u8string();
    return std::string(s.begin(), s.end());
}

File::File(const fs::path& path, const char* mode) : f_(openPath(path, mode)), name_(pathText(path)) {
    if (!f_) throw Error("Could not open the file:\n" + name_);
}
File::~File() { if (f_) fclose(f_); }

uint64_t File::size() {
    if (!seek(f_, 0, SEEK_END)) throw Error("Could not read the file:\n" + name_);
#ifdef _WIN32
    return uint64_t(_ftelli64(f_));
#else
    return uint64_t(ftello(f_));
#endif
}
void File::read(uint64_t offset, void* data, size_t n) {
    if (!seek(f_, int64_t(offset), SEEK_SET) || fread(data, 1, n, f_) != n)
        throw Error("Could not read the file (it may be damaged or incomplete):\n" + name_);
}
void File::write(uint64_t offset, const void* data, size_t n) {
    if (!seek(f_, int64_t(offset), SEEK_SET) || fwrite(data, 1, n, f_) != n)
        throw Error("Could not write the file. Is the disk full?\n" + name_);
}
void File::flush() {
    if (fflush(f_)) throw Error("Could not write the file. Is the disk full?\n" + name_);
}

void File::close() {
    FILE* f = f_;
    f_ = nullptr;
    if (f && fclose(f)) throw Error("Could not write the file. Is the disk full?\n" + name_);
}

Bytes readFile(const fs::path& path) {
    File f(path, "rb");
    Bytes b(size_t(f.size()));
    if (!b.empty()) f.read(0, b.data(), b.size());
    return b;
}

std::string lower(std::string s) {
    std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return char(c >= 'A' && c <= 'Z' ? c + 32 : c); });
    return s;
}

// RFC 1321, used only to recognise known files.
std::string md5(const Bytes& data) {
    static const int shifts[4][4] = {{7, 12, 17, 22}, {5, 9, 14, 20}, {4, 11, 16, 23}, {6, 10, 15, 21}};
    uint32_t h[4] = {0x67452301, 0xefcdab89, 0x98badcfe, 0x10325476}, k[64];
    for (int i = 0; i < 64; i++) k[i] = uint32_t(std::floor(std::fabs(std::sin(double(i + 1))) * 4294967296.0));
    Bytes m = data;
    m.push_back(0x80);
    while (m.size() % 64 != 56) m.push_back(0);
    const uint64_t bits = uint64_t(data.size()) * 8;
    for (int i = 0; i < 8; i++) m.push_back(uint8_t(bits >> (8 * i)));
    for (size_t o = 0; o < m.size(); o += 64) {
        uint32_t a = h[0], b = h[1], c = h[2], d = h[3];
        for (int i = 0; i < 64; i++) {
            uint32_t f; int g;
            if (i < 16) { f = (b & c) | (~b & d); g = i; }
            else if (i < 32) { f = (d & b) | (~d & c); g = (5 * i + 1) % 16; }
            else if (i < 48) { f = b ^ c ^ d; g = (3 * i + 5) % 16; }
            else { f = c ^ (b | ~d); g = (7 * i) % 16; }
            f += a + k[i] + rd32(&m[o + 4 * size_t(g)]);
            a = d; d = c; c = b;
            const int s = shifts[i / 16][i % 4];
            b += f << s | f >> (32 - s);
        }
        h[0] += a; h[1] += b; h[2] += c; h[3] += d;
    }
    char out[33];
    for (int i = 0; i < 16; i++) snprintf(out + 2 * i, 3, "%02x", (h[i / 4] >> (8 * (i % 4))) & 255);
    return out;
}
