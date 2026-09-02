// Shared synthetic test-signal generators for alignpro tests (Technical Spec, Agent F duties).
// Header-only, deterministic (fixed-seed PRNG), no dependencies.
#pragma once
#include <cmath>
#include <cstdint>
#include <vector>

namespace alignpro::synth {

constexpr double kPi = 3.14159265358979323846;

/// Deterministic xorshift PRNG producing uniform floats in [-1, 1).
struct Rng {
    uint64_t s;
    explicit Rng(uint64_t seed = 0x9E3779B97F4A7C15ull) : s(seed ? seed : 1) {}
    float next() {
        s ^= s << 13; s ^= s >> 7; s ^= s << 17;
        return (float)((s >> 11) * (1.0 / 9007199254740992.0)) * 2.0f - 1.0f;
    }
};

inline std::vector<float> whiteNoise(size_t n, uint64_t seed = 1) {
    Rng r(seed); std::vector<float> v(n);
    for (auto& x : v) x = r.next();
    return v;
}

/// Drum-like signal: sparse hits (one every `periodSamples`), each an exponentially decaying
/// sine burst (fundamental `hz`) with a short noisy click so that broadband transients exist.
inline std::vector<float> drumHits(size_t n, double sampleRate, double hz = 60.0,
                                   size_t periodSamples = 24000, double decaySec = 0.15, uint64_t seed = 7) {
    std::vector<float> v(n, 0.0f);
    Rng r(seed);
    for (size_t start = 1000; start < n; start += periodSamples) {
        for (size_t i = 0; start + i < n && i < (size_t)(sampleRate * decaySec * 6); ++i) {
            double t = (double)i / sampleRate;
            double env = std::exp(-t / decaySec);
            double click = (i < 96) ? r.next() * std::exp(-(double)i / 24.0) * 0.5 : 0.0;
            v[start + i] += (float)(env * std::sin(2.0 * kPi * hz * t) + click);
        }
    }
    return v;
}

/// Band-limited fractional delay via windowed sinc (Blackman, half-width `hw`). Positive delay
/// shifts the signal later. Output has the same length; edges are zero-filled.
inline std::vector<float> delaySinc(const std::vector<float>& in, double delaySamples, int hw = 32) {
    const long n = (long)in.size();
    std::vector<float> out(in.size(), 0.0f);
    const long intPart = (long)std::floor(delaySamples);
    const double frac = delaySamples - (double)intPart;
    for (long i = 0; i < n; ++i) {
        double acc = 0.0;
        for (long k = -hw; k <= hw; ++k) {
            const long src = i - intPart + k;
            if (src < 0 || src >= n) continue;
            const double x = (double)k - frac;   // sample src corresponds to time offset k - frac
            const double sinc = (std::fabs(x) < 1e-12) ? 1.0 : std::sin(kPi * x) / (kPi * x);
            const double w = 0.42 + 0.5 * std::cos(kPi * x / (hw + 1)) + 0.08 * std::cos(2.0 * kPi * x / (hw + 1));
            acc += in[(size_t)src] * sinc * w;
        }
        out[(size_t)i] = (float)acc;
    }
    return out;
}

inline std::vector<float> invert(std::vector<float> v) { for (auto& x : v) x = -x; return v; }

inline std::vector<float> mix(const std::vector<float>& a, const std::vector<float>& b, float gb) {
    std::vector<float> v(a.size());
    for (size_t i = 0; i < v.size(); ++i) v[i] = a[i] + gb * (i < b.size() ? b[i] : 0.0f);
    return v;
}

/// Apply one second-order all-pass (centre f0, quality q) offline. Phase-only distortion, used to
/// synthesise frequency-dependent phase drift between two "mics".
inline std::vector<float> allpass2(const std::vector<float>& in, double sampleRate, double f0, double q) {
    const double w0 = 2.0 * kPi * f0 / sampleRate, alpha = std::sin(w0) / (2.0 * q), cw = std::cos(w0);
    const double a0 = 1.0 + alpha;
    const double b0 = (1.0 - alpha) / a0, b1 = (-2.0 * cw) / a0, b2 = 1.0;
    const double a1 = (-2.0 * cw) / a0, a2 = (1.0 - alpha) / a0;
    std::vector<float> out(in.size());
    double x1 = 0, x2 = 0, y1 = 0, y2 = 0;
    for (size_t i = 0; i < in.size(); ++i) {
        const double x = in[i];
        const double y = b0 * x + b1 * x1 + b2 * x2 - a1 * y1 - a2 * y2;
        x2 = x1; x1 = x; y2 = y1; y1 = y;
        out[i] = (float)y;
    }
    return out;
}

/// First-order all-pass (90 degrees at f0).
inline std::vector<float> allpass1(const std::vector<float>& in, double sampleRate, double f0) {
    const double t = std::tan(kPi * f0 / sampleRate);
    const double c = (t - 1.0) / (t + 1.0);
    std::vector<float> out(in.size());
    double x1 = 0, y1 = 0;
    for (size_t i = 0; i < in.size(); ++i) {
        const double x = in[i];
        const double y = c * x + x1 - c * y1;
        x1 = x; y1 = y; out[i] = (float)y;
    }
    return out;
}

} // namespace alignpro::synth
