// Agent A - Real-time fractional delay line (windowed sinc; Lagrange below 16 samples).
// RT-SAFE after prepare(): no allocation, no locks in setDelaySamples()/process().
#pragma once
#include "SincInterpolator.h"
#include <vector>

namespace alignpro {

class FractionalDelayLine {
public:
    /// Allocates the internal buffer. maxDelaySamples is the largest total (integer + fractional)
    /// delay that will ever be requested.
    void prepare(double sampleRate, int maxDelaySamples, int maxBlockSize);
    void reset();

    /// Target delay in samples (may be fractional, >= 0, <= maxDelaySamples). Changes are
    /// smoothed over a few ms to avoid clicks. Safe to call from the audio thread.
    void setDelaySamples(double delaySamples);
    /// Jump to the delay immediately (e.g. on reset or when bypassed).
    void setDelaySamplesImmediate(double delaySamples);
    double currentDelaySamples() const { return currentDelay_; }
    int maxDelaySamples() const { return maxDelay_; }

    /// In-place mono processing.
    void process(float* buffer, int numSamples);

private:
    std::vector<float> buffer_;
    int    writePos_      = 0;
    int    mask_          = 0;
    double currentDelay_  = 0.0;
    double targetDelay_   = 0.0;
    double smoothCoeff_   = 0.0;
    int    maxDelay_      = 0;
    const SincInterpolator* sinc_ = nullptr;
};

} // namespace alignpro
