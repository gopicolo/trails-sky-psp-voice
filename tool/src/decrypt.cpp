// Adapted from PPSSPP's Core/ELF/PrxDecrypter.cpp (GPL 2.0 or later), reduced to the one variant that
// the supported discs use (type 2, tag 0xD91613F0).
#include "decrypt.h"
#include <array>
#include <memory>
extern "C" {
#include "kirk_engine.h"
}

static constexpr uint32_t kTag = 0xD91613F0;
static constexpr int kKeyCode = 0x5D;
static const uint8_t kKey[16] = {0xEB, 0xFF, 0x40, 0xD8, 0xB4, 0x1A, 0xE1, 0x66, 0x91, 0x3B, 0x8F, 0x64, 0xB6, 0xFC, 0xB7, 0x12};

Bytes decryptEboot(const Bytes& in) {
    if (in.size() > 4 && !memcmp(in.data(), "\x7f" "ELF", 4)) return in;
    if (in.size() < 0x150 || memcmp(in.data(), "~PSP", 4) || rd32(&in[0xD0]) != kTag)
        throw Error("The game program (EBOOT.BIN) in this disc image is not the expected one.");
    const uint32_t size = rd32(&in[0xB0]);
    if (size > in.size()) throw Error("The game program (EBOOT.BIN) in this disc image is incomplete.");

    // Expand the key into a XOR buffer.
    std::array<uint8_t, 0x90> x;
    for (size_t i = 0; i < x.size(); i += 16) { memcpy(&x[i], kKey, 16); x[i] = uint8_t(i / 16); }
    kirk7(x.data(), x.data(), x.size(), kKeyCode);

    // Put the scattered header fields in order: tag, 0x58 zeros, id, SHA-1, KIRK header, metadata, PRX header.
    uint8_t h[0x150] = {};
    memcpy(h, &in[0xD0], 4);
    memcpy(h + 0x5C, &in[0x140], 0x10);
    memcpy(h + 0x6C, &in[0x12C], 0x14);
    memcpy(h + 0x80, &in[0x80], 0x30);
    memcpy(h + 0xB0, &in[0xC0], 0x10);
    memcpy(h + 0xC0, &in[0xB0], 0x10);
    memcpy(h + 0xD0, &in[0], 0x80);
    kirk7(h + 0x5C, h + 0x5C, 0x60, kKeyCode);

    SHA_CTX sha; uint8_t digest[20];
    SHAInit(&sha);
    SHAUpdate(&sha, h, 4);
    SHAUpdate(&sha, x.data(), 0x10);
    SHAUpdate(&sha, h + 4, 0x58);
    SHAUpdate(&sha, h + 0x5C, 0x10);
    SHAUpdate(&sha, h + 0x80, 0xD0);
    SHAFinal(digest, &sha);
    if (memcmp(digest, h + 0x6C, 20)) throw Error("The game program (EBOOT.BIN) in this disc image is damaged or modified.");

    // Build the KIRK command 1 block in front of the encrypted data and decrypt it.
    constexpr size_t offset = 0x150 - 0x90 - 0x80;
    Bytes work = in;
    uint8_t* block = &work[offset];
    memset(block, 0, 0x90);
    memcpy(block + 0x70, h + 0xC0, 0x10);
    memcpy(block + 0x90, h + 0xD0, 0x80);
    uint8_t part[0x40];
    for (int i = 0; i < 0x40; i++) part[i] = uint8_t(h[0x80 + i] ^ x[size_t(0x10 + i)]);
    kirk7(part, part, 0x40, kKeyCode);
    for (int i = 0; i < 0x40; i++) block[i] = uint8_t(part[i] ^ x[size_t(0x50 + i)]);
    reinterpret_cast<KIRK_CMD1_HEADER*>(block)->mode = 1;

    Bytes out(in.size() + 16);
    auto state = std::make_unique<KirkState>();
    kirk_init(state.get());
    if (kirk_sceUtilsBufferCopyWithRange(state.get(), out.data(), int(out.size()), block, int(work.size() - offset), KIRK_CMD_DECRYPT_PRIVATE))
        throw Error("The game program (EBOOT.BIN) in this disc image could not be decrypted.");
    out.resize(size);
    return out;
}
