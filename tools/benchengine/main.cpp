// benchengine - times AlignmentEngine::analyze on a synthetic 8-mic drum session.
// Usage: benchengine [numTracks=8] [seconds=10] [runs=1]
#include "SyntheticSignals.h"
#include "alignpro/Engine.h"

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

using namespace alignpro;

int main(int argc, char** argv)
{
    const int numTracks = argc > 1 ? std::atoi(argv[1]) : 8;
    const double seconds = argc > 2 ? std::atof(argv[2]) : 10.0;
    const int runs = argc > 3 ? std::atoi(argv[3]) : 1;
    const double sr = 48000.0;
    const size_t n = (size_t)(sr * seconds);

    // Two sources (kick-ish and snare-ish) captured by several mics each, plus one unrelated DI.
    const auto kick  = synth::drumHits(n, sr, 55.0, 24000, 0.12, 3);
    const auto snare = synth::drumHits(n, sr, 180.0, 24000, 0.08, 5);
    const auto bass  = synth::drumHits(n, sr, 41.0, 30000, 0.30, 99);

    std::vector<std::vector<float>> buffers;
    std::vector<std::string> names;
    for (int i = 0; i < numTracks; ++i) {
        const int kind = i % 3;
        const double delay = 10.0 + 17.3 * i;
        std::vector<float> b;
        if (kind == 0)      { b = synth::delaySinc(kick, delay); names.push_back("Kick " + std::to_string(i)); }
        else if (kind == 1) { b = synth::allpass2(synth::delaySinc(snare, delay), sr, 400.0, 0.8); names.push_back("Snare " + std::to_string(i)); }
        else                { b = synth::delaySinc(bass, delay * 0.3); names.push_back("Bass DI " + std::to_string(i)); }
        b = synth::mix(b, synth::whiteNoise(n, 100 + (uint64_t)i), 0.01f);
        if (i % 4 == 3) b = synth::invert(b);
        buffers.push_back(std::move(b));
    }
    std::vector<TrackCapture> caps;
    for (int i = 0; i < numTracks; ++i)
        caps.push_back({i, names[(size_t)i], buffers[(size_t)i].data(), buffers[(size_t)i].size()});

    EngineSettings es;
    es.time.sampleRate = sr;
    es.phase.sampleRate = sr;
    AlignmentEngine engine(es);

    if (argc > 4 && std::string(argv[4]) == "--parts") {
        using clock = std::chrono::steady_clock;
        auto ms = [](clock::time_point a, clock::time_point b) { return std::chrono::duration<double, std::milli>(b - a).count(); };
        TimeAlignmentAnalyzer aligner(es.time);
        PhaseCorrectionAnalyzer phase(es.phase);
        auto t0 = clock::now();
        auto r = aligner.analyze(1, caps[0].samples, caps[3].samples, n);
        auto t1 = clock::now();
        std::printf("aligner.analyze (10 s)         %.0f ms  (delay %.2f)\n", ms(t0, t1), r.delaySamples);
        auto aligned = TimeAlignmentAnalyzer::applyDelayOffline(caps[3].samples, n, r.delaySamples, r.polarityInverted);
        auto t2 = clock::now();
        std::printf("applyDelayOffline (10 s)       %.0f ms\n", ms(t1, t2));
        auto bp = phase.measureBandPhase(caps[0].samples, aligned.data(), n);
        auto t3 = clock::now();
        std::printf("measureBandPhase (10 s)        %.0f ms\n", ms(t2, t3));
        auto sc = phase.analyze(1, caps[0].samples, aligned.data(), (size_t)(sr * 4));
        auto t4 = clock::now();
        std::printf("phase.analyze (4 s)            %.0f ms  (%zu sections)\n", ms(t3, t4), sc.sections.size());
        auto mb = multibandCorrelation(caps[0].samples, aligned.data(), n, sr, 1);
        auto t5 = clock::now();
        std::printf("multibandCorrelation (10 s)    %.0f ms\n", ms(t4, t5));
        float cc = TimeAlignmentAnalyzer::correlationCoefficient(caps[0].samples, aligned.data(), n);
        auto t6 = clock::now();
        std::printf("correlationCoefficient (10 s)  %.2f ms (%.3f)\n", ms(t5, t6), cc);
        AutoGrouper grouper(es.grouping);
        auto g = grouper.group(caps, aligner);
        auto t7 = clock::now();
        std::printf("AutoGrouper.group (%d tracks)   %.0f ms\n", numTracks, ms(t6, t7));
        return 0;
    }

    for (int r = 0; r < runs; ++r) {
        const auto t0 = std::chrono::steady_clock::now();
        const SessionAnalysis a = engine.analyze(caps);
        const auto t1 = std::chrono::steady_clock::now();
        const double ms = std::chrono::duration<double, std::milli>(t1 - t0).count();
        std::printf("run %d: %d tracks x %.0f s -> %.0f ms (%zu groups, global %.3f -> %.3f)\n", r, numTracks, seconds,
                    ms, a.groups.size(), a.globalCorrelationBefore, a.globalCorrelationAfter);
        for (auto& t : a.tracks)
            std::printf("   %-10s g%d %s delay %+8.2f %s sections %zu\n", t.name.c_str(), t.groupIndex,
                        t.isReference ? "REF" : "   ", t.alignment.delaySamples,
                        t.alignment.polarityInverted ? "INV" : "   ", t.correction.sections.size());
    }
    return 0;
}
