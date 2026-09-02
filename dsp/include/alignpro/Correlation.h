// Agent C - Correlation metering (Research Report, Section 6).
// RT-safe broadband correlation meter (~600 ms integration) plus offline multi-band helper.
#pragma once
#include <cstddef>
#include <vector>

namespace alignpro {

/// Running inter-channel correlation coefficient in -1..1 (+1 in phase, 0 uncorrelated, -1 inverted).
class CorrelationMeter {
public:
    void prepare(double sampleRate, double integrationMs = 600.0);
    void reset();
    /// Feed a block of the two signals. RT-safe.
    void process(const float* a, const float* b, int numSamples);
    float value() const;              ///< current coefficient (-1..1)

private:
    double coeff_ = 0.0;
    double sab_ = 0.0, saa_ = 0.0, sbb_ = 0.0;
};

/// Offline: correlation coefficient in logarithmically spaced bands (for the multi-band meter).
struct BandCorrelation { float centreHz = 0.0f; float value = 0.0f; };
std::vector<BandCorrelation> multibandCorrelation(const float* a, const float* b, size_t numSamples,
                                                  double sampleRate, int bandsPerOctave = 1,
                                                  float minHz = 31.25f, float maxHz = 16000.0f);

} // namespace alignpro
