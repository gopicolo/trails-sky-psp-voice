// Where the dialogue recordings come from: the PC voice mod folder, or its 7z archive.
#pragma once
#include "util.h"
#include <map>
#include <memory>
#include <set>

class VoiceSource {
public:
    virtual ~VoiceSource() = default;
    // Ten-digit voice numbers this source has.
    const std::set<std::string>& ids() const { return ids_; }
    // Give the wanted recordings (Ogg Vorbis) one by one, in whatever order is fastest to read.
    // `take` returns false to stop.
    virtual void each(const std::set<std::string>& wanted, const std::function<bool(const std::string& id, Bytes data)>& take) = 0;

protected:
    std::set<std::string> ids_;
};

// Voices that were already converted, in one file: "TVC1", then {id[10], u16 0, u32 size, data} one after the other.
class VoiceCache {
public:
    explicit VoiceCache(const fs::path& path);
    bool has(const std::string& id) const { return places_.count(id); }
    Bytes read(const std::string& id);
    void add(const std::string& id, const Bytes& data);

private:
    std::unique_ptr<File> file_;
    uint64_t end_ = 4;
    std::map<std::string, std::pair<uint64_t, uint32_t>> places_;
};

std::unique_ptr<VoiceSource> openVoices(const fs::path& folderOrArchive);
