// Agent C - Correlation metering (Research Report, Section 6).
// CorrelationMeter: RT-safe exponentially weighted running sums (no allocation, no NaN).
// multibandCorrelation(): offline per-octave-band Pearson coefficient (allocation allowed).
#include "alignpro/Correlation.h"

#include <algorithm>
#include <cmath>

namespace alignpro {

// ----------------------------------------------------------------------------------------------
void CorrelationMeter::prepare(double sampleRate, double integrationMs) {
    const double samples = std::max(1.0, sampleRate * std::max(0.0, integrationMs) * 0.001);
    coeff_ = std::exp(-1.0 / samples);
    reset();
}

void CorrelationMeter::reset() { sab_ = saa_ = sbb_ = 0.0; }

void CorrelationMeter::process(const float* a, const float* b, int numSamples) {
    if (a == nullptr || b == nullptr || numSamples <= 0) return;
    const double c = coeff_, g = 1.0 - coeff_;
    double sab = sab_, saa = saa_, sbb = sbb_;
    for (int i = 0; i < numSamples; ++i) {
        const double x = a[i], y = b[i];
        sab = c * sab + g * (x * y);
        saa = c * saa + g * (x * x);
        sbb = c * sbb + g * (y * y);
    }
    // Guard against NaN/inf input poisoning the state forever.
    if (!std::isfinite(sab) || !std::isfinite(saa) || !std::isfinite(sbb)) { sab = saa = sbb = 0.0; }
    sab_ = sab; saa_ = saa; sbb_ = sbb;
}

float CorrelationMeter::value() const {
    const double den = std::sqrt(saa_ * sbb_);
    if (!(den > 1e-24)) return 0.0f;          // silence (also catches NaN)
    const double v = sab_ / den;
    return (float)std::min(1.0, std::max(-1.0, v));
}

// ----------------------------------------------------------------------------------------------
namespace {

// RBJ constant-0 dB-peak band-pass biquad.
struct BandPass {
    double b0 = 0, b1 = 0, b2 = 0, a1 = 0, a2 = 0;
    double x1 = 0, x2 = 0, y1 = 0, y2 = 0;
    void design(double f0, double q, double sampleRate) {
        const double w0 = 2.0 * 3.14159265358979323846 * f0 / sampleRate;
        const double alpha = std::sin(w0) / (2.0 * q), cw = std::cos(w0);
        const double a0 = 1.0 + alpha;
        b0 = alpha / a0; b1 = 0.0; b2 = -alpha / a0;
        a1 = -2.0 * cw / a0; a2 = (1.0 - alpha) / a0;
    }
    float tick(float in) {
        const double x = in;
        const double y = b0 * x + b1 * x1 + b2 * x2 - a1 * y1 - a2 * y2;
        x2 = x1; x1 = x; y2 = y1; y1 = y;
        return (float)y;
    }
};

// Two cascaded band-passes = 4th-order band-pass.
std::vector<float> bandFilter(const float* in, size_t n, double f0, double q, double sampleRate) {
    BandPass s1, s2;
    s1.design(f0, q, sampleRate);
    s2.design(f0, q, sampleRate);
    std::vector<float> out(n);
    for (size_t i = 0; i < n; ++i) out[i] = s2.tick(s1.tick(in[i]));
    return out;
}

float pearson(const std::vector<float>& a, const std::vector<float>& b) {
    const size_t n = a.size();
    if (n == 0) return 0.0f;
    double ma = 0, mb = 0;
    for (size_t i = 0; i < n; ++i) { ma += a[i]; mb += b[i]; }
    ma /= (double)n; mb /= (double)n;
    double sab = 0, saa = 0, sbb = 0;
    for (size_t i = 0; i < n; ++i) {
        const double x = a[i] - ma, y = b[i] - mb;
        sab += x * y; saa += x * x; sbb += y * y;
    }
    const double den = std::sqrt(saa * sbb);
    if (!(den > 1e-24)) return 0.0f;
    return (float)std::min(1.0, std::max(-1.0, sab / den));
}

} // namespace

std::vector<BandCorrelation> multibandCorrelation(const float* a, const float* b, size_t numSamples,
                                                  double sampleRate, int bandsPerOctave,
                                                  float minHz, float maxHz) {
    std::vector<BandCorrelation> bands;
    if (a == nullptr || b == nullptr || numSamples == 0 || sampleRate <= 0.0) return bands;
    bandsPerOctave = std::max(1, bandsPerOctave);
    // Bandwidth of one band in octaves -> Q (RBJ): Q = sqrt(2^bw) / (2^bw - 1).
    const double bw = 1.0 / (double)bandsPerOctave;
    const double q = std::sqrt(std::pow(2.0, bw)) / (std::pow(2.0, bw) - 1.0);
    const double nyquistLimit = sampleRate * 0.45;

    for (int k = 0;; ++k) {
        const double centre = (double)minHz * std::pow(2.0, (double)k / (double)bandsPerOctave);
        if (centre > (double)maxHz * 1.0001) break;
        if (centre >= nyquistLimit) break;
        const std::vector<float> fa = bandFilter(a, numSamples, centre, q, sampleRate);
        const std::vector<float> fb = bandFilter(b, numSamples, centre, q, sampleRate);
        BandCorrelation bc;
        bc.centreHz = (float)centre;
        bc.value = pearson(fa, fb);
        bands.push_back(bc);
    }
    return bands;
}

} // namespace alignpro
