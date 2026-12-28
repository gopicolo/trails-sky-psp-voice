#include "audio.h"
#include <algorithm>
#include <cmath>
#include <map>
#include <mutex>
#include <memory>
#include <numeric>

#include "atrac3denc.h"
#define STB_VORBIS_HEADER_ONLY
#include "stb_vorbis.c"

static constexpr double kPi = 3.14159265358979323846;

Pcm decodeOgg(const Bytes& ogg) {
    int channels = 0, rate = 0; short* data = nullptr;
    const int n = stb_vorbis_decode_memory(ogg.data(), int(ogg.size()), &channels, &rate, &data);
    std::unique_ptr<short, void (*)(void*)> hold(data, free);
    if (n <= 0 || channels < 1) throw Error("A voice file is damaged (not a valid Ogg Vorbis file).");
    Pcm out; out.rate = rate; out.samples.resize(size_t(n));
    for (int i = 0; i < n; i++) {
        int sum = 0;
        for (int c = 0; c < channels; c++) sum += data[i * channels + c];
        out.samples[size_t(i)] = float(sum) / float(channels) / 32768.0f;
    }
    return out;
}

// Rational resampling with a Kaiser-windowed sinc, one filter per output phase.
namespace {
struct Filter { int up, down, half; std::vector<float> taps; };

double bessel(double x) {
    double sum = 1, term = 1;
    for (int i = 1; i < 40; i++) { term *= (x / 2 / i) * (x / 2 / i); sum += term; }
    return sum;
}

std::shared_ptr<const Filter> filterFor(int from, int to) {
    static std::mutex lock;
    static std::map<std::pair<int, int>, std::shared_ptr<const Filter>> cache;
    std::lock_guard<std::mutex> guard(lock);
    auto& slot = cache[{from, to}];
    if (slot) return slot;
    auto f = std::make_shared<Filter>();
    const int g = std::gcd(from, to);
    f->up = to / g; f->down = from / g;
    const double cutoff = std::min(1.0, double(to) / from) * 0.95, width = 32 / cutoff, beta = 8.0;
    f->half = int(std::ceil(width));
    const int n = 2 * f->half;
    f->taps.resize(size_t(f->up) * size_t(n));
    for (int p = 0; p < f->up; p++) {
        double sum = 0;
        for (int i = 0; i < n; i++) {
            const double x = i - f->half + 1 - double(p) / f->up, w = x / width;
            const double sinc = x == 0 ? cutoff : std::sin(kPi * cutoff * x) / (kPi * x);
            const double v = std::fabs(w) < 1 ? sinc * bessel(beta * std::sqrt(1 - w * w)) / bessel(beta) : 0;
            f->taps[size_t(p) * size_t(n) + size_t(i)] = float(v); sum += v;
        }
        for (int i = 0; i < n; i++) f->taps[size_t(p) * size_t(n) + size_t(i)] /= float(sum);
    }
    return slot = f;
}
}  // namespace

Pcm resample(const Pcm& in, int rate) {
    if (in.rate == rate) return in;
    if (in.rate < 4000 || in.rate > 192000) throw Error("A voice file has an unsupported sample rate.");
    const auto f = filterFor(in.rate, rate);
    const int n = 2 * f->half;
    std::vector<float> x(in.samples.size() + 2 * size_t(n), 0.0f);
    std::copy(in.samples.begin(), in.samples.end(), x.begin() + n);
    Pcm out; out.rate = rate;
    out.samples.resize(size_t((uint64_t(in.samples.size()) * uint64_t(f->up) + uint64_t(f->down) - 1) / uint64_t(f->down)));
    for (size_t i = 0; i < out.samples.size(); i++) {
        const uint64_t t = uint64_t(i) * uint64_t(f->down);
        const float* s = &x[size_t(t / uint64_t(f->up)) + size_t(n - f->half + 1)];
        const float* c = &f->taps[size_t(t % uint64_t(f->up)) * size_t(n)];
        float v = 0;
        for (int k = 0; k < n; k++) v += s[k] * c[k];
        out.samples[i] = v;
    }
    return out;
}

namespace {
class MemoryOutput : public ICompressedOutput {
public:
    explicit MemoryOutput(Bytes& out) : out_(out) {}
    void WriteFrame(std::vector<char> d) override { out_.insert(out_.end(), d.begin(), d.end()); }
    std::string GetName() const override { return "memory"; }
    size_t GetChannelNum() const override { return 2; }
private:
    Bytes& out_;
};
constexpr int kFrame = 1024, kFrameBytes = 192;
// The voices are recorded at full scale and the decoder adds about 3 dB to joint stereo, so leave room for it.
constexpr float kLevel = 0.70710678f;
}  // namespace

Bytes encodeAtrac3(const Pcm& input) {
    const Pcm pcm = resample(input, 44100);
    Bytes frames;
    {
        NAtracDEnc::NAtrac3::TAtrac3EncoderSettings settings(64 * 1024, false, false, 2, 0);
        NAtracDEnc::TAtrac3Encoder encoder(TCompressedOutputPtr(new MemoryOutput(frames)), std::move(settings));
        auto process = encoder.GetLambda();
        const TPCMEngine::ProcessMeta meta = {2};
        // The decoder starts 1024 + 0x45 samples late, so the end needs that much padding, plus the
        // frame the encoder keeps back as look-ahead.
        const size_t total = (pcm.samples.size() + 1536 + kFrame - 1) / kFrame + 1;
        std::vector<float> block(2 * kFrame);
        for (size_t i = 0; i < total; i++) {
            for (size_t k = 0; k < kFrame; k++) {
                const size_t at = i * kFrame + k;
                block[2 * k] = block[2 * k + 1] = at < pcm.samples.size() ? std::clamp(pcm.samples[at] * kLevel, -1.0f, 1.0f) : 0.0f;
            }
            process(block.data(), meta);
        }
    }
    const uint32_t count = uint32_t(frames.size() / kFrameBytes);
    if (count < 2) throw Error("A voice file could not be converted.");
    frames.resize(size_t(count) * kFrameBytes);

    Bytes h(76);
    memcpy(&h[0], "RIFF", 4); wr32(&h[4], uint32_t(68 + frames.size())); memcpy(&h[8], "WAVEfmt ", 8); wr32(&h[16], 32);
    wr16(&h[20], 0x270); wr16(&h[22], 2); wr32(&h[24], 44100); wr32(&h[28], 44100 * kFrameBytes / kFrame); wr16(&h[32], kFrameBytes);
    wr16(&h[36], 14); wr16(&h[38], 1); wr32(&h[40], 0x1000); wr16(&h[44], 1); wr16(&h[46], 1); wr16(&h[48], 1);
    memcpy(&h[52], "fact", 4); wr32(&h[56], 8);
    // The firmware refuses the file (0x80630008) when this claims more samples than the frames can give.
    wr32(&h[60], count * kFrame - kFrame - 0x45); wr32(&h[64], kFrame);
    memcpy(&h[68], "data", 4); wr32(&h[72], uint32_t(frames.size()));
    h.insert(h.end(), frames.begin(), frames.end());
    return h;
}
