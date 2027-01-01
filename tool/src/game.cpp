#include "game.h"

#define EMBEDDED(name) extern const uint8_t name##_begin[], name##_end[];
extern "C" {
EMBEDDED(fc_lines) EMBEDDED(fc_battle) EMBEDDED(fc_eboot) EMBEDDED(fc_terms)
EMBEDDED(sc_lines) EMBEDDED(sc_battle) EMBEDDED(sc_eboot) EMBEDDED(sc_terms)
EMBEDDED(third_lines) EMBEDDED(third_eboot)
}
#define BLOB(name) {name##_begin, name##_end}

const std::vector<Game> kGames = {
    {"Trails in the Sky FC", "fc", {"ULUS10540"}, {"Trails in the Sky FC (Voice).iso"},
     BLOB(fc_lines), BLOB(fc_battle), BLOB(fc_eboot), BLOB(fc_terms),
     "data/", {}, {"data/first.dat", "data/map3/*.map"}, "ED6_DT1A", 69639246, "d23d71326ad6546ba9683d9506397f91", 1100},
    {"Trails in the Sky SC", "sc", {"NPUH10191", "NPUH10197"}, {"Trails in the Sky SC - Disc 1 (Voice).iso", "Trails in the Sky SC - Disc 2 (Voice).iso"},
     BLOB(sc_lines), BLOB(sc_battle), BLOB(sc_eboot), BLOB(sc_terms),
     "data_sc/", {"data_sc/map5/dt0001.dat"}, {"data_sc/start.dat", "data_sc/joutyu.dat", "data_sc/map5/dt0001.dat", "data_sc/map4/*.mc1"}, "ED6_DT37", 100161384, "9ae70646ad17c6163a26206b802596d4", 1100},
    {"Trails in the Sky the 3rd", "3rd", {"ULJM05353"}, {"Trails in the Sky the 3rd (Voice).iso"},
     BLOB(third_lines), {}, BLOB(third_eboot), {},
     "data_3rd/", {}, {}, nullptr, 0, nullptr, 800, 768 * 1024, true},
};

const Game& findGame(const std::string& code) {
    for (const auto& g : kGames) if (code == g.code) return g;
    throw Error("Unknown game: " + code);
}
