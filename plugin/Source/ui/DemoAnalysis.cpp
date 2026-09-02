#include "DemoAnalysis.h"
#include <cmath>

namespace alignpro_plugin {

namespace {
constexpr double kPi = 3.14159265358979323846;

/// Decaying sine burst (a drum-like transient) starting at t0 (seconds), returning sample t.
float transient(double t, double t0, double freqHz, double decay, double phase = 0.0)
{
    if (t < t0)
        return 0.0f;
    const double x = t - t0;
    return (float) (std::exp(-x * decay) * std::sin(2.0 * kPi * freqHz * x + phase));
}

std::vector<float> excerpt(double sampleRate, double lengthMs, double offsetMs, double freqHz, double decay,
                           bool inverted, double phase)
{
    const int n = (int) std::lround(sampleRate * lengthMs / 1000.0);
    std::vector<float> v((size_t) n);
    for (int i = 0; i < n; ++i)
    {
        const double t = (double) i / sampleRate - lengthMs / 2000.0;   // centred on 0
        float s = transient(t, offsetMs / 1000.0, freqHz, decay, phase);
        s += 0.12f * transient(t, offsetMs / 1000.0 + 0.0004, freqHz * 3.7, decay * 2.0, 0.6);
        v[(size_t) i] = inverted ? -s : s;
    }
    return v;
}

std::vector<alignpro::BandPhase> phaseCurve(double wanderRad, double wobble, double residualRad, unsigned seed)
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
        (void) residualRad;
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

    struct Spec { int id; const char* name; int group; bool ref; double delayMs; float corrBefore; float corrAfter; bool inv; double freq; double decay; };
    const Spec specs[] = {
        { 101, "Kick In",      0, true,  0.00, 0.98f, 0.98f, false, 62.0,  55.0 },
        { 102, "Kick Out",     0, false, 0.73, 0.41f, 0.95f, false, 58.0,  40.0 },
        { 103, "Sub Kick",     0, false, 1.25, 0.18f, 0.92f, true,  48.0,  30.0 },
        { 104, "Snare Top",    1, true,  0.00, 0.97f, 0.97f, false, 190.0, 120.0 },
        { 105, "Snare Bottom", 1, false, 0.28, -0.35f, 0.93f, true,  205.0, 110.0 },
        { 106, "OH L",         2, true,  0.00, 0.96f, 0.96f, false, 320.0, 90.0 },
        { 107, "OH R",         2, false, 0.19, 0.52f, 0.94f, false, 330.0, 95.0 },
        { 108, "Room",         3, true,  0.00, 0.90f, 0.90f, false, 120.0, 25.0 },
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
        t.waveformBefore = excerpt(sampleRate, 6.0, -sp.delayMs, sp.freq, sp.decay, sp.inv, 0.0);
        t.waveformAfter  = excerpt(sampleRate, 6.0, 0.0, sp.freq, sp.decay, false, sp.inv ? 0.15 : 0.0);

        t.correction.trackId = sp.id;
        if (! sp.ref)
        {
            t.correction.bandPhaseBefore = phaseCurve(1.9 + 0.4 * (double) (seed % 3), 0.35 + 0.05 * (double) seed, 0.1, seed);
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
    s.globalCorrelationBefore = 0.32f;
    s.globalCorrelationAfter = 0.96f;
    s.requiredLookaheadSamples = 0.0;
    return s;
}

} // namespace alignpro_plugin
