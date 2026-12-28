// Command line front end, for Linux and for automated checks.
#include "build.h"
#include "audio.h"
#include "decrypt.h"
#include "iso.h"
#include <cstdio>

static void save(const fs::path& p, const Bytes& b) { File f(p, "wb"); f.write(0, b.data(), b.size()); }

int main(int argc, char** argv) {
    try {
        const std::string mode = argc > 1 ? argv[1] : "";
        if (mode == "build" && argc == 6) {
            Options o; o.iso = argv[2]; o.voices = argv[3]; o.battle = argv[4]; o.output = argv[5];
            int last = -1; std::string stage;
            const Report r = build(o, [&](const std::string& s, double f) {
                const int p = int(f * 100);
                if (s != stage || p != last) { printf("\r%-8s %3d%%", s.c_str(), p); fflush(stdout); stage = s; last = p; }
                return true;
            });
            printf("\nlines %zu, voices %zu, missing %zu, battle files %zu\n", r.lines, r.voices, r.missing, r.battleFiles);
            return 0;
        }
        if (mode == "battle" && argc == 4) { packBattleVoices(argv[2], argv[3]); return 0; }
        if (mode == "at3" && argc == 4) { save(argv[3], encodeAtrac3(decodeOgg(readFile(argv[2])))); return 0; }
        if (mode == "eboot" && argc == 4) { Iso i(argv[2], false); save(argv[3], decryptEboot(i.read("PSP_GAME/SYSDIR/EBOOT.BIN"))); return 0; }
        fprintf(stderr,
                "usage:\n"
                "  trails-voice-cli build <US.iso> <PC game folder or fc.7z> <battle_voices.pak> <output.iso>\n"
                "  trails-voice-cli battle <undub.iso> <battle_voices.pak>   collect the Japanese battle voices\n"
                "  trails-voice-cli eboot <US.iso> <output.elf>      decrypted game program, to rebuild games/fc/eboot.patch\n"
                "  trails-voice-cli at3 <in.ogg> <out.at3>\n");
        return 2;
    } catch (const std::exception& e) {
        fprintf(stderr, "\nerror: %s\n", e.what());
        return 1;
    }
}
