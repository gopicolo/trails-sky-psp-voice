// Read and patch a PSP disc image, including the game's own file table (data.lst).
#pragma once
#include "util.h"
#include <map>
#include <memory>

class Iso {
public:
    struct Entry { uint64_t record; uint32_t sector, size; };        // ISO 9660 directory record
    struct Listed { uint32_t record, sector, size; };                // data.lst record

    Iso(const fs::path& path, bool writable);

    Entry find(const std::string& path);
    Bytes read(const Entry& e);
    Bytes read(const std::string& path) { return read(find(path)); }

    // Files the game opens by sector, keyed by lower-case path ("data/se/ed6t1000.vag").
    const std::map<std::string, Listed>& listed() const { return listed_; }
    Bytes readListed(const std::string& name);

    // Replace a file. It stays in place when it fits and moves to the end of the image otherwise.
    void replace(const std::string& path, const Bytes& data);
    void replaceListed(const std::string& name, const Bytes& data);

    // Append a new file to a directory. `write` receives the byte offset where the data goes and returns its size.
    void append(const std::string& directory, const std::string& name, const std::function<uint64_t(File&, uint64_t)>& write);

    // Write a file again from the sector where it starts. It must have room there, or only files that are moved after this.
    void rewrite(const std::string& path, const std::function<uint64_t(File&, uint64_t)>& write);
    void moveToEnd(const std::string& path, const Bytes& data);

    void finish();                                                   // write the tables and the volume size
    static constexpr uint32_t kSector = 2048;

private:
    std::vector<std::pair<std::string, Entry>> list(uint32_t sector, uint32_t size);
    uint32_t endSector();
    void setRecord(uint64_t record, uint32_t sector, uint32_t size);
    uint32_t store(const Entry& e, const Bytes& data);
    void parseListed();

    File f_;
    Entry lstEntry_{};
    Bytes lst_;
    std::map<std::string, Listed> listed_;
};
