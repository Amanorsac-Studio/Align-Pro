// Agent A - Time Alignment Core (Technical Spec, Section 1; Architecture decision D2).
//
// GCC with PHAT-beta weighting, band-limited to energy-bearing bins, averaged over overlapping
// Hann blocks in the cross-spectrum domain, followed by sub-sample refinement (parabolic,
// windowed-sinc or phase-slope) and absolute polarity detection.
//
// Sign convention (Types.h): the result is the delay to APPLY to the target. With
//   G = X_ref * conj(X_target)  and  r = IFFT(G)  we get  r[m] = sum_i ref[i+m] * target[i],
// so if the target arrives D samples later than the reference (target[i] = ref[i-D]) the
// peak sits at m = -D, which is exactly the delay we must apply (advance by D).
#include "alignpro/TimeAlignment.h"
#include "alignpro/FFT.h"

#include <algorithm>
#include <cmath>
#include <complex>
#include <vector>

namespace alignpro {

namespace {

constexpr double kPi = 3.14159265358979323846;

int nextPowerOfTwo(int n)
{
    int p = 2;
    while (p < n) p <<= 1;
    return p;
}

double sinc(double x)
{
    if (std::fabs(x) < 1e-12) return 1.0;
    return std::sin(kPi * x) / (kPi * x);
}

/// Blackman window as used by the offline sinc kernels, evaluated at offset x for half-width hw.
double blackman(double x, int hw)
{
    const double d = (double)(hw + 1);
    return 0.42 + 0.5 * std::cos(kPi * x / d) + 0.08 * std::cos(2.0 * kPi * x / d);
}

} // namespace

TimeAlignmentAnalyzer::TimeAlignmentAnalyzer(TimeAlignmentSettings settings)
    : settings_(settings)
{
    if (settings_.fftSize < 64) settings_.fftSize = 64;
    settings_.fftSize = nextPowerOfTwo(settings_.fftSize);
    if (settings_.sincHalfWidth < 1) settings_.sincHalfWidth = 1;
    if (settings_.phatBeta < 0.0f) settings_.phatBeta = 0.0f;
    if (settings_.phatBeta > 1.0f) settings_.phatBeta = 1.0f;
}

float TimeAlignmentAnalyzer::correlationCoefficient(const float* a, const float* b, size_t numSamples)
{
    if (numSamples == 0 || a == nullptr || b == nullptr) return 0.0f;

    double meanA = 0.0, meanB = 0.0;
    for (size_t i = 0; i < numSamples; ++i) { meanA += a[i]; meanB += b[i]; }
    meanA /= (double)numSamples;
    meanB /= (double)numSamples;

    double sab = 0.0, saa = 0.0, sbb = 0.0;
    for (size_t i = 0; i < numSamples; ++i) {
        const double da = a[i] - meanA;
        const double db = b[i] - meanB;
        sab += da * db;
        saa += da * da;
        sbb += db * db;
    }
    constexpr double kSilence = 1e-20;
    if (saa <= kSilence || sbb <= kSilence) return 0.0f;
    const double r = sab / std::sqrt(saa * sbb);
    return (float)std::max(-1.0, std::min(1.0, r));
}

std::vector<float> TimeAlignmentAnalyzer::applyDelayOffline(const float* in, size_t numSamples,
                                                            double delaySamples, bool invertPolarity)
{
    constexpr int hw = 32;
    const long n = (long)numSamples;
    std::vector<float> out(numSamples, 0.0f);
    if (n == 0 || in == nullptr) return out;

    const long   intPart = (long)std::floor(delaySamples);
    const double frac    = delaySamples - (double)intPart;
    const double sign    = invertPolarity ? -1.0 : 1.0;

    // Kernel is the same for every output sample: precompute the 2*hw+1 taps.
    // out[i] = in(i - delay); source sample base + k sits at time offset (k + frac) from that.
    double taps[2 * hw + 1];
    for (int k = -hw; k <= hw; ++k) {
        const double x = (double)k + frac;
        taps[k + hw] = sinc(x) * blackman(x, hw);
    }

    for (long i = 0; i < n; ++i) {
        double acc = 0.0;
        const long base = i - intPart;
        long kStart = -hw, kEnd = hw;
        if (base + kStart < 0)     kStart = -base;
        if (base + kEnd >= n)      kEnd   = n - 1 - base;
        for (long k = kStart; k <= kEnd; ++k)
            acc += (double)in[(size_t)(base + k)] * taps[k + hw];
        out[(size_t)i] = (float)(sign * acc);
    }
    return out;
}

AlignmentResult TimeAlignmentAnalyzer::analyze(int trackId, const float* reference, const float* target,
                                               size_t numSamples) const
{
    AlignmentResult result;
    result.trackId = trackId;

    const int    N   = settings_.fftSize;
    const int    hop = N / 2;
    const double sr  = settings_.sampleRate;

    int maxLag = (int)std::lround(settings_.maxDelayMs * sr / 1000.0);
    maxLag = std::max(1, std::min(maxLag, N - 1));
    lastMaxLag_ = maxLag;
    lastCorrelation_.assign((size_t)(2 * maxLag + 1), 0.0f);

    if (numSamples == 0 || reference == nullptr || target == nullptr) return result;

    // Zero-padded transform length: at least 2N and large enough that the linear correlation of
    // two N-sample blocks is wrap-free for every lag we ever read (|lag| <= 2*maxLag, see pass 2).
    const int N2 = std::max(2 * N, nextPowerOfTwo(N + 2 * maxLag));

    FFT fft(N2);
    const int half = N2 / 2;
    std::vector<std::complex<float>>  buf((size_t)N2), spec((size_t)N2);
    std::vector<std::complex<double>> accum((size_t)N2), cross((size_t)half + 1);
    std::vector<double> mag((size_t)half + 1);
    std::vector<double> window((size_t)N);
    for (int i = 0; i < N; ++i)
        window[(size_t)i] = 0.5 - 0.5 * std::cos(2.0 * kPi * (double)i / (double)N);

    const double beta      = (double)settings_.phatBeta;
    const double threshLin = std::pow(10.0, -(double)settings_.bandLimitDb / 20.0);

    size_t numBlocks = 1;
    if (numSamples > (size_t)N) numBlocks = (numSamples - (size_t)N + (size_t)hop - 1) / (size_t)hop + 1;

    // ---- Weighted cross-spectrum accumulation over Hann blocks (50 % overlap) --------------------
    // The target block is read pre-advanced by `preShift` samples (tgt'[i] = target[i - preShift]),
    // so the correlation peak lands at lag (-D - preShift). Windowing both blocks keeps the
    // correlation symmetric about its peak up to a tilt proportional to the residual lag, which is
    // why the sub-sample estimate is made on a second pass with preShift == the integer estimate.
    // Performance: both real blocks are packed into ONE complex FFT (ref -> real part, target ->
    // imaginary part) and separated in the frequency domain; the cross-spectrum of two real
    // signals is conjugate-symmetric, so only bins 0..N2/2 are weighted and the rest mirrored.
    // `blockStride` > 1 skips blocks (used by the coarse pass, where every block is redundant).
    auto accumulate = [&](long preShift, size_t blockStride) -> int {
        std::fill(accum.begin(), accum.end(), std::complex<double>(0.0, 0.0));
        int used = 0;
        for (size_t b = 0; b < numBlocks; b += blockStride) {
            const long start = (long)(b * (size_t)hop);
            double energyRef = 0.0, energyTgt = 0.0;
            for (int i = 0; i < N2; ++i) {
                float r = 0.0f, t = 0.0f;
                if (i < N) {
                    const float w = (float)window[(size_t)i];
                    const long refIdx = start + (long)i;
                    const long tgtIdx = start + (long)i - preShift;
                    if (refIdx < (long)numSamples) r = reference[(size_t)refIdx] * w;
                    if (tgtIdx >= 0 && tgtIdx < (long)numSamples) t = target[(size_t)tgtIdx] * w;
                }
                buf[(size_t)i] = std::complex<float>(r, t);
                energyRef += (double)r * r;
                energyTgt += (double)t * t;
            }
            if (energyRef <= 1e-12 || energyTgt <= 1e-12) continue;   // silent block: nothing to learn

            fft.forward(buf.data(), buf.data());

            double peakMag = 0.0;
            for (int k = 0; k <= half; ++k) {
                const std::complex<double> zk = std::complex<double>(buf[(size_t)k]);
                const std::complex<double> zn = std::conj(std::complex<double>(buf[(size_t)((N2 - k) % N2)]));
                const std::complex<double> x = 0.5 * (zk + zn);                          // ref spectrum
                const std::complex<double> y = std::complex<double>(0.0, -0.5) * (zk - zn); // target spectrum
                const std::complex<double> g = x * std::conj(y);
                cross[(size_t)k] = g;
                mag[(size_t)k] = std::abs(g);
                if (mag[(size_t)k] > peakMag) peakMag = mag[(size_t)k];
            }
            if (peakMag <= 0.0) continue;

            const double thresh = peakMag * threshLin;
            for (int k = 0; k <= half; ++k) {
                const double m = mag[(size_t)k];
                if (m < thresh || m <= 0.0) continue;                   // band limiting
                const double w = (beta > 0.0) ? std::exp(-beta * std::log(m)) : 1.0;  // PHAT-beta weighting
                const std::complex<double> gw = cross[(size_t)k] * w;
                accum[(size_t)k] += gw;
                if (k != 0 && k != half) accum[(size_t)(N2 - k)] += std::conj(gw);
            }
            ++used;
        }
        return used;
    };

    // IFFT of the accumulated (scaled) cross-spectrum into `spec`; corrAt(m) reads lag m.
    auto computeCorrelation = [&]() {
        double accPeak = 0.0;
        for (int k = 0; k < N2; ++k) accPeak = std::max(accPeak, std::abs(accum[(size_t)k]));
        const double s = (accPeak > 0.0) ? 1.0 / accPeak : 1.0;   // keep floats well ranged
        for (int k = 0; k < N2; ++k) spec[(size_t)k] = std::complex<float>(accum[(size_t)k] * s);
        fft.inverse(spec.data(), spec.data());
    };
    auto corrAt = [&](long m) -> double {
        long idx = m % (long)N2;
        if (idx < 0) idx += N2;
        return (double)spec[(size_t)idx].real();
    };
    // Peak search over lags [lo, hi]; returns the lag, its signed value through the out-params.
    auto findPeak = [&](long lo, long hi, double& value) -> long {
        long   peakLag = lo;
        double best    = -1.0;
        value = 0.0;
        for (long m = lo; m <= hi; ++m) {
            const double v   = corrAt(m);
            const double cmp = settings_.detectPolarity ? std::fabs(v) : v;
            if (cmp > best) { best = cmp; value = v; peakLag = m; }
        }
        return peakLag;
    };

    // ---- Pass 1: integer lag over the full search window ----------------------------------------
    // The coarse pass only needs the integer peak: with 50 % overlap every other block is redundant.
    const size_t coarseStride = numBlocks >= 8 ? 2 : 1;
    if (accumulate(0, coarseStride) == 0) {
        result.correlationBefore = correlationCoefficient(reference, target, numSamples);
        result.correlationAfter  = result.correlationBefore;
        return result;
    }
    computeCorrelation();
    double peakVal = 0.0;
    const long coarseLag = findPeak(-maxLag, maxLag, peakVal);

    // ---- Pass 2: re-window the target on the aligned segment, refine around residual lag 0 -------
    // Reported lag = residual + coarseLag; keep it inside [-maxLag, maxLag].
    accumulate(coarseLag, 1);
    computeCorrelation();
    const long residualLag = findPeak(-maxLag - coarseLag, maxLag - coarseLag, peakVal);
    const long peakLag     = residualLag + coarseLag;
    const bool inverted    = settings_.detectPolarity && peakVal < 0.0;
    const double sign      = inverted ? -1.0 : 1.0;

    // Diagnostics copy in true-lag coordinates, normalised so the peak magnitude is 1.
    {
        double normPeak = 0.0;
        for (long m = -maxLag; m <= maxLag; ++m) normPeak = std::max(normPeak, std::fabs(corrAt(m - coarseLag)));
        const double s = (normPeak > 0.0) ? 1.0 / normPeak : 1.0;
        for (long m = -maxLag; m <= maxLag; ++m)
            lastCorrelation_[(size_t)(m + maxLag)] = (float)(corrAt(m - coarseLag) * s);
    }

    // ---- Sub-sample refinement (in the pass-2 lag domain, around residualLag) -------------------
    double delta = 0.0;
    switch (settings_.interpolation) {
    case TimeAlignmentSettings::Interpolation::Parabolic: {
        const double ym = sign * corrAt(residualLag - 1);
        const double y0 = sign * corrAt(residualLag);
        const double yp = sign * corrAt(residualLag + 1);
        const double denom = ym - 2.0 * y0 + yp;
        if (std::fabs(denom) > 1e-30) delta = 0.5 * (ym - yp) / denom;
        delta = std::max(-1.0, std::min(1.0, delta));
        break;
    }
    case TimeAlignmentSettings::Interpolation::Sinc: {
        const int hw = settings_.sincHalfWidth;
        // Windowed-sinc interpolation of the correlation function. The kernel weights are
        // normalised to sum to one at each evaluation point so the truncated kernel adds no ripple
        // on broad (low-frequency dominated) peaks, which would otherwise bias the maximum.
        auto interp = [&](double t) -> double {
            double acc = 0.0, wsum = 0.0;
            for (int k = -hw; k <= hw; ++k) {
                const double x = t - (double)k;
                const double h = sinc(x) * blackman(x, hw);
                acc  += corrAt(residualLag + k) * h;
                wsum += h;
            }
            return (std::fabs(wsum) > 1e-12) ? sign * acc / wsum : sign * acc;
        };
        // Golden-section search for the maximum on [-1, +1].
        const double gr = (std::sqrt(5.0) - 1.0) * 0.5;
        double lo = -1.0, hi = 1.0;
        double x1 = hi - gr * (hi - lo), x2 = lo + gr * (hi - lo);
        double f1 = interp(x1), f2 = interp(x2);
        for (int it = 0; it < 60; ++it) {
            if (f1 < f2) { lo = x1; x1 = x2; f1 = f2; x2 = lo + gr * (hi - lo); f2 = interp(x2); }
            else         { hi = x2; x2 = x1; f2 = f1; x1 = hi - gr * (hi - lo); f1 = interp(x1); }
        }
        delta = 0.5 * (lo + hi);
        break;
    }
    case TimeAlignmentSettings::Interpolation::PhaseSlope: {
        // Remove the integer lag (and polarity) from the accumulated cross-spectrum, then fit the
        // residual phase phi_k = -2*pi*k*delta/N2 with a weighted least-squares line through the
        // origin over the positive-frequency bins.
        double num = 0.0, den = 0.0;
        for (int k = 1; k < N2 / 2; ++k) {
            const std::complex<double> g = accum[(size_t)k];
            const double w = std::abs(g);
            if (w <= 0.0) continue;
            const double rot = 2.0 * kPi * (double)k * (double)residualLag / (double)N2;
            const std::complex<double> gShift = g * std::polar(1.0, rot) * sign;
            const double phi = std::arg(gShift);
            num += w * (double)k * phi;
            den += w * (double)k * (double)k;
        }
        if (den > 0.0) delta = -(num / den) * (double)N2 / (2.0 * kPi);
        delta = std::max(-1.0, std::min(1.0, delta));
        break;
    }
    }

    result.delaySamples     = (double)peakLag + delta;
    result.delayMs          = result.delaySamples * 1000.0 / sr;
    result.polarityInverted = inverted;

    // ---- Scores ----------------------------------------------------------------------------------
    result.correlationBefore = correlationCoefficient(reference, target, numSamples);
    const std::vector<float> aligned = applyDelayOffline(target, numSamples, result.delaySamples, inverted);
    result.correlationAfter  = correlationCoefficient(reference, aligned.data(), numSamples);
    result.correlationScore  = std::fabs(result.correlationAfter);
    return result;
}

} // namespace alignpro
