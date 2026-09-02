// Agent B - Spectral Phase Correction (Technical Spec Section 2, Research Report Section 2,
// Architecture decision D3: STFT for measurement only, static all-pass cascade for rendering).
//
// ---------------------------------------------------------------------------------------------
// SIGN CONVENTIONS
//   measureBandPhase() returns phaseDiffRad = arg(S_rt), S_rt = sum_frames X_ref * conj(X_target).
//   That is phase(reference) - phase(target): POSITIVE means the target LAGS the reference
//   (a target that is the reference passed through a causal all-pass, whose phase is negative,
//   measures as a positive difference).
//   cascadePhaseAt() is the true phase response phi_c(f) of the all-pass cascade. Filtering the
//   target through the cascade turns a measured difference D(f) into D(f) - phi_c(f), so the
//   design loop drives phi_c(f) towards D(f): the residual is r(f) = wrap(D(f) - phi_c(f)) and a
//   section added at band f0 gets rotationRad = +r(f0) (rotationRad IS the section's own phase
//   response at frequencyHz, before the user amount scaling).
//
// COEFFICIENT / ROTATION SCHEME (one shared function, realiseSection(), used by cascadePhaseAt,
// applyOffline and AllpassCascade so the analytic prediction always equals the rendered filter)
//   Every section is a bilinear-transformed analog all-pass, so its digital phase has a closed
//   form in W = tan(pi f / sr) and the prewarped centre K = tan(pi fc / sr):
//     order 1:  H(s) = (K - s) / (K + s)                     phase = -2 atan(W / K)      in (-pi, 0)
//     order 2:  H(s) = (s^2 - sK/Q + K^2) / (s^2 + sK/Q + K^2)
//                                                            phase = -2 atan2(W K / Q, K^2 - W^2)
//                                                                                        in (-2pi, 0)
//   A pure 2nd-order all-pass has phase exactly -pi at its own centre, so "rotation theta at f0"
//   is realised by OFFSETTING THE CENTRE: given the requested phase theta' = rotationRad * amount
//   mapped into (-2pi, 0] (a positive rotation is realised as theta - 2pi, which is the same
//   phasor), we solve phase(f0; K, Q) = theta' for K in closed form (a quadratic in K, one
//   positive root) and keep the section's Q. Order-1 sections do the same with K = W / tan(-theta'/2)
//   and are only usable for phases in (-pi, 0); anything else falls back to the order-2 solution.
//   The solved centre is clamped to [20 Hz, 0.45 * sr]; if the clamp bites the phase at f0 is no
//   longer exactly theta', but since cascadePhaseAt uses the same realisation the design loop and
//   the UI prediction still describe the rendered filter exactly. The mapping is continuous in
//   amount, and a section whose |rotationRad * amount| < 1e-4 is an exact bypass (b0 = 1).
//
// PRIVATE FFT
//   A small radix-2 complex FFT lives in the anonymous namespace below so this file compiles and
//   tests stand-alone. Only stft() touches it; swapping to alignpro::FFT later is a local change.
// ---------------------------------------------------------------------------------------------
#include "alignpro/PhaseCorrection.h"

#include <algorithm>
#include <cmath>
#include <complex>
#include <vector>

