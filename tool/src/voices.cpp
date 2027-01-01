#include "voices.h"
#include <algorithm>
extern "C" {
#include "7z.h"
#include "7zAlloc.h"
#include "7zCrc.h"
#include "Lzma2Dec.h"
#include "LzmaDec.h"
}

static const ISzAlloc g_Alloc = {SzAlloc, SzFree};

// "voice/ogg/ch0010000001.ogg" -> "0010000001", or empty when it is something else.
static std::string voiceId(std::string name) {
    name = lower(name.substr(name.find_last_of("/\\") + 1));
    if (name.size() != 16 || name.compare(0, 2, "ch") || name.compare(12, 4, ".ogg")) return "";
    const std::string id = name.substr(2, 10);
    return std::all_of(id.begin(), id.end(), [](char c) { return c >= '0' && c <= '9'; }) ? id : "";
}

namespace {

class FolderSource : public VoiceSource {
public:
    explicit FolderSource(const fs::path& folder) : folder_(folder) {
        for (const auto& e : fs::directory_iterator(folder)) {
            const std::string id = voiceId(pathText(e.path().filename()));
            if (!id.empty()) ids_.insert(id);
        }
    }
    void each(const std::set<std::string>& wanted, const std::function<bool(const std::string&, Bytes)>& take) override {
        for (const auto& id : wanted)
            if (!take(id, readFile(folder_ / ("ch" + id + ".ogg")))) return;
    }

private:
    fs::path folder_;
};

const char* const kDamaged = "The voice archive is damaged or incomplete. Delete it and try again.";

class ArchiveSource : public VoiceSource {
public:
    explicit ArchiveSource(const fs::path& path) : file_(path, "rb"), size_(file_.size()) {
        CrcGenerateTable();
        stream_.self = this;
        stream_.vt.Read = [](ISeekInStreamPtr p, void* buf, size_t* size) -> SRes {
            auto* a = reinterpret_cast<const Stream*>(p)->self;
            *size = size_t(std::min<uint64_t>(*size, a->size_ - a->at_));
            try { if (*size) a->file_.read(a->at_, buf, *size); } catch (...) { return SZ_ERROR_READ; }
            a->at_ += *size;
            return SZ_OK;
        };
        stream_.vt.Seek = [](ISeekInStreamPtr p, Int64* pos, ESzSeek origin) -> SRes {
            auto* a = reinterpret_cast<const Stream*>(p)->self;
            const int64_t to = *pos + (origin == SZ_SEEK_CUR ? int64_t(a->at_) : origin == SZ_SEEK_END ? int64_t(a->size_) : 0);
            if (to < 0 || uint64_t(to) > a->size_) return SZ_ERROR_READ;
            a->at_ = uint64_t(to); *pos = to;
            return SZ_OK;
        };
        LookToRead2_CreateVTable(&look_, False);
        buffer_.resize(1 << 18);
        look_.buf = buffer_.data(); look_.bufSize = buffer_.size(); look_.realStream = &stream_.vt;
        LookToRead2_INIT(&look_)
        SzArEx_Init(&db_);
        if (SzArEx_Open(&db_, &look_.vt, &g_Alloc, &g_Alloc) != SZ_OK) { SzArEx_Free(&db_, &g_Alloc); throw Error(kDamaged); }
        names_.resize(db_.NumFiles);
        for (UInt32 i = 0; i < db_.NumFiles; i++) {
            if (SzArEx_IsDir(&db_, i)) continue;
            std::vector<UInt16> w(SzArEx_GetFileNameUtf16(&db_, i, nullptr));
            SzArEx_GetFileNameUtf16(&db_, i, w.data());
            std::string s;
            for (UInt16 c : w) if (c) s += c < 128 ? char(c) : '?';
            names_[i] = voiceId(s);
            if (!names_[i].empty()) ids_.insert(names_[i]);
        }
    }
    ~ArchiveSource() override { SzArEx_Free(&db_, &g_Alloc); }

    void each(const std::set<std::string>& wanted, const std::function<bool(const std::string&, Bytes)>& take) override {
        std::set<std::string> done;   // a repeated name counts once
        for (UInt32 folder = 0; folder < db_.db.NumFolders; folder++) {
            const UInt32 first = db_.FolderToFile[folder], end = db_.FolderToFile[folder + 1];
            UInt32 last = first;      // decoding can stop after the last wanted file
            for (UInt32 i = first; i < end; i++) if (wanted.count(names_[i])) last = i + 1;
            if (last == first) continue;
            Decoder d(*this, folder);
            for (UInt32 i = first; i < last; i++) {
                if (db_.FileToFolder[i] != folder) continue;
                Bytes data(size_t(SzArEx_GetFileSize(&db_, i)));
                d.read(data.data(), data.size());
                if (SzBitWithVals_Check(&db_.CRCs, i) && CrcCalc(data.data(), data.size()) != db_.CRCs.Vals[i]) throw Error(kDamaged);
                if (wanted.count(names_[i]) && done.insert(names_[i]).second && !take(names_[i], std::move(data))) return;
            }
        }
    }

private:
    struct Stream { ISeekInStream vt; ArchiveSource* self; };

