// Where the dialogue recordings come from: the PC voice mod folder, or its 7z archive.
#pragma once
#include "util.h"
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

std::unique_ptr<VoiceSource> openVoices(const fs::path& folderOrArchive);