namespace alignpro {

namespace {

constexpr double kPi    = 3.14159265358979323846;
constexpr double kTwoPi = 2.0 * kPi;

inline double wrapPi(double x) {
    // Wrap to (-pi, pi].
    x = std::fmod(x + kPi, kTwoPi);
    if (x < 0.0) x += kTwoPi;
    x -= kPi;
    if (x <= -kPi) x += kTwoPi;
    return x;
}

// ----------------------------------------------------------------------------- private FFT ----
using cplx = std::complex<double>;

inline size_t nextPow2(size_t n) { size_t p = 1; while (p < n) p <<= 1; return p; }

// In-place iterative radix-2 complex FFT (forward, no scaling). n must be a power of two.
void fftInPlace(std::vector<cplx>& x) {
    const size_t n = x.size();
    for (size_t i = 1, j = 0; i < n; ++i) {
        size_t bit = n >> 1;
        for (; j & bit; bit >>= 1) j ^= bit;
        j ^= bit;
        if (i < j) std::swap(x[i], x[j]);
    }
    for (size_t len = 2; len <= n; len <<= 1) {
        const double ang = -kTwoPi / (double)len;
        const cplx wl(std::cos(ang), std::sin(ang));
        for (size_t i = 0; i < n; i += len) {
            cplx w(1.0, 0.0);
            for (size_t k = 0; k < len / 2; ++k) {
                const cplx u = x[i + k], v = x[i + k + len / 2] * w;
                x[i + k] = u + v;
                x[i + k + len / 2] = u - v;
                w *= wl;
            }
        }
    }
}

// Cross/auto-spectra accumulated over all STFT frames (Hann window). Bins 0..nfft/2.
struct CrossSpectrum {
    size_t nfft = 0;
    std::vector<cplx>   srt;   // sum X_r * conj(X_t)
    std::vector<double> srr;   // sum |X_r|^2
    std::vector<double> stt;   // sum |X_t|^2
};

CrossSpectrum accumulateCrossSpectrum(const float* ref, const float* tgt, size_t n, int fftSize, int hopSize) {
    CrossSpectrum cs;
    const size_t win  = (size_t)std::max(fftSize, 8);
    const size_t hop  = (size_t)std::max(hopSize, 1);
    const size_t nfft = nextPow2(win);
    cs.nfft = nfft;
    cs.srt.assign(nfft / 2 + 1, cplx(0.0, 0.0));
    cs.srr.assign(nfft / 2 + 1, 0.0);
    cs.stt.assign(nfft / 2 + 1, 0.0);
    if (n < win) return cs;

    std::vector<double> window(win);
    for (size_t i = 0; i < win; ++i) window[i] = 0.5 - 0.5 * std::cos(kTwoPi * (double)i / (double)win);

    std::vector<cplx> xr(nfft), xt(nfft);
    for (size_t start = 0; start + win <= n; start += hop) {
        for (size_t i = 0; i < nfft; ++i) {
            if (i < win) {
                xr[i] = cplx(window[i] * (double)ref[start + i], 0.0);
                xt[i] = cplx(window[i] * (double)tgt[start + i], 0.0);
            } else {
                xr[i] = xt[i] = cplx(0.0, 0.0);
            }
        }
        fftInPlace(xr);
        fftInPlace(xt);
        for (size_t k = 0; k <= nfft / 2; ++k) {
            cs.srt[k] += xr[k] * std::conj(xt[k]);
            cs.srr[k] += std::norm(xr[k]);
            cs.stt[k] += std::norm(xt[k]);
        }
    }
    return cs;
}

// ----------------------------------------------------------------- section realisation ----
struct RealisedSection {
    bool   bypass = true;
    int    order  = 2;
    double K      = 1.0;   // prewarped centre tan(pi fc / sr)
    double Q      = 0.707;
};

RealisedSection realiseSection(const AllpassSection& s, double sampleRate, float amount) {
    RealisedSection r;
    const double theta = (double)s.rotationRad * (double)amount;
    if (std::fabs(theta) < 1e-4 || sampleRate <= 0.0) return r;   // exact bypass

    const double f0 = std::clamp((double)s.frequencyHz, 10.0, 0.499 * sampleRate);
    const double W  = std::tan(kPi * f0 / sampleRate);
    const double Kmin = std::tan(kPi * 20.0 / sampleRate);
    const double Kmax = std::tan(kPi * 0.45);
    const double Q    = std::clamp((double)s.q, 0.1, 10.0);

    double th = wrapPi(theta);
    if (s.order == 1 && th >= kPi - 1e-9) th = -kPi;   // a half-turn is realisable as -pi
    if (s.order == 1 && th < 0.0) {
        // phase = -2 atan(W/K) = th  ->  K = W / tan(-th/2)
        const double t = std::tan(-th / 2.0);
        r.order  = 1;
        r.K      = std::clamp(W / std::max(t, 1e-12), Kmin, Kmax);
        r.Q      = Q;
        r.bypass = false;
        return r;
    }
    if (th > 0.0) th -= kTwoPi;               // realise positive rotations as theta - 2pi
    if (th >= 0.0) return r;                  // wrapped to exactly 0: nothing to do
    // Solve -2 atan2(W K / Q, K^2 - W^2) = th  ->  atan2(...) = u, u in (0, pi):
    //   tan u = (W K / Q) / (K^2 - W^2)  ->  sin(u) K^2 - (W cos(u) / Q) K - W^2 sin(u) = 0
    //   sin u > 0 on (0, pi), so the unique positive root is the '+' one; K > W iff cos u > 0,
    //   which puts atan2 in the right quadrant automatically.
    const double u = -th / 2.0, sn = std::max(std::sin(u), 1e-12), c = std::cos(u);
    const double b    = W * c / Q;
    const double disc = std::sqrt(b * b + 4.0 * sn * sn * W * W);
    const double K    = (b + disc) / (2.0 * sn);
    r.order  = 2;
    r.K      = std::clamp(K, Kmin, Kmax);
    r.Q      = Q;
    r.bypass = false;
    return r;
}

struct Coefs { double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0; };

Coefs coefficientsFor(const RealisedSection& r) {
    Coefs c;
    if (r.bypass) return c;
    if (r.order == 1) {
        const double g = (r.K - 1.0) / (r.K + 1.0);
        c.b0 = g; c.b1 = 1.0; c.b2 = 0.0; c.a1 = g; c.a2 = 0.0;
    } else {
        const double a0 = 1.0 + r.K / r.Q + r.K * r.K;
        c.a1 = 2.0 * (r.K * r.K - 1.0) / a0;
        c.a2 = (1.0 - r.K / r.Q + r.K * r.K) / a0;
        c.b0 = c.a2; c.b1 = c.a1; c.b2 = 1.0;
    }
    return c;
}

double sectionPhaseAt(const RealisedSection& r, double frequencyHz, double sampleRate) {
    if (r.bypass) return 0.0;
    const double W = std::tan(kPi * std::clamp(frequencyHz, 0.0, 0.4999 * sampleRate) / sampleRate);
    if (r.order == 1) return -2.0 * std::atan(W / r.K);
    return -2.0 * std::atan2(W * r.K / r.Q, r.K * r.K - W * W);
}

double cascadePhaseUnwrapped(const std::vector<AllpassSection>& sections, double f, double sr, float amount) {
    double phi = 0.0;
    for (const auto& s : sections) phi += sectionPhaseAt(realiseSection(s, sr, amount), f, sr);
    return phi;
}

} // namespace

// ===================================================================== PhaseCorrectionAnalyzer ==

PhaseCorrectionAnalyzer::PhaseCorrectionAnalyzer(PhaseCorrectionSettings settings) : settings_(settings) {}

std::vector<BandPhase> PhaseCorrectionAnalyzer::measureBandPhase(const float* reference, const float* target,
                                                                 size_t numSamples) const {
    const auto& st = settings_;
    const int bpo = std::max(st.bandsPerOctave, 1);
    const double fMin = std::max((double)st.minFrequencyHz, 1.0);
    const double fMax = std::max((double)st.maxFrequencyHz, fMin);
    const int numBands = (int)std::floor((double)bpo * std::log2(fMax / fMin) + 1e-9) + 1;

    std::vector<BandPhase> bands((size_t)numBands);
    for (int k = 0; k < numBands; ++k)
        bands[(size_t)k].centreHz = (float)(fMin * std::pow(2.0, (double)k / (double)bpo));
    if (!reference || !target || numSamples == 0) return bands;

    const CrossSpectrum cs = accumulateCrossSpectrum(reference, target, numSamples, st.fftSize, st.hopSize);

    // Per-band |S_rt|-weighted phasor sum, weight sum and weighted coherence sum.
    // Sums are divided by the band's bin count afterwards so that, in the cross-band smoothing,
    // a high band (many FFT bins) does not outweigh a low band (few bins) merely by bin count.
    std::vector<cplx>   P((size_t)numBands, cplx(0.0, 0.0));
    std::vector<double> A((size_t)numBands, 0.0), C((size_t)numBands, 0.0), N((size_t)numBands, 0.0);
    const double binHz = st.sampleRate / (double)cs.nfft;
    for (size_t bin = 1; bin < cs.srt.size(); ++bin) {
        const double f = (double)bin * binHz;
        const int k = (int)std::lround((double)bpo * std::log2(f / fMin));
        if (k < 0 || k >= numBands) continue;
        const double mag = std::abs(cs.srt[bin]);
        const double den = cs.srr[bin] * cs.stt[bin];
        const double coh = den > 1e-30 ? std::min(1.0, mag * mag / den) : 0.0;
        P[(size_t)k] += cs.srt[bin];
        A[(size_t)k] += mag;
        C[(size_t)k] += mag * coh;
        N[(size_t)k] += 1.0;
    }
    for (int k = 0; k < numBands; ++k) {
        if (N[(size_t)k] <= 0.0) continue;
        P[(size_t)k] /= N[(size_t)k];
        A[(size_t)k] /= N[(size_t)k];
        C[(size_t)k] /= N[(size_t)k];
    }

    // Gaussian smoothing across bands (on phasors, never on wrapped angles). Each band enters
    // the smoothing with a unit phasor weighted by its own coherence, so that a loud tonal band
    // (a kick fundamental) does not impose its phase on its quieter neighbours; inside a band the
    // bins are still |S_rt|-weighted.
    const double sigma = std::max((double)st.frequencySmoothingOctaves * (double)bpo, 1e-3);
    const int reach = std::max(1, (int)std::ceil(3.0 * sigma));
    for (int k = 0; k < numBands; ++k) {
        cplx p(0.0, 0.0); double wsum = 0.0, c = 0.0;
        for (int j = std::max(0, k - reach); j <= std::min(numBands - 1, k + reach); ++j) {
            if (A[(size_t)j] <= 1e-30) continue;
            const double d = (double)(j - k) / sigma;
            const double g = std::exp(-0.5 * d * d);
            const double cohJ = std::clamp(C[(size_t)j] / A[(size_t)j], 0.0, 1.0);
            const double w = g * (cohJ + 1e-6);
            p += w * (P[(size_t)j] / std::max(std::abs(P[(size_t)j]), 1e-300));
            wsum += w;
            c += w * cohJ;
        }
        auto& b = bands[(size_t)k];
        if (wsum > 1e-30 && std::abs(p) > 1e-30) {
            b.phaseDiffRad = (float)wrapPi(std::arg(p));
            b.coherence    = (float)std::clamp(c / wsum, 0.0, 1.0);
        } else {
            b.phaseDiffRad = 0.0f;
            b.coherence    = 0.0f;
        }
    }
    return bands;
}

float PhaseCorrectionAnalyzer::cascadePhaseAt(const std::vector<AllpassSection>& sections, float frequencyHz,
                                              double sampleRate, float amount) {
    return (float)wrapPi(cascadePhaseUnwrapped(sections, (double)frequencyHz, sampleRate, amount));
}

std::vector<float> PhaseCorrectionAnalyzer::applyOffline(const std::vector<AllpassSection>& sections,
                                                         const float* in, size_t numSamples,
                                                         double sampleRate, float amount) {
    std::vector<float> out(in, in + numSamples);
    for (const auto& s : sections) {
        const Coefs c = coefficientsFor(realiseSection(s, sampleRate, amount));
        double z1 = 0.0, z2 = 0.0;
        for (size_t i = 0; i < numSamples; ++i) {
            const double x = out[i];
            const double y = c.b0 * x + z1;
            z1 = c.b1 * x - c.a1 * y + z2;
            z2 = c.b2 * x - c.a2 * y;
            out[i] = (float)y;
        }
    }
    return out;
}

SpectralCorrection PhaseCorrectionAnalyzer::analyze(int trackId, const float* reference, const float* target,
                                                    size_t numSamples) const {
    const auto& st = settings_;
    SpectralCorrection sc;
    sc.trackId = trackId;
    sc.fftSize = st.fftSize;
    sc.hopSize = st.hopSize;
    sc.bandPhaseBefore = measureBandPhase(reference, target, numSamples);
    const auto& before = sc.bandPhaseBefore;
    const size_t nb = before.size();

    std::vector<double> weight(nb, 0.0);
    for (size_t k = 0; k < nb; ++k)
        weight[k] = before[k].coherence >= st.minCoherence ? (double)before[k].coherence : 0.0;

    // Residual per band for a candidate cascade, and the coherence-weighted objective.
    auto residuals = [&](const std::vector<AllpassSection>& secs, std::vector<double>& r) {
        double J = 0.0;
        for (size_t k = 0; k < nb; ++k) {
            const double phi = cascadePhaseUnwrapped(secs, (double)before[k].centreHz, st.sampleRate, 1.0f);
            r[k] = wrapPi((double)before[k].phaseDiffRad - phi);
            J += weight[k] * std::fabs(r[k]);
        }
        return J;
    };

    // Q candidates capped by maxQ (always keep at least one).
    std::vector<float> qCands;
    for (float q : {0.5f, 0.7f, 1.0f, 1.5f}) if (q <= st.maxQ + 1e-6f) qCands.push_back(q);
    if (qCands.empty()) qCands.push_back(std::max(st.maxQ, 0.1f));

    std::vector<AllpassSection> sections;
    std::vector<double> r(nb), rTry(nb);
    double J = residuals(sections, r);
    const int maxSections = std::max(st.maxSections, 0);

    // Candidate sections for the current residual: one per (coherent band with |r| >= minRotation,
    // order, Q). The rotation is the band's residual itself (section phase at f0 = residual).
    auto candidatesFor = [&](const std::vector<double>& res, std::vector<AllpassSection>& out) {
        out.clear();
        for (size_t k = 0; k < nb; ++k) {
            if (weight[k] <= 0.0 || std::fabs(res[k]) < (double)st.minRotationRad) continue;
            for (int order : {2, 1}) {
                // Order 1 realises phases in [-pi, 0) only (a +pi residual is the same as -pi).
                if (order == 1 && res[k] > 0.0 && res[k] < kPi - 1e-6) continue;
                for (float q : qCands) {
                    AllpassSection cand;
                    cand.frequencyHz = before[k].centreHz;
                    cand.q           = q;
                    cand.order       = order;
                    cand.rotationRad = (float)res[k];
                    out.push_back(cand);
                    if (order == 1) break;             // Q is irrelevant for first order
                }
            }
        }
    };

    // Greedy, deterministic design with a one-step lookahead: each iteration evaluates every
    // single candidate and every (candidate, follow-up candidate) pair and commits the best
    // single, or the best pair when the pair beats the best single by a clear margin (a first-
    // order tilt plus a second-order rotation is often only worthwhile together). Stops when no
    // coherent band needs rotating, when nothing improves, or when the cascade is full.
    std::vector<AllpassSection> cands, cands2;
    std::vector<double> rAfterFirst(nb);
    while ((int)sections.size() < maxSections) {
        double maxNeed = 0.0;
        for (size_t k = 0; k < nb; ++k)
            if (weight[k] > 0.0) maxNeed = std::max(maxNeed, std::fabs(r[k]));
        if (maxNeed < (double)st.minRotationRad) break;

        candidatesFor(r, cands);
        bool foundSingle = false, foundPair = false;
        double bestSingleJ = J, bestPairJ = J;
        AllpassSection bestSingle, bestPairA, bestPairB;
        const bool roomForPair = (int)sections.size() + 2 <= maxSections;
        for (const auto& cand : cands) {
            sections.push_back(cand);
            const double J1 = residuals(sections, rAfterFirst);
            if (J1 < bestSingleJ - 1e-9) { bestSingleJ = J1; bestSingle = cand; foundSingle = true; }
            if (roomForPair) {
                candidatesFor(rAfterFirst, cands2);
                for (const auto& c2 : cands2) {
                    sections.push_back(c2);
                    const double J2 = residuals(sections, rTry);
                    sections.pop_back();
                    if (J2 < bestPairJ - 1e-9) { bestPairJ = J2; bestPairA = cand; bestPairB = c2; foundPair = true; }
                }
            }
            sections.pop_back();
        }
        if (!foundSingle && !foundPair) break;
        const double margin = 0.10 * J;
        if (foundPair && (!foundSingle || bestPairJ < bestSingleJ - margin)) {
            sections.push_back(bestPairA);
            sections.push_back(bestPairB);
        } else {
            sections.push_back(bestSingle);
        }
        J = residuals(sections, r);
    }

    sc.sections = sections;
    sc.bandPhaseAfter = before;
    for (size_t k = 0; k < nb; ++k) sc.bandPhaseAfter[k].phaseDiffRad = (float)r[k];

    const int half = std::max(st.fftSize, 2) / 2;
    sc.phaseCorrectionCurve.resize((size_t)half + 1);
    for (int bin = 0; bin <= half; ++bin) {
        const double f = (double)bin * st.sampleRate / (double)st.fftSize;
        const double phi = cascadePhaseUnwrapped(sections, f, st.sampleRate, 1.0f);
        sc.phaseCorrectionCurve[(size_t)bin] = std::complex<float>((float)std::cos(phi), (float)std::sin(phi));
    }
    return sc;
}

// ============================================================================ AllpassCascade ==

void AllpassCascade::prepare(double sampleRate, int maxSections) {
    sampleRate_ = sampleRate > 0.0 ? sampleRate : 48000.0;
    const size_t cap = (size_t)std::max(maxSections, 0);
    sections_.assign(cap, AllpassSection{});
    biquads_.assign(cap, Biquad{});
    numSections_   = 0;
    amountSmooth_  = (float)std::exp(-1.0 / (0.010 * sampleRate_));   // ~10 ms one-pole
    currentAmount_ = targetAmount_;
    updateCoefficients();
}

void AllpassCascade::reset() {
    for (auto& b : biquads_) { b.z1 = 0.0f; b.z2 = 0.0f; }
    currentAmount_ = targetAmount_;      // snap the smoother so a fresh run is deterministic
    updateCoefficients();
}

void AllpassCascade::setSections(const AllpassSection* sections, int count) {
    const int n = std::clamp(count, 0, (int)sections_.size());
    for (int i = 0; i < n; ++i) sections_[(size_t)i] = sections[i];
    numSections_ = sections ? n : 0;
    updateCoefficients();
}

void AllpassCascade::setAmount(float amount) {
    targetAmount_ = std::clamp(amount, 0.0f, 1.0f);
}

void AllpassCascade::updateCoefficients() {
    for (int i = 0; i < numSections_; ++i) {
        const Coefs c = coefficientsFor(realiseSection(sections_[(size_t)i], sampleRate_, currentAmount_));
        auto& b = biquads_[(size_t)i];
        b.b0 = (float)c.b0; b.b1 = (float)c.b1; b.b2 = (float)c.b2;
        b.a1 = (float)c.a1; b.a2 = (float)c.a2;
    }
}

void AllpassCascade::process(float* buffer, int numSamples) {
    if (numSamples <= 0 || !buffer) return;

    // Per-block amount smoothing: advance the one-pole by numSamples steps.
    if (currentAmount_ != targetAmount_) {
        const float decay = std::pow(amountSmooth_, (float)numSamples);
        float next = targetAmount_ + (currentAmount_ - targetAmount_) * decay;
        if (std::fabs(next - targetAmount_) < 1e-5f) next = targetAmount_;
        if (std::fabs(next - currentAmount_) > 1e-4f || next == targetAmount_) {
            currentAmount_ = next;
            updateCoefficients();
        }
    }

    for (int s = 0; s < numSections_; ++s) {
        Biquad& q = biquads_[(size_t)s];
        const float b0 = q.b0, b1 = q.b1, b2 = q.b2, a1 = q.a1, a2 = q.a2;
        float z1 = q.z1, z2 = q.z2;
        for (int i = 0; i < numSamples; ++i) {
            const float x = buffer[i];
            const float y = b0 * x + z1;
            z1 = b1 * x - a1 * y + z2;
            z2 = b2 * x - a2 * y;
            buffer[i] = y;
        }
        q.z1 = z1; q.z2 = z2;
    }
}

} // namespace alignpro
