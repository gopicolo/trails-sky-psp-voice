// Audio conversion: Ogg Vorbis to ATRAC3 (dialogue), WAV to VAG (battle).
#pragma once
#include "util.h"

struct Pcm { int rate = 0; std::vector<float> samples; };   // mono, -1..1

Pcm decodeOgg(const Bytes& ogg);
Pcm decodeWav(const Bytes& wav);
Pcm resample(const Pcm& in, int rate);

Bytes encodeAtrac3(const Pcm& pcm);                         // ATRAC3 LP4, 66 kbit/s, 44.1 kHz, RIFF
Bytes encodeVag(const Pcm& pcm, const std::string& name);   // PSP ADPCM at 22.05 kHz
