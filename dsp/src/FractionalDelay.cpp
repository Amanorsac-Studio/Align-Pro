// Agent A - Real-time fractional delay line.
// Farrow-structured 3rd-order Lagrange interpolation; the four taps sit at integer delays
// base..base+3 and the polynomial is evaluated at t = delay - (base + 1), i.e. t in [0, 1)
// normally and t in [-1, 0) only when the delay is below one sample (base clamped to 0).
// Delays of 16 samples and more (the normal case: the plugin adds its lookahead) use the 32-tap
// windowed sinc instead, which stays flat to the top of the audible range.
// Delay changes are smoothed with a one-pole (~5 ms) per sample. No allocation after prepare().
#include "alignpro/FractionalDelay.h"

#include <algorithm>
#include <cmath>

namespace alignpro {

void FractionalDelayLine::prepare(double sampleRate, int maxDelaySamples, int maxBlockSize)
{
    maxDelay_ = std::max(0, maxDelaySamples);
    const int needed = maxDelay_ + std::max(1, maxBlockSize) + SincInterpolator::kTaps;
    int size = 16;
    while (size < needed) size <<= 1;
    buffer_.assign((size_t)size, 0.0f);
    mask_ = size - 1;

    const double sr = (sampleRate > 0.0) ? sampleRate : 48000.0;
    constexpr double kSmoothSeconds = 0.005;
    smoothCoeff_ = 1.0 - std::exp(-1.0 / (kSmoothSeconds * sr));

    sinc_         = &SincInterpolator::fullBand();
    writePos_     = 0;
    currentDelay_ = 0.0;
    targetDelay_  = 0.0;
}

void FractionalDelayLine::reset()
{
    std::fill(buffer_.begin(), buffer_.end(), 0.0f);
    writePos_     = 0;
    currentDelay_ = targetDelay_;
}

void FractionalDelayLine::setDelaySamples(double delaySamples)
{
    targetDelay_ = std::max(0.0, std::min((double)maxDelay_, delaySamples));
}

void FractionalDelayLine::setDelaySamplesImmediate(double delaySamples)
{
    targetDelay_  = std::max(0.0, std::min((double)maxDelay_, delaySamples));
    currentDelay_ = targetDelay_;
}

void FractionalDelayLine::process(float* buffer, int numSamples)
{
    if (buffer_.empty()) return;   // not prepared: pass through

    float* buf = buffer_.data();
    float  coeffs[SincInterpolator::kTaps];
    double coeffsFor = -1.0;   // fractional position the coefficients were computed for
    for (int n = 0; n < numSamples; ++n) {
        buf[writePos_] = buffer[n];

        // Smooth toward the target delay (snap when close so we settle to an exact value).
        const double diff = targetDelay_ - currentDelay_;
        if (std::fabs(diff) < 1e-7) currentDelay_ = targetDelay_;
        else                        currentDelay_ += smoothCoeff_ * diff;

        const double d = currentDelay_;
        if (d >= (double)SincInterpolator::kAfter) {
            // Read position = writePos_ - d, i.e. sample (writePos_ - ceil(d)) plus frac.
            const int    back = (int)std::ceil(d);
            const double frac = (double)back - d;
            if (frac != coeffsFor) {
                sinc_->coefficients(frac, coeffs);
                coeffsFor = frac;
            }
            const int first = writePos_ - back - SincInterpolator::kBefore;
            float acc = 0.0f;
            for (int k = 0; k < SincInterpolator::kTaps; ++k) acc += buf[(first + k) & mask_] * coeffs[k];
            buffer[n] = acc;
            writePos_ = (writePos_ + 1) & mask_;
            continue;
        }
        int base = (int)std::floor(d) - 1;
        if (base < 0) base = 0;
        const double t = d - (double)(base + 1);

        // Taps: x[k] is the sample at integer delay base + k (k = 0..3).
        const int rd = writePos_ - base;
        const double xm1 = buf[(rd    ) & mask_];   // delay base     (node -1)
        const double x0  = buf[(rd - 1) & mask_];   // delay base + 1 (node  0)
        const double x1  = buf[(rd - 2) & mask_];   // delay base + 2 (node  1)
        const double x2  = buf[(rd - 3) & mask_];   // delay base + 3 (node  2)

        // Farrow form of the 3rd-order Lagrange interpolator over nodes {-1, 0, 1, 2}.
        const double c0 = x0;
        const double c1 = -xm1 / 3.0 - x0 / 2.0 + x1 - x2 / 6.0;
        const double c2 =  xm1 / 2.0 - x0 + x1 / 2.0;
        const double c3 = -xm1 / 6.0 + x0 / 2.0 - x1 / 2.0 + x2 / 6.0;
        const double y  = ((c3 * t + c2) * t + c1) * t + c0;

        buffer[n] = (float)y;
        writePos_ = (writePos_ + 1) & mask_;
    }
}

} // namespace alignpro
