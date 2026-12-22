#include "alignpro/SincInterpolator.h"

#include <algorithm>
#include <cmath>

namespace alignpro {

namespace {
constexpr double kPi = 3.14159265358979323846;

double besselI0(double x) {
    double sum = 1.0, term = 1.0;
    for (int k = 1; k < 40; ++k) {
        term *= (x / (2.0 * k)) * (x / (2.0 * k));
        sum += term;
    }
    return sum;
}
} // namespace

SincInterpolator::SincInterpolator(double cutoff) : table_((size_t)(kPhases + 1) * kTaps)
{
    cutoff = std::clamp(cutoff, 0.05, 1.0);
    constexpr double beta = 7.0;
    const double norm = besselI0(beta);
    for (int p = 0; p <= kPhases; ++p) {
        const double frac = (double)p / kPhases;
        float* row = table_.data() + (size_t)p * kTaps;
        double sum = 0.0;
        for (int k = 0; k < kTaps; ++k) {
            const double x = (double)(k - kBefore) - frac;
            const double u = x / (kTaps / 2.0);
            const double w = std::fabs(u) >= 1.0 ? 0.0 : besselI0(beta * std::sqrt(1.0 - u * u)) / norm;
            const double a = kPi * x * cutoff;
            const double s = std::fabs(a) < 1e-9 ? 1.0 : std::sin(a) / a;
            row[k] = (float)(s * w);
            sum += s * w;
        }
        for (int k = 0; k < kTaps; ++k) row[k] = (float)(row[k] / sum);   // exact unity gain at DC
    }
    if (cutoff >= 1.0)   // whole-sample positions are bit exact
        for (int p : {0, kPhases})
            for (int k = 0; k < kTaps; ++k)
                table_[(size_t)p * kTaps + (size_t)k] = (k == kBefore + (p == 0 ? 0 : 1)) ? 1.0f : 0.0f;
}

const SincInterpolator& SincInterpolator::fullBand()
{
    static const SincInterpolator instance(1.0);
    return instance;
}

} // namespace alignpro
