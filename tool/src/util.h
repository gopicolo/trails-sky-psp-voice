// Small shared helpers: byte access, files, errors.
#pragma once
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <functional>
#include <stdexcept>
#include <string>
#include <vector>

namespace fs = std::filesystem;
using Bytes = std::vector<uint8_t>;

// An error whose text is meant to be shown to the user as is.
struct Error : std::runtime_error { using std::runtime_error::runtime_error; };

inline uint16_t rd16(const uint8_t* p) { return uint16_t(p[0] | p[1] << 8); }
inline uint32_t rd32(const uint8_t* p) { return p[0] | p[1] << 8 | p[2] << 16 | uint32_t(p[3]) << 24; }
inline uint32_t rd32be(const uint8_t* p) { return uint32_t(p[0]) << 24 | p[1] << 16 | p[2] << 8 | p[3]; }
inline void wr16(uint8_t* p, uint16_t v) { p[0] = uint8_t(v); p[1] = uint8_t(v >> 8); }
inline void wr32(uint8_t* p, uint32_t v) { wr16(p, uint16_t(v)); wr16(p + 2, uint16_t(v >> 16)); }
inline void wr32be(uint8_t* p, uint32_t v) { p[0] = uint8_t(v >> 24); p[1] = uint8_t(v >> 16); p[2] = uint8_t(v >> 8); p[3] = uint8_t(v); }

// Files are opened through fs::path so that non-ASCII Windows paths work.
class File {
public:
    File(const fs::path& path, const char* mode);
    ~File();
    File(const File&) = delete;
    File& operator=(const File&) = delete;
    uint64_t size();
    void read(uint64_t offset, void* data, size_t n);
    void write(uint64_t offset, const void* data, size_t n);
    void flush();
    void close();
private:
    FILE* f_;
    std::string name_;
};

Bytes readFile(const fs::path& path);
std::string pathText(const fs::path& path);  // UTF-8, for messages
std::string lower(std::string s);
std::string md5(const Bytes& data);

// Progress: stage text and 0..1. Returning false cancels the build.
using Progress = std::function<bool(const std::string& stage, double fraction)>;
struct Cancelled : Error { Cancelled() : Error("Cancelled.") {} };
