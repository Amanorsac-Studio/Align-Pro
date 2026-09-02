#include "DemoAnalysis.h"
#include <algorithm>
#include <cmath>
#include <cstdint>

namespace alignpro_plugin {

namespace {
constexpr double kPi = 3.14159265358979323846;
constexpr double kExcerptMs = 40.0;

/// Deterministic white noise in [-1, 1].
struct Noise {
    uint32_t s;
    explicit Noise(uint32_t seed) : s(seed * 2654435761u + 12345u) {}
    float next()
    {
        s ^= s << 13; s ^= s >> 17; s ^= s << 5;
        return (float) (s & 0xffffff) / 8388608.0f - 1.0f;
    }
};

struct HitSpec {
    double freqHz;        ///< fundamental at the end of the pitch sweep
    double pitchDrop;     ///< how much higher the pitch starts (e.g. 1.8 = starts 1.8x higher)
    double sweepDecay;    ///< 1/s: how fast the pitch settles
    double decay;         ///< 1/s: amplitude decay of the tone
    double clickAmount;   ///< noise burst at the attack (relative)
    double clickDecay;    ///< 1/s: decay of the noise burst
    double bleed;         ///< low-level bleed of other drums before the hit
};

/// A believable drum hit starting at t0 (seconds), evaluated at time t.
float drumHit(double t, double t0, const HitSpec& h, Noise& noise, double phase)
{
    const double x = t - t0;
    // background bleed: faint band-limited noise everywhere
    float out = (float) h.bleed * (noise.next() * 0.6f);
    if (x < 0.0)
        return out;
    // attack: 0.3 ms ramp so the transient is not a hard step
    const double env = std::min(1.0, x / 0.0003);
    // pitch sweep: instantaneous frequency f(x) = f0 * (1 + (drop - 1) * exp(-x * sweepDecay))
    // integrated phase = 2 pi f0 (x + (drop - 1) / sweepDecay * (1 - exp(-x sweepDecay)))
    const double sweep = (h.pitchDrop - 1.0) / h.sweepDecay * (1.0 - std::exp(-x * h.sweepDecay));
    const double ph = 2.0 * kPi * h.freqHz * (x + sweep) + phase;
    double tone = std::exp(-x * h.decay) * std::sin(ph);
    // 2nd + 3rd partial for shell resonance, decaying faster
    tone += 0.35 * std::exp(-x * h.decay * 1.8) * std::sin(2.31 * ph + 0.7);
    tone += 0.18 * std::exp(-x * h.decay * 2.6) * std::sin(3.72 * ph + 1.9);
    // beater / stick click: short noise burst
    const double click = h.clickAmount * std::exp(-x * h.clickDecay) * noise.next();
    return out + (float) (env * (tone * 0.8 + click));
}

std::vector<float> excerpt(double sampleRate, double offsetMs, const HitSpec& h, bool inverted, double phase, uint32_t seed)
{
    const int n = (int) std::lround(sampleRate * kExcerptMs / 1000.0);
    std::vector<float> v((size_t) n);
    Noise noise(seed);
    // simple one-pole low-pass on the noise so the bleed / click are not pure white
    float lp = 0.0f;
    for (int i = 0; i < n; ++i)
    {
        const double t = (double) (i - n / 2) / sampleRate;   // sample n/2 = time 0
        float s = drumHit(t, offsetMs / 1000.0, h, noise, phase);
        lp += 0.35f * (s - lp);
        s = 0.5f * s + 0.5f * lp;
        v[(size_t) i] = inverted ? -s : s;
    }
    return v;
}

std::vector<alignpro::BandPhase> phaseCurve(double wanderRad, double wobble, unsigned seed)
{
    std::vector<alignpro::BandPhase> bands;
    const float minHz = 30.0f, maxHz = 16000.0f;
    const int perOctave = 6;
    double x = 0.0;
    for (float hz = minHz; hz <= maxHz * 1.001f; hz *= std::pow(2.0f, 1.0f / (float) perOctave))
    {
        alignpro::BandPhase b;
        b.centreHz = hz;
        x += 1.0;
        const double noise = std::sin(x * 0.9 + (double) seed) * 0.35 + std::sin(x * 2.3 + (double) seed * 0.7) * 0.15;
        b.phaseDiffRad = (float) (wanderRad * std::sin(x * wobble + (double) seed * 0.3) + noise * wanderRad);
        b.coherence = 0.85f;
        bands.push_back(b);
    }
    return bands;
}

std::vector<alignpro::BandPhase> residualCurve(const std::vector<alignpro::BandPhase>& before, double residual)
{
    auto after = before;
    double x = 0.0;
    for (auto& b : after)
    {
        x += 1.0;
        b.phaseDiffRad = (float) (residual * std::sin(x * 0.7) * 0.5 + residual * 0.3 * std::sin(x * 1.9));
    }
    return after;
}
} // namespace

alignpro::SessionAnalysis makeDemoAnalysis(double sampleRate)
{
    alignpro::SessionAnalysis s;
    s.sampleRate = sampleRate;

    struct Spec { int id; const char* name; int group; bool ref; double delayMs; float corrBefore; float corrAfter; bool inv; HitSpec hit; };
    const Spec specs[] = {
        { 101, "Kick In",      0, true,  0.00,  0.98f, 0.98f, false, { 55.0, 2.4, 60.0, 14.0, 0.9, 900.0, 0.010 } },
        { 102, "Kick Out",     0, false, 0.73,  0.41f, 0.95f, false, { 52.0, 1.9, 50.0, 10.0, 0.4, 700.0, 0.020 } },
        { 103, "Sub Kick",     0, false, 1.25,  0.18f, 0.92f, true,  { 45.0, 1.4, 40.0,  7.0, 0.1, 500.0, 0.015 } },
        { 104, "Snare Top",    1, true,  0.00,  0.97f, 0.97f, false, { 185.0, 1.6, 90.0, 22.0, 1.2, 1400.0, 0.030 } },
        { 105, "Snare Bottom", 1, false, 0.28, -0.35f, 0.93f, true,  { 200.0, 1.5, 90.0, 26.0, 1.6, 1100.0, 0.040 } },
        { 106, "OH L",         2, true,  0.00,  0.96f, 0.96f, false, { 190.0, 1.3, 80.0, 18.0, 0.8, 600.0, 0.060 } },
        { 107, "OH R",         2, false, 0.19,  0.52f, 0.94f, false, { 190.0, 1.3, 80.0, 18.0, 0.7, 600.0, 0.065 } },
        { 108, "Room",         3, true,  0.00,  0.90f, 0.90f, false, { 120.0, 1.2, 60.0,  9.0, 0.5, 300.0, 0.090 } },
    };
    const char* groupNames[] = { "Kick", "Snare", "OH", "Room" };
    const float groupCoherence[] = { 0.95f, 0.93f, 0.94f, 0.0f };
    for (int g = 0; g < 4; ++g)
    {
        alignpro::TrackGroup grp;
        grp.name = groupNames[g];
        grp.groupCoherence = groupCoherence[g];
        s.groups.push_back(grp);
    }

    unsigned seed = 1;
    for (const auto& sp : specs)
    {
        alignpro::TrackAnalysis t;
        t.trackId = sp.id;
        t.name = sp.name;
        t.groupIndex = sp.group;
        t.isReference = sp.ref;
        t.alignment.trackId = sp.id;
        t.alignment.delayMs = sp.delayMs;
        t.alignment.delaySamples = sp.delayMs * sampleRate / 1000.0;
        t.alignment.correlationScore = sp.corrAfter;
        t.alignment.correlationBefore = sp.corrBefore;
        t.alignment.correlationAfter = sp.corrAfter;
        t.alignment.polarityInverted = sp.inv;

        // waveform: the raw track arrives `delayMs` EARLY relative to the reference transient
        // (positive delay = delay this track), so "before" is shifted left; "after" sits at 0.
        t.waveformBefore = excerpt(sampleRate, -sp.delayMs, sp.hit, sp.inv, 0.0, (uint32_t) sp.id);
        t.waveformAfter  = excerpt(sampleRate, 0.0, sp.hit, false, sp.inv ? 0.15 : 0.0, (uint32_t) sp.id);

        t.correction.trackId = sp.id;
        if (! sp.ref)
        {
            t.correction.bandPhaseBefore = phaseCurve(1.9 + 0.4 * (double) (seed % 3), 0.35 + 0.05 * (double) seed, seed);
            t.correction.bandPhaseAfter = residualCurve(t.correction.bandPhaseBefore, 0.12);
            alignpro::AllpassSection sec;
            sec.frequencyHz = 180.0f * (float) (seed + 1);
            sec.q = 0.9f;
            sec.rotationRad = 1.2f;
            t.correction.sections.push_back(sec);
            sec.frequencyHz *= 4.5f;
            sec.rotationRad = -0.8f;
            t.correction.sections.push_back(sec);
        }
        ++seed;

        s.groups[(size_t) sp.group].trackIds.push_back(sp.id);
        if (sp.ref)
            s.groups[(size_t) sp.group].referenceTrackId = sp.id;
        s.tracks.push_back(std::move(t));
    }
    s.waveformCentreIndex = (int) std::lround(sampleRate * kExcerptMs / 1000.0) / 2;

    // pairwise matrices: mics of one source are strongly related, distant mics weakly
    const size_t N = s.tracks.size();
    s.relationMatrix.assign(N * N, 0.0f);
    s.correlationBefore.assign(N * N, 0.0f);
    s.correlationAfter.assign(N * N, 0.0f);
    auto hash = [](size_t i, size_t j) { return (float) (((i * 7 + j * 13) % 17) / 17.0); };
    for (size_t i = 0; i < N; ++i)
        for (size_t j = 0; j < N; ++j)
        {
            if (i == j)
            {
                s.relationMatrix[i * N + j] = s.correlationBefore[i * N + j] = s.correlationAfter[i * N + j] = 1.0f;
                continue;
            }
            const auto& a = specs[i];
            const auto& b = specs[j];
            const size_t lo = std::min(i, j), hi = std::max(i, j);
            float rel, before, after;
            if (a.group == b.group)
            {
                rel = 0.86f + 0.1f * hash(lo, hi);
                // both non-reference: combine their individual numbers
                before = a.ref ? b.corrBefore : b.ref ? a.corrBefore : 0.5f * (a.corrBefore + b.corrBefore) - 0.1f;
                after  = a.ref ? b.corrAfter  : b.ref ? a.corrAfter  : std::min(a.corrAfter, b.corrAfter) - 0.03f;
            }
            else
            {
                // overheads / room pick up everything a little; close mics of different drums barely relate
                const bool ambient = a.group >= 2 || b.group >= 2;
                rel = (ambient ? 0.32f : 0.12f) + 0.12f * hash(lo, hi);
                before = (ambient ? 0.18f : 0.04f) * (hash(hi, lo) > 0.5f ? 1.0f : -1.0f) * (0.5f + hash(lo, hi));
                after  = before + (ambient ? 0.10f : 0.02f);
            }
            s.relationMatrix[i * N + j] = s.relationMatrix[j * N + i] = rel;
            s.correlationBefore[i * N + j] = s.correlationBefore[j * N + i] = before;
            s.correlationAfter[i * N + j] = s.correlationAfter[j * N + i] = after;
        }

    s.globalCorrelationBefore = 0.32f;
    s.globalCorrelationAfter = 0.96f;
    s.requiredLookaheadSamples = 0.0;
    return s;
}

} // namespace alignpro_plugin
