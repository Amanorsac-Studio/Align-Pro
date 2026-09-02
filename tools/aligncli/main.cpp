// aligncli - console harness for the AlignPro DSP core (Technical Spec, Section 0: every module
// ships with a CLI that runs against WAV files, independent of the plugin shell).
//
//   aligncli analyze <a.wav> <b.wav> [more.wav...] [options]
//       --ref             treat the first file as the reference for one group (skip auto-grouping)
//       --out <dir>       write aligned/corrected WAVs (32-bit float) to <dir>
//       --json <file>     write the analysis as JSON (default: stdout)
//       --max-delay <ms>  search window (default 20)
//       --beta <0..1>     PHAT-beta whitening (default 0.7)
//       --sensitivity <x> grouping correlation threshold (default 0.45)
//       --amount <0..1>   spectral correction amount used for the rendered output (default 1)
//       --no-spectral     time + polarity only
//       --seconds <s>     analyse only the first <s> seconds
//   aligncli delay <in.wav> <out.wav> <samples> [--invert]   apply a fractional delay (test helper)
#include "WavFile.h"
#include "alignpro/Engine.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

using namespace alignpro;

namespace {

struct Options {
    std::vector<std::string> files;
    bool refMode = false, spectral = true;
    std::string outDir, jsonPath;
    double maxDelayMs = 20.0, seconds = 0.0;
    float beta = 0.7f, sensitivity = 0.45f, amount = 1.0f;
};

std::string baseName(const std::string& p) {
    const size_t s = p.find_last_of("/\\");
    std::string b = (s == std::string::npos) ? p : p.substr(s + 1);
    const size_t d = b.find_last_of('.');
    return d == std::string::npos ? b : b.substr(0, d);
}

std::string jsonEscape(const std::string& s) {
    std::string o;
    for (char c : s) { if (c == '"' || c == '\\') o += '\\'; o += c; }
    return o;
}

std::string toJson(const SessionAnalysis& s) {
    std::ostringstream j;
    j.precision(6);
    j << "{\n  \"sampleRate\": " << s.sampleRate
      << ",\n  \"globalCorrelationBefore\": " << s.globalCorrelationBefore
      << ",\n  \"globalCorrelationAfter\": " << s.globalCorrelationAfter
      << ",\n  \"requiredLookaheadSamples\": " << s.requiredLookaheadSamples
      << ",\n  \"groups\": [";
    for (size_t g = 0; g < s.groups.size(); ++g) {
        const auto& gr = s.groups[g];
        j << (g ? ",\n" : "\n") << "    {\"name\": \"" << jsonEscape(gr.name) << "\", \"reference\": " << gr.referenceTrackId
          << ", \"coherence\": " << gr.groupCoherence << ", \"tracks\": [";
        for (size_t i = 0; i < gr.trackIds.size(); ++i) j << (i ? ", " : "") << gr.trackIds[i];
        j << "]}";
    }
    j << "\n  ],\n  \"tracks\": [";
    for (size_t i = 0; i < s.tracks.size(); ++i) {
        const auto& t = s.tracks[i];
        j << (i ? ",\n" : "\n") << "    {\"id\": " << t.trackId << ", \"name\": \"" << jsonEscape(t.name)
          << "\", \"group\": " << t.groupIndex << ", \"isReference\": " << (t.isReference ? "true" : "false")
          << ",\n     \"delaySamples\": " << t.alignment.delaySamples << ", \"delayMs\": " << t.alignment.delayMs
          << ", \"polarityInverted\": " << (t.alignment.polarityInverted ? "true" : "false")
          << ", \"score\": " << t.alignment.correlationScore
          << ", \"correlationBefore\": " << t.alignment.correlationBefore
          << ", \"correlationAfter\": " << t.alignment.correlationAfter
          << ",\n     \"allpassSections\": [";
        for (size_t k = 0; k < t.correction.sections.size(); ++k) {
            const auto& a = t.correction.sections[k];
            j << (k ? ", " : "") << "{\"hz\": " << a.frequencyHz << ", \"q\": " << a.q << ", \"order\": " << a.order
              << ", \"rotationDeg\": " << a.rotationRad * 180.0 / 3.14159265358979 << "}";
        }
        j << "],\n     \"bandPhaseBeforeDeg\": [";
        for (size_t k = 0; k < t.correction.bandPhaseBefore.size(); ++k) {
            const auto& b = t.correction.bandPhaseBefore[k];
            j << (k ? ", " : "") << "[" << b.centreHz << ", " << b.phaseDiffRad * 180.0 / 3.14159265358979 << ", " << b.coherence << "]";
        }
        j << "],\n     \"bandPhaseAfterDeg\": [";
        for (size_t k = 0; k < t.correction.bandPhaseAfter.size(); ++k) {
            const auto& b = t.correction.bandPhaseAfter[k];
            j << (k ? ", " : "") << "[" << b.centreHz << ", " << b.phaseDiffRad * 180.0 / 3.14159265358979 << "]";
        }
        j << "],\n     \"bandCorrelationBefore\": [";
        for (size_t k = 0; k < t.bandCorrelationBefore.size(); ++k)
            j << (k ? ", " : "") << "[" << t.bandCorrelationBefore[k].centreHz << ", " << t.bandCorrelationBefore[k].value << "]";
        j << "],\n     \"bandCorrelationAfter\": [";
        for (size_t k = 0; k < t.bandCorrelationAfter.size(); ++k)
            j << (k ? ", " : "") << "[" << t.bandCorrelationAfter[k].centreHz << ", " << t.bandCorrelationAfter[k].value << "]";
        j << "]}";
    }
    j << "\n  ]\n}\n";
    return j.str();
}

int usage() {
    std::fprintf(stderr, "usage: aligncli analyze <a.wav> <b.wav> [...] [--ref] [--out dir] [--json file] [--max-delay ms]\n"
                         "                        [--beta b] [--sensitivity s] [--amount a] [--no-spectral] [--seconds s]\n"
                         "       aligncli delay <in.wav> <out.wav> <samples> [--invert]\n");
    return 2;
}

int runDelay(int argc, char** argv) {
    if (argc < 5) return usage();
    wav::Audio a; std::string err;
    if (!wav::read(argv[2], a, err)) { std::fprintf(stderr, "%s\n", err.c_str()); return 1; }
    const double d = std::atof(argv[4]);
    const bool invert = argc > 5 && std::strcmp(argv[5], "--invert") == 0;
    for (auto& ch : a.channels) ch = TimeAlignmentAnalyzer::applyDelayOffline(ch.data(), ch.size(), d, invert);
    if (!wav::write(argv[3], a, err)) { std::fprintf(stderr, "%s\n", err.c_str()); return 1; }
    std::printf("wrote %s (delay %.4f samples%s)\n", argv[3], d, invert ? ", inverted" : "");
    return 0;
}

int runAnalyze(int argc, char** argv) {
    Options o;
    for (int i = 2; i < argc; ++i) {
        std::string a = argv[i];
        auto next = [&](double def) { return (i + 1 < argc) ? std::atof(argv[++i]) : def; };
        if (a == "--ref") o.refMode = true;
        else if (a == "--no-spectral") o.spectral = false;
        else if (a == "--out" && i + 1 < argc) o.outDir = argv[++i];
        else if (a == "--json" && i + 1 < argc) o.jsonPath = argv[++i];
        else if (a == "--max-delay") o.maxDelayMs = next(20.0);
        else if (a == "--beta") o.beta = (float)next(0.7);
        else if (a == "--sensitivity") o.sensitivity = (float)next(0.45);
        else if (a == "--amount") o.amount = (float)next(1.0);
        else if (a == "--seconds") o.seconds = next(0.0);
        else if (!a.empty() && a[0] == '-') { std::fprintf(stderr, "unknown option %s\n", a.c_str()); return usage(); }
        else o.files.push_back(a);
    }
    if (o.files.size() < 2) return usage();

    std::vector<wav::Audio> audio(o.files.size());
    std::string err;
    for (size_t i = 0; i < o.files.size(); ++i) {
        if (!wav::read(o.files[i], audio[i], err)) { std::fprintf(stderr, "%s\n", err.c_str()); return 1; }
        if (audio[i].sampleRate != audio[0].sampleRate) {
            std::fprintf(stderr, "sample-rate mismatch: %s\n", o.files[i].c_str()); return 1;
        }
        if (o.seconds > 0.0) {
            const size_t keep = (size_t)(o.seconds * audio[i].sampleRate);
            for (auto& ch : audio[i].channels) if (ch.size() > keep) ch.resize(keep);
        }
    }

    EngineSettings es;
    es.time.sampleRate = audio[0].sampleRate;
    es.time.maxDelayMs = o.maxDelayMs;
    es.time.phatBeta = o.beta;
    es.phase.sampleRate = audio[0].sampleRate;
    es.grouping.correlationThreshold = o.sensitivity;
    es.enableSpectralCorrection = o.spectral;

    std::vector<TrackCapture> caps;
    for (size_t i = 0; i < audio.size(); ++i)
        caps.push_back({(int)i, baseName(o.files[i]), audio[i].channels[0].data(), audio[i].channels[0].size()});

    AlignmentEngine engine(es);
    SessionAnalysis s;
    if (o.refMode) {
        TrackGroup g; g.referenceTrackId = 0; g.name = "Manual";
        for (size_t i = 0; i < caps.size(); ++i) g.trackIds.push_back((int)i);
        s = engine.analyzeWithGroups(caps, {g});
    } else {
        s = engine.analyze(caps);
    }

    const std::string json = toJson(s);
    if (o.jsonPath.empty()) std::fputs(json.c_str(), stdout);
    else { std::ofstream f(o.jsonPath); f << json; }

    for (const auto& t : s.tracks) {
        std::printf("%-20s group %2d %s delay %+9.3f smp (%+7.3f ms) %s score %.3f corr %.3f -> %.3f, %zu allpass\n",
                    t.name.c_str(), t.groupIndex, t.isReference ? "REF" : "   ", t.alignment.delaySamples,
                    t.alignment.delayMs, t.alignment.polarityInverted ? "INV" : "   ", t.alignment.correlationScore,
                    t.alignment.correlationBefore, t.alignment.correlationAfter, t.correction.sections.size());
    }
    std::printf("global correlation %.3f -> %.3f, lookahead %.1f samples\n", s.globalCorrelationBefore,
                s.globalCorrelationAfter, s.requiredLookaheadSamples);

    if (!o.outDir.empty()) {
        for (size_t i = 0; i < s.tracks.size(); ++i) {
            const auto& t = s.tracks[i];
            wav::Audio out = audio[i];
            if (!t.isReference && t.groupIndex >= 0) {
                for (auto& ch : out.channels) {
                    ch = TimeAlignmentAnalyzer::applyDelayOffline(ch.data(), ch.size(), t.alignment.delaySamples,
                                                                  t.alignment.polarityInverted);
                    if (!t.correction.sections.empty())
                        ch = PhaseCorrectionAnalyzer::applyOffline(t.correction.sections, ch.data(), ch.size(),
                                                                   out.sampleRate, o.amount);
                }
            }
            const std::string path = o.outDir + "/" + baseName(o.files[i]) + "_aligned.wav";
            if (!wav::write(path, out, err)) { std::fprintf(stderr, "%s\n", err.c_str()); return 1; }
        }
        std::printf("wrote aligned files to %s\n", o.outDir.c_str());
    }
    return 0;
}

} // namespace

int main(int argc, char** argv) {
    if (argc < 2) return usage();
    if (std::strcmp(argv[1], "analyze") == 0) return runAnalyze(argc, argv);
    if (std::strcmp(argv[1], "delay") == 0) return runDelay(argc, argv);
    return usage();
}
