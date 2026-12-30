// Falcom's containers and compression, as used by the maps and data packs of Trails in the Sky on PSP.
#pragma once
#include "util.h"

Bytes unpackFalcom(const uint8_t* data, size_t size);
Bytes packFalcom(const Bytes& data);

// A container: u32 count four times, count x {name[16], u32 offset, u32 stored size, u32 unpacked size (0 = not
// packed), u32}, then the entries one after the other.
struct Container {
    struct Entry { std::string name; uint8_t record[32]; Bytes data; };
    std::vector<Entry> entries;

    explicit Container(const Bytes& file);
    static bool matches(const Bytes& file);
    Entry* find(const std::string& name);
    static Bytes content(const Entry& e);
    static void replace(Entry& e, const Bytes& data);   // packed again when the entry was packed
    Bytes save() const;
};
