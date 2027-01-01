// Command line front end, for Linux and for automated checks.
#include "build.h"
#include "crash.h"
#include "audio.h"
#include "decrypt.h"
#include "iso.h"
#include <cstdio>
#include <iostream>
#include <map>

static void save(const fs::path& p, const Bytes& b) { File f(p, "wb"); f.write(0, b.data(), b.size()); }

static void run(const Options& o) {
    int last = -1; std::string stage;
    const Report r = build(o, [&](const std::string& s, double f) {
        const int p = int(f * 100);
        if (s != stage || p != last) { printf("\r%-8s %3d%%", s.c_str(), p); fflush(stdout); stage = s; last = p; }
        return true;
    });
    printf("\nlines %zu, voices %zu, missing %zu, battle files %zu\n", r.lines, r.voices, r.missing, r.battleFiles);
}

int main(int argc, char** argv) {
    reportCrashes();
    std::cerr.rdbuf(nullptr);   // the encoder reports every clipped sample
    try {
        const std::string mode = argc > 1 ? argv[1] : "";
        if ((mode == "update" && argc == 4) || (mode == "build" && argc >= 6)) {
            Options o; o.iso = fs::path(argv[2]); o.output = fs::path(argv[argc == 4 ? 3 : 5]);
            if (argc > 4) { o.voices = argv[3]; o.downloads = argv[4]; }
            for (int i = 6; i < argc; i++) {
                if (!strcmp(argv[i], "--old-terms")) o.newTerms = false;
                else if (!strcmp(argv[i], "--cache") && i + 1 < argc) o.cache = argv[++i];
                else throw Error(std::string("Unknown option: ") + argv[i]);
            }
            run(o);
            return 0;
        }
        if (mode == "folder" && argc == 5) {
            const fs::path folder = argv[2], work = argv[4];
            std::map<std::string, fs::path> found;   // new name -> original
            for (const auto& e : fs::directory_iterator(folder)) {
                if (lower(pathText(e.path().extension())) != ".iso") continue;
                try {
                    const Disc d = identify(e.path());
                    if (d.voiced) continue;
                    // The Japanese and the translated image of a game can be together: the newest one is used.
                    fs::path& iso = found[d.game->outputs[d.index]];
                    if (iso.empty() || fs::last_write_time(iso) < fs::last_write_time(e.path())) iso = e.path();
                } catch (const std::exception&) {}
            }
            if (found.empty()) throw Error("There are no supported original disc images in this folder.");
            for (const auto& [name, iso] : found) {
                Options o; o.iso = iso; o.output = folder / name; o.voices = argv[3]; o.downloads = work;
                o.cache = work / (std::string("voices-") + identify(iso).game->code + ".cache");
                printf("%s\n  from %s\n", name.c_str(), pathText(iso.filename()).c_str());
                run(o);
            }
            return 0;
        }
        if (mode == "at3" && argc == 4) { save(argv[3], encodeAtrac3(decodeOgg(readFile(argv[2])))); return 0; }
        if (mode == "eboot" && argc == 4) { Iso i(argv[2], false); save(argv[3], decryptEboot(i.read("PSP_GAME/SYSDIR/EBOOT.BIN"))); return 0; }
        fprintf(stderr,
                "usage:\n"
                "  trails-voice-cli build <US.iso> <PC game folder or 7z> <folder with the battle voices> <output.iso> [--old-terms] [--cache <file>]\n"
                "  trails-voice-cli folder <folder> <PC game folder or 7z> <work folder>   every original image of a folder, keeping the converted voices\n"
                "  trails-voice-cli update <voiced.iso> <output.iso>  add the names of the PC version to a finished image\n"
                "  trails-voice-cli eboot <US.iso> <output.elf>      decrypted game program, to rebuild eboot.patch\n"
                "  trails-voice-cli at3 <in.ogg> <out.at3>\n");
        return 2;
    } catch (const std::exception& e) {
        fprintf(stderr, "\nerror: %s\n", e.what());
        return 1;
    }
}
