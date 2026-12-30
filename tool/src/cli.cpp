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
        if ((mode == "update" && argc == 4) || (mode == "build" && (argc == 6 || (argc == 7 && !strcmp(argv[6], "--old-terms"))))) {
            Options o; o.newTerms = argc != 7; o.iso = argv[2]; o.output = argv[argc == 4 ? 3 : 5];
            if (argc > 4) { o.voices = argv[3]; o.downloads = argv[4]; }
            int last = -1; std::string stage;
            const Report r = build(o, [&](const std::string& s, double f) {
                const int p = int(f * 100);
                if (s != stage || p != last) { printf("\r%-8s %3d%%", s.c_str(), p); fflush(stdout); stage = s; last = p; }
                return true;
            });
            printf("\nlines %zu, voices %zu, missing %zu, battle files %zu\n", r.lines, r.voices, r.missing, r.battleFiles);
            return 0;
        }
        if (mode == "at3" && argc == 4) { save(argv[3], encodeAtrac3(decodeOgg(readFile(argv[2])))); return 0; }
        if (mode == "eboot" && argc == 4) { Iso i(argv[2], false); save(argv[3], decryptEboot(i.read("PSP_GAME/SYSDIR/EBOOT.BIN"))); return 0; }
        fprintf(stderr,
                "usage:\n"
                "  trails-voice-cli build <US.iso> <PC game folder or fc.7z> <folder with ED6_DT1A> <output.iso> [--old-terms]\n"
                "  trails-voice-cli update <voiced.iso> <output.iso>  add the names of the PC version to a finished image\n"
                "  trails-voice-cli eboot <US.iso> <output.elf>      decrypted game program, to rebuild games/fc/eboot.patch\n"
                "  trails-voice-cli at3 <in.ogg> <out.at3>\n");
        return 2;
    } catch (const std::exception& e) {
        fprintf(stderr, "\nerror: %s\n", e.what());
        return 1;
    }
}
