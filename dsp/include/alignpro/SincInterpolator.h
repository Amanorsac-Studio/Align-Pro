// Windowed-sinc fractional interpolator shared by the real-time delay line and the ARA renderer.
// 32 taps, 512 phases with linear interpolation between them. A 3rd-order Lagrange interpolator
// loses about 2.5 dB at 15 kHz for a half-sample delay (48 kHz), which is audible on overheads
// and hats; this one is flat (< 0.1 dB) up to about 19 kHz.
// The constructor allocates; read() is RT-safe.
#pragma once
#include <vector>

namespace alignpro {

class SincInterpolator {
public:
    static constexpr int kTaps   = 32;
    static constexpr int kBefore = kTaps / 2 - 1;   ///< samples needed before the read index
    static constexpr int kAfter  = kTaps / 2;       ///< samples needed after the read index

    /// cutoff: 1 = full band; use hostRate / sourceRate (< 1) when reading a higher-rate source.
    explicit SincInterpolator(double cutoff = 1.0);

    /// Shared full-band table. Call once off the audio thread before using it there.
    static const SincInterpolator& fullBand();

    /// Coefficients for a read position `frac` (0..1) after sample 0: the result is
    /// sum(x[k - kBefore] * out[k]).
    void coefficients(double frac, float* out) const
    {
        const double p = frac * kPhases;
        int i = (int) p;
        if (i < 0) i = 0;
        if (i >= kPhases) i = kPhases - 1;
        const float f = (float) (p - i);
        const float* a = table_.data() + (size_t) i * kTaps;
        const float* b = a + kTaps;
        for (int k = 0; k < kTaps; ++k) out[k] = a[k] + (b[k] - a[k]) * f;
    }

    /// Value of the signal at x + frac. x[-kBefore .. kAfter] must be readable.
    float read(const float* x, double frac) const
    {
        float c[kTaps];
        coefficients(frac, c);
        float acc = 0.0f;
        for (int k = 0; k < kTaps; ++k) acc += x[k - kBefore] * c[k];
        return acc;
    }

private:
    static constexpr int kPhases = 512;
    std::vector<float> table_;   // (kPhases + 1) * kTaps
};

} // namespace alignpro
