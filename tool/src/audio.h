// Audio conversion: Ogg Vorbis in, ATRAC3 out.
#pragma once
#include "util.h"

struct Pcm { int rate = 0; std::vector<float> samples; };   // mono, -1..1

Pcm decodeOgg(const Bytes& ogg);
Pcm resample(const Pcm& in, int rate);

Bytes encodeAtrac3(const Pcm& pcm);                         // ATRAC3 LP4, 66 kbit/s, 44.1 kHz, RIFF