    // Decodes one solid block as a stream, so that memory use does not depend on its size.
    class Decoder {
    public:
        Decoder(ArchiveSource& a, UInt32 folder) : a_(a), in_(1 << 20) {
            const CSzAr& db = a.db_.db;
            CSzFolder f; CSzData sd;
            sd.Data = db.CodersData + db.FoCodersOffsets[folder];
            sd.Size = db.FoCodersOffsets[folder + 1] - db.FoCodersOffsets[folder];
            const Byte* props = sd.Data;
            if (SzGetNextFolderItem(&f, &sd) != SZ_OK) throw Error(kDamaged);
            method_ = f.NumCoders == 1 ? f.Coders[0].MethodID : 0xFFFFFFFF;
            const Byte* p = props + f.Coders[0].PropsOffset;
            pos_ = a.db_.dataPos + db.PackPositions[db.FoStartPackStreamIndex[folder]];
            end_ = a.db_.dataPos + db.PackPositions[db.FoStartPackStreamIndex[folder + 1]];
            Lzma2Dec_CONSTRUCT(&lzma2_) LzmaDec_CONSTRUCT(&lzma_)
            SRes r = SZ_OK;
            if (method_ == 0x21 && f.Coders[0].PropsSize == 1) { r = Lzma2Dec_Allocate(&lzma2_, p[0], &g_Alloc); Lzma2Dec_Init(&lzma2_); }
            else if (method_ == 0x30101 && f.Coders[0].PropsSize == 5) { r = LzmaDec_Allocate(&lzma_, p, 5, &g_Alloc); LzmaDec_Init(&lzma_); }
            else if (method_ != 0) throw Error("The voice archive uses a compression method that is not supported.");
            if (r != SZ_OK) throw Error("There is not enough memory to open the voice archive.");
        }
        ~Decoder() { Lzma2Dec_Free(&lzma2_, &g_Alloc); LzmaDec_Free(&lzma_, &g_Alloc); }

        void read(uint8_t* out, size_t n) {
            while (n) {
                if (have_ == used_) {
                    have_ = size_t(std::min<uint64_t>(in_.size(), end_ - pos_)); used_ = 0;
                    if (have_) a_.file_.read(pos_, in_.data(), have_);
                    pos_ += have_;
                }
                SizeT made = n, eaten = have_ - used_; ELzmaStatus status; SRes r = SZ_OK;
                if (method_ == 0x21) r = Lzma2Dec_DecodeToBuf(&lzma2_, out, &made, &in_[used_], &eaten, LZMA_FINISH_ANY, &status);
                else if (method_ == 0x30101) r = LzmaDec_DecodeToBuf(&lzma_, out, &made, &in_[used_], &eaten, LZMA_FINISH_ANY, &status);
                else { made = eaten = std::min(n, have_ - used_); memcpy(out, &in_[used_], made); }
                if (r != SZ_OK || (!made && !eaten)) throw Error(kDamaged);
                used_ += eaten; out += made; n -= made;
            }
        }

    private:
        ArchiveSource& a_;
        Bytes in_; size_t have_ = 0, used_ = 0;
        uint64_t pos_ = 0, end_ = 0;
        UInt32 method_ = 0;
        CLzma2Dec lzma2_; CLzmaDec lzma_;
    };

    File file_;
    uint64_t size_, at_ = 0;
    Stream stream_{};
    CLookToRead2 look_{};
    Bytes buffer_;
    CSzArEx db_{};
    std::vector<std::string> names_;
};

}  // namespace

VoiceCache::VoiceCache(const fs::path& path) {
    std::error_code ec;
    if (!fs::exists(path, ec)) File(path, "wb").write(0, "TVC1", 4);
    file_ = std::make_unique<File>(path, "r+b");
    const uint64_t size = file_->size();
    uint8_t h[16];
    if (size >= 4) file_->read(0, h, 4);
    if (size < 4 || memcmp(h, "TVC1", 4)) throw Error("This is not a voice cache: " + pathText(path));
    while (end_ + 16 <= size) {   // an interrupted build leaves an incomplete last record, which is written over
        file_->read(end_, h, 16);
        const uint32_t n = rd32(h + 12);
        if (!n || end_ + 16 + n > size) break;
        places_[std::string(reinterpret_cast<char*>(h), 10)] = {end_ + 16, n};
        end_ += 16 + uint64_t(n);
    }
}

Bytes VoiceCache::read(const std::string& id) {
    const auto& p = places_.at(id);
    Bytes b(p.second);
    file_->read(p.first, b.data(), b.size());
    return b;
}

void VoiceCache::add(const std::string& id, const Bytes& data) {
    uint8_t h[16] = {};
    memcpy(h, id.data(), std::min<size_t>(id.size(), 10));
    wr32(h + 12, uint32_t(data.size()));
    file_->write(end_, h, 16);
    file_->write(end_ + 16, data.data(), data.size());
    places_[id] = {end_ + 16, uint32_t(data.size())};
    end_ += 16 + data.size();
}

std::unique_ptr<VoiceSource> openVoices(const fs::path& path) {
    std::error_code ec;
    std::unique_ptr<VoiceSource> v;
    if (fs::is_regular_file(path, ec)) v = std::make_unique<ArchiveSource>(path);
    else if (fs::is_directory(path / "voice" / "ogg", ec)) v = std::make_unique<FolderSource>(path / "voice" / "ogg");
    else if (fs::is_directory(path, ec)) v = std::make_unique<FolderSource>(path);
    if (!v || v->ids().size() < 20000) throw Error("The voice files were not found, or some are missing:\n" + pathText(path));
    return v;
}
