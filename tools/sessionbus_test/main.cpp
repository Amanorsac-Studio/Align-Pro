// sessionbus_test - in-process stress test of SessionBus + AlignProProcessor (docs/STABILITY.md).
//
// Six processors are created in one process (like six tracks in a DAW), fed ~10 s of synthetic
// correlated drum audio through processBlock, analysed with alignAll(), then every manual
// override is exercised, two instances are deleted mid-way, the analysis is re-run, and finally
// all instances are destroyed while an analysis is running. The message loop is pumped with
// MessageManager::runDispatchLoopUntil so the async notifications are delivered as in a host.
// "sessionbus_test features" runs the session behaviour checks instead: capture only while playing,
// captures lined up on the song timeline, ARA-style offline reading, project save / reload,
// session-wide controls and start-over. Without an argument both parts run.
// Exit code 0 = every check passed and nothing crashed.
#include "PluginEditor.h"
#include "PluginProcessor.h"
#include "SessionBus.h"
#include "SyntheticSignals.h"
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <memory>
#include <thread>
#include <vector>

using namespace alignpro_plugin;
namespace synth = alignpro::synth;

namespace {

int failures = 0;
#define CHECK(cond) do { if (! (cond)) { ++failures; std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); } } while (0)

void pump(int ms = 10) { juce::MessageManager::getInstance()->runDispatchLoopUntil(ms); }

/// Pumps until the bus is idle (or the timeout expires).
bool waitForAnalysis(int timeoutMs = 180000)
{
    const auto start = juce::Time::getMillisecondCounter();
    while (SessionBus::get().isAnalysing())
    {
        pump(10);
        if ((int) (juce::Time::getMillisecondCounter() - start) > timeoutMs)
            return false;
    }
    pump(20);   // deliver the publish notification
    return true;
}

struct Instance {
    std::unique_ptr<AlignProProcessor> proc;
    std::vector<float> signal;
    int id = -1;
};

constexpr double kRate  = 48000.0;
constexpr int    kBlock = 512;
constexpr size_t kLen   = (size_t) (kRate * 10.5);

std::unique_ptr<AlignProProcessor> makeProcessor(int numCh = 2)
{
    auto p = std::make_unique<AlignProProcessor>();
    p->setPlayConfigDetails(numCh, numCh, kRate, kBlock);
    p->prepareToPlay(kRate, kBlock);
    return p;
}

void feed(Instance& inst, size_t from, size_t to)
{
    juce::AudioBuffer<float> buf(2, kBlock);
    juce::MidiBuffer midi;
    for (size_t pos = from; pos < to; pos += (size_t) kBlock)
    {
        const int n = (int) std::min((size_t) kBlock, to - pos);
        buf.setSize(2, n, false, false, true);
        for (int c = 0; c < 2; ++c)
            for (int i = 0; i < n; ++i)
                buf.setSample(c, i, pos + (size_t) i < inst.signal.size() ? inst.signal[pos + (size_t) i] : 0.0f);
        inst.proc->processBlock(buf, midi);
    }
}

bool matricesConsistent(const alignpro::SessionAnalysis& a, size_t expectedTracks)
{
    const size_t n = a.tracks.size();
    bool ok = n == expectedTracks;
    if (! ok) std::printf("  tracks %d, expected %d\n", (int) n, (int) expectedTracks);
    auto sq = [n](const std::vector<float>& m) { return m.empty() || m.size() == n * n; };
    if (! (sq(a.relationMatrix) && sq(a.correlationBefore) && sq(a.correlationAfter)))
        std::printf("  matrices %d %d %d for %d tracks\n", (int) a.relationMatrix.size(), (int) a.correlationBefore.size(), (int) a.correlationAfter.size(), (int) n);
    ok = ok && sq(a.relationMatrix) && sq(a.correlationBefore) && sq(a.correlationAfter);
    // empty groups are legal (a freshly added group before a track is moved into it)
    for (auto& g : a.groups)
    {
        for (int id : g.trackIds)
        {
            bool found = false;
            for (auto& t : a.tracks) found = found || t.trackId == id;
            ok = ok && found;
        }
    }
    return ok;
}

/// Transport of a pretend host.
struct FakeTransport final : juce::AudioPlayHead {
    bool playing = true;
    juce::int64 pos = 0;
    juce::Optional<PositionInfo> getPosition() const override
    {
        PositionInfo i;
        i.setIsPlaying(playing);
        i.setTimeInSamples(pos);
        return i;
    }
};

/// Plays signal[from, to) at song position `from` (silence when stopped).
void play(Instance& inst, FakeTransport& t, size_t from, size_t to)
{
    juce::AudioBuffer<float> buf(2, kBlock);
    juce::MidiBuffer midi;
    inst.proc->setPlayHead(&t);
    for (size_t pos = from; pos + (size_t) kBlock <= to; pos += (size_t) kBlock)
    {
        t.pos = (juce::int64) pos;
        for (int c = 0; c < 2; ++c)
            for (int i = 0; i < kBlock; ++i)
                buf.setSample(c, i, t.playing ? inst.signal[pos + (size_t) i] : 0.0f);
        inst.proc->processBlock(buf, midi);
    }
    inst.proc->setPlayHead(nullptr);
}

/// An ARA-like track: audio readable at any song position.
struct FakeOffline final : SessionBus::CaptureSource {
    std::vector<float> song;
    mutable juce::int64 readFrom = -1;
    SessionBus::CaptureStatus captureStatus() const override { return { true, (float) (song.size() / kRate), true }; }
    void snapshotLive(SessionBus::Capture& out) const override { out = {}; }
    bool offlineRange(juce::Range<juce::int64>& out) const override { out = { 0, (juce::int64) song.size() }; return true; }
    float at(juce::int64 i) const { return i >= 0 && i < (juce::int64) song.size() ? song[(size_t) i] : 0.0f; }
    void probeOffline(juce::int64 from, juce::int64 step, int count, std::vector<float>& rms) const override
    {
        for (int k = 0; k < count; ++k)
            for (juce::int64 i = 0; i < step; ++i)
                rms[(size_t) k] = std::max(rms[(size_t) k], std::abs(at(from + step * k + i)));
    }
    bool readOffline(juce::int64 from, juce::int64 length, std::vector<float>& out) const override
    {
        readFrom = from;
        out.resize((size_t) length);
        for (juce::int64 i = 0; i < length; ++i)
            out[(size_t) i] = at(from + i);
        return true;
    }
};

const alignpro::TrackAnalysis* find(const alignpro::SessionAnalysis& a, int id)
{
    for (auto& t : a.tracks)
        if (t.trackId == id)
            return &t;
    return nullptr;
}

void featureTests()
{
    auto& bus = SessionBus::get();
    const auto kick = synth::drumHits(kLen, kRate, 60.0, 24000, 0.15, 7);

    // ---- live captures ---------------------------------------------------------------------
    std::printf("features: transport and capture\n");
    std::vector<Instance> inst(4);
    std::vector<FakeTransport> transport(4);
    inst[0].signal = kick;
    inst[1].signal = synth::mix(synth::delaySinc(kick, 48.0), synth::whiteNoise(kLen, 2), 0.02f);
    inst[2].signal = synth::invert(synth::mix(synth::delaySinc(kick, 96.0), synth::whiteNoise(kLen, 3), 0.02f));
    inst[3].signal.assign(kLen, 0.0f);   // muted mic
    for (auto& i : inst) { i.proc = makeProcessor(); i.id = i.proc->instanceId(); }
    // instance 1 is copied 20 blocks "later" than 0, instance 2 is 11 blocks behind
    const size_t base = (size_t) kBlock * 900;
    play(inst[0], transport[0], 0, base);
    play(inst[1], transport[1], 0, base + (size_t) kBlock * 20);
    play(inst[2], transport[2], 0, base - (size_t) kBlock * 11);
    play(inst[3], transport[3], 0, base);
    // the host keeps calling after stop: this silence must not replace the performance
    for (size_t i = 0; i < 4; ++i)
    {
        transport[i].playing = false;
        play(inst[i], transport[i], 0, kLen);
    }
    int withSignal = 0;
    for (auto& s : bus.captureStatus())
        withSignal += s.second.hasSignal ? 1 : 0;
    CHECK(withSignal == 3);

    inst[0].proc->alignAll();
    CHECK(waitForAnalysis());
    auto a = bus.getAnalysis();
    CHECK(a.groups.size() == 1);
    CHECK(bus.tracksWithoutAudio() == std::vector<int> { inst[3].id });
    auto* t1 = find(a, inst[1].id);
    auto* t2 = find(a, inst[2].id);
    CHECK(t1 != nullptr && t2 != nullptr && find(a, inst[3].id) != nullptr);
    if (t1 == nullptr || t2 == nullptr) return;
    std::printf("  delays %.3f %.3f samples, match %.3f -> %.3f\n", t1->alignment.delaySamples, t2->alignment.delaySamples,
                a.globalCorrelationBefore, a.globalCorrelationAfter);
    CHECK(std::abs(t1->alignment.delaySamples + 48.0) < 0.5);
    CHECK(std::abs(t2->alignment.delaySamples + 96.0) < 0.5);
    CHECK(t2->alignment.polarityInverted && ! t1->alignment.polarityInverted);
    CHECK(a.globalCorrelationAfter > 0.9f && a.globalCorrelationAfter > a.globalCorrelationBefore);

    // ---- manual edits are measured, undo restores --------------------------------------------
    const float good = t1->alignment.correlationAfter;
    bus.setDelayOverride(inst[1].id, 4.0);
    CHECK(find(bus.getAnalysis(), inst[1].id)->alignment.correlationAfter < good - 0.1f);
    bus.undo();
    CHECK(waitForAnalysis());
    CHECK(std::abs(find(bus.getAnalysis(), inst[1].id)->alignment.correlationAfter - good) < 1.0e-3f);

    // ---- session-wide controls -----------------------------------------------------------------
    inst[2].proc->setSessionParameter(ParamIDs::listenBefore, 1.0f);
    for (auto& i : inst) CHECK(i.proc->parameterValue(ParamIDs::listenBefore) > 0.5f);
    inst[0].proc->setSessionParameter(ParamIDs::listenBefore, 0.0f);
    for (auto& i : inst) CHECK(i.proc->parameterValue(ParamIDs::listenBefore) < 0.5f);

    // ---- save, close, reopen in another order --------------------------------------------------
    std::printf("features: project reload\n");
    bus.renameGroup(0, "My Kick");
    pump(20);
    a = bus.getAnalysis();
    std::vector<juce::MemoryBlock> state(4);
    std::vector<double> delays;
    for (size_t i = 0; i < 4; ++i)
    {
        inst[i].proc->getStateInformation(state[i]);
        delays.push_back(find(a, inst[i].id)->alignment.delayMs);
    }
    size_t refSlot = 0;
    for (size_t i = 0; i < 4; ++i)
        if (inst[i].id == a.groups[0].referenceTrackId) refSlot = i;
    for (auto& i : inst) i.proc.reset();
    pump(50);
    CHECK(bus.getAnalysis().tracks.empty());
    for (size_t i : { (size_t) 2, (size_t) 3, (size_t) 1, (size_t) 0 })
    {
        inst[i].proc = makeProcessor();
        inst[i].id   = inst[i].proc->instanceId();
        inst[i].proc->setStateInformation(state[i].getData(), (int) state[i].getSize());
    }
    pump(50);
    a = bus.getAnalysis();
    CHECK(matricesConsistent(a, 4));
    CHECK(a.groups.size() == 1 && a.groups[0].name == "My Kick" && a.groups[0].trackIds.size() == 3);
    if (a.groups.size() == 1) CHECK(a.groups[0].referenceTrackId == inst[refSlot].id);
    for (size_t i = 0; i < 4; ++i)
    {
        auto* t = find(a, inst[i].id);
        CHECK(t != nullptr && std::abs(t->alignment.delayMs - delays[i]) < 1.0e-6);
    }
    // applying the same state again (host undo, A/B) must not disturb the group
    inst[refSlot].proc->setStateInformation(state[refSlot].getData(), (int) state[refSlot].getSize());
    pump(20);
    a = bus.getAnalysis();
    CHECK(a.groups.size() == 1 && a.groups[0].trackIds.size() == 3 && a.groups[0].referenceTrackId == inst[refSlot].id);

    // ---- start over: the audio path really returns to "as recorded" --------------------------
    auto impulsePosition = [](AlignProProcessor& p)
    {
        juce::AudioBuffer<float> buf(2, kBlock);
        juce::MidiBuffer midi;
        for (int k = 0; k < 40; ++k) { buf.clear(); p.processBlock(buf, midi); }
        int best = -1; float peak = 0.0f;
        for (int k = 0; k < 10; ++k)
        {
            buf.clear();
            if (k == 0) { buf.setSample(0, 0, 1.0f); buf.setSample(1, 0, 1.0f); }
            p.processBlock(buf, midi);
            for (int i = 0; i < kBlock; ++i)
                if (std::abs(buf.getSample(0, i)) > peak) { peak = std::abs(buf.getSample(0, i)); best = k * kBlock + i; }
        }
        return best;
    };
    bus.resetSession();
    pump(50);
    CHECK(impulsePosition(*inst[1].proc) == inst[1].proc->getLatencySamples());
    for (auto& i : inst) i.proc.reset();
    pump(50);

    // ---- ARA-style tracks: quiet count-in, then music; one track without audio -----------------
    std::printf("features: offline tracks\n");
    {
        const size_t intro = (size_t) (kRate * 20.0);
        auto song = [&](const std::vector<float>& s, float g) { std::vector<float> v(intro, 0.0f); for (float x : s) v.push_back(x * g); return v; };
        FakeOffline x, y, z;
        x.song = song(kick, 1.0f);
        y.song = song(synth::mix(synth::delaySinc(kick, 72.0), synth::whiteNoise(kLen, 8), 0.02f), 0.3f);
        z.song.assign(intro, 0.0f);
        const int ix = bus.registerInstance(&x, kRate), iy = bus.registerInstance(&y, kRate), iz = bus.registerInstance(&z, kRate);
        alignpro::EngineSettings s;
        s.time.sampleRate = s.phase.sampleRate = kRate;
        CHECK(bus.requestAlignAll(s));
        CHECK(waitForAnalysis());
        a = bus.getAnalysis();
        std::printf("  window at %.1f s, groups %d, no audio %d\n", x.readFrom / kRate, (int) a.groups.size(), (int) bus.tracksWithoutAudio().size());
        for (auto& t : a.tracks)
            std::printf("  track %d delay %.3f score %.3f inverted %d\n", t.trackId, t.alignment.delaySamples, t.alignment.correlationScore, (int) t.alignment.polarityInverted);
        for (float m : a.relationMatrix) std::printf("  %.3f", m);
        std::printf("\n");
        CHECK(x.readFrom > (juce::int64) (kRate * 10.0) && x.readFrom == y.readFrom);
        CHECK(a.groups.size() == 1 && bus.tracksWithoutAudio() == std::vector<int> { iz });
        if (auto* t = find(a, iy)) CHECK(std::abs(t->alignment.delaySamples + 72.0) < 0.5);
        for (int id : { ix, iy, iz }) bus.unregisterInstance(id);
        pump(50);
    }
}

} // namespace

void stressTest();

int main(int argc, char* argv[])
{
    juce::ScopedJuceInitialiser_GUI gui;
    const juce::String part = argc > 1 ? argv[1] : "";
    if (part != "features") stressTest();
    if (part != "stress") featureTests();
    std::printf(failures == 0 ? "sessionbus_test: OK\n" : "sessionbus_test: %d FAILURES\n", failures);
    return failures == 0 ? 0 : 1;
}

void stressTest()
{
    auto& bus = SessionBus::get();
    std::printf("sessionbus_test: creating 6 instances\n");

    // ---- synthetic session: kick group (3 mics) + snare group (2 mics) + unrelated track ------
    const auto kick  = synth::drumHits(kLen, kRate, 60.0, 24000, 0.15, 7);
    const auto snare = synth::drumHits(kLen, kRate, 220.0, 24000, 0.08, 11);
    std::vector<Instance> inst(6);
    inst[0].signal = kick;
    inst[1].signal = synth::mix(synth::delaySinc(kick, 37.25), synth::whiteNoise(kLen, 2), 0.02f);
    inst[2].signal = synth::invert(synth::mix(synth::delaySinc(kick, 121.5), synth::whiteNoise(kLen, 3), 0.02f));
    inst[3].signal = snare;
    inst[4].signal = synth::mix(synth::delaySinc(snare, 19.0), synth::whiteNoise(kLen, 4), 0.02f);
    inst[5].signal = synth::whiteNoise(kLen, 5);
    for (auto& i : inst)
    {
        i.proc = makeProcessor();
        i.id   = i.proc->instanceId();
    }
    pump(50);
    CHECK(bus.instances().size() == 6);

    // ---- odd buffers a host may send ---------------------------------------------------------
    {
        juce::MidiBuffer midi;
        juce::AudioBuffer<float> zero(2, 0);
        inst[0].proc->processBlock(zero, midi);
        juce::AudioBuffer<float> mono(1, 64);   mono.clear();  inst[0].proc->processBlock(mono, midi);
        juce::AudioBuffer<float> none(0, 64);                  inst[0].proc->processBlock(none, midi);
        juce::AudioBuffer<float> four(4, 64);   four.clear();  inst[0].proc->processBlock(four, midi);
        juce::AudioBuffer<float> huge(2, 8192); huge.clear();  inst[0].proc->processBlock(huge, midi);   // > prepared block
        inst[0].proc->processBlockBypassed(huge, midi);
        CHECK(inst[0].proc->getLatencySamples() == (int) std::lround(20.0 * 0.001 * kRate));
        // re-prepare at a different rate while the message thread could be snapshotting
        inst[0].proc->prepareToPlay(96000.0, 2048);
        inst[0].proc->prepareToPlay(kRate, kBlock);
    }

    // ---- 10 s of audio through every instance (audio "threads" in parallel) -----------------
    std::printf("sessionbus_test: feeding 10 s of audio\n");
    {
        std::vector<std::thread> threads;
        for (auto& i : inst)
            threads.emplace_back([&i] { feed(i, 0, kLen); });
        // automation from the message thread meanwhile (parameterChanged -> deferred sync)
        for (int k = 0; k < 20; ++k)
        {
            auto* amount = inst[1].proc->apvts().getParameter(ParamIDs::amount);
            amount->setValueNotifyingHost((float) (k % 10) / 10.0f);
            pump(5);
        }
        for (auto& t : threads)
            t.join();
    }
    pump(50);
    CHECK(std::abs(bus.amount() - 0.9f) < 1.0e-3f);

    // ---- state round trip before any analysis ---------------------------------------------
    {
        juce::MemoryBlock state;
        inst[0].proc->getStateInformation(state);
        inst[0].proc->setStateInformation(state.getData(), (int) state.getSize());
        inst[0].proc->setStateInformation(nullptr, 0);
        inst[0].proc->setStateInformation("garbage", 7);
    }

    // ---- ALIGN ALL --------------------------------------------------------------------------
    std::printf("sessionbus_test: alignAll #1\n");
    inst[0].proc->alignAll();
    CHECK(bus.isAnalysing());
    CHECK(! bus.requestAlignAll(inst[0].proc->engineSettings()));   // refused while running
    CHECK(waitForAnalysis());
    auto a = bus.getAnalysis();
    std::printf("  tracks %d groups %d before %.3f after %.3f\n", (int) a.tracks.size(), (int) a.groups.size(),
                a.globalCorrelationBefore, a.globalCorrelationAfter);
    CHECK(matricesConsistent(a, 6));
    CHECK(! a.groups.empty());

    // ---- editor on one instance (headless component tree, no window) --------------------------
    {
        std::unique_ptr<juce::AudioProcessorEditor> ed(inst[0].proc->createEditor());
        CHECK(ed != nullptr);
        pump(300);   // several timer ticks with the analysis present
        ed.reset();
        pump(20);
    }

    // ---- manual overrides ------------------------------------------------------------------------
    std::printf("sessionbus_test: manual overrides\n");
    {
        const int g0 = 0;
        const int ref = a.groups[0].trackIds.back();
        bus.setReference(g0, ref);            CHECK(waitForAnalysis());
        {
            // the re-analysis may re-pick the reference inside the group; it must stay a member
            const auto g = bus.getAnalysis().groups[0];
            CHECK(std::find(g.trackIds.begin(), g.trackIds.end(), g.referenceTrackId) != g.trackIds.end());
        }
        CHECK(bus.manualReferenceFlags().size() == bus.getAnalysis().groups.size());
        const int newGroup = bus.addGroup();  CHECK(waitForAnalysis());
        bus.moveTrackToGroup(inst[5].id, newGroup); CHECK(waitForAnalysis());
        bus.renameGroup(newGroup, "Room");    CHECK(waitForAnalysis());
        CHECK(bus.getAnalysis().groups[(size_t) newGroup].name == "Room");
        bus.setDelayOverride(inst[1].id, 1.5); CHECK(waitForAnalysis());
        bus.setPolarityOverride(inst[1].id, true); CHECK(waitForAnalysis());
        inst[1].proc->setUserTrackName("Kick Out"); pump(20);
        bus.setInstanceName(inst[2].id, "Sub Kick", true); pump(20);
        CHECK(bus.instanceName(inst[1].id) == "Kick Out");
        bus.setInstanceName(inst[1].id, "Host Name", false); pump(20);
        CHECK(bus.instanceName(inst[1].id) == "Kick Out");   // user name wins
        bus.removeTrackFromGroups(inst[4].id); CHECK(waitForAnalysis());
        bus.removeGroup(newGroup);            CHECK(waitForAnalysis());
        // out-of-range arguments must be ignored
        bus.setReference(99, inst[0].id);
        bus.moveTrackToGroup(inst[0].id, -5);
        bus.removeGroup(42);
        bus.renameGroup(-1, "x");
        CHECK(waitForAnalysis());
        CHECK(matricesConsistent(bus.getAnalysis(), 6));

        int undone = 0;
        for (int k = 0; k < 5; ++k)
        {
            CHECK(bus.canUndo());
            if (bus.undo().isNotEmpty()) ++undone;
            CHECK(waitForAnalysis());
        }
        CHECK(undone == 5);
        CHECK(matricesConsistent(bus.getAnalysis(), 6));
    }

    // ---- state round trip with an analysis present -------------------------------------------
    {
        juce::MemoryBlock state;
        inst[1].proc->getStateInformation(state);
        inst[1].proc->setStateInformation(state.getData(), (int) state.getSize());
        pump(20);
    }

    // ---- delete two instances mid-way --------------------------------------------------------------
    std::printf("sessionbus_test: deleting instances 2 and 4\n");
    inst[2].proc.reset();
    pump(20);
    inst[4].proc.reset();
    pump(20);
    CHECK(bus.instances().size() == 4);
    CHECK(matricesConsistent(bus.getAnalysis(), 4));
    // regrouping must still work without the removed captures
    bus.moveTrackToGroup(inst[5].id, 0);
    CHECK(waitForAnalysis());
    CHECK(matricesConsistent(bus.getAnalysis(), 4));

    // ---- second ALIGN ALL from another instance -------------------------------------------------
    std::printf("sessionbus_test: alignAll #2\n");
    inst[3].proc->alignAll();
    CHECK(waitForAnalysis());
    a = bus.getAnalysis();
    CHECK(matricesConsistent(a, 4));
    CHECK(! bus.canUndo());   // a fresh analysis clears the history

    // ---- resetSession + a new instance joining ---------------------------------------------------
    bus.resetSession();
    pump(20);
    CHECK(bus.getAnalysis().tracks.empty() && bus.getAnalysis().groups.empty());
    inst[2].proc = makeProcessor(1);
    inst[2].id   = inst[2].proc->instanceId();
    feed(inst[2], 0, kLen);
    pump(20);
    CHECK(bus.instances().size() == 5);

    // ---- destroy everything while an analysis is running ----------------------------------------
    std::printf("sessionbus_test: alignAll #3 + teardown while analysing\n");
    inst[0].proc->alignAll();
    CHECK(bus.isAnalysing());
    for (auto& i : inst)
        i.proc.reset();          // the last one waits for the thread and clears the analysis
    pump(100);
    CHECK(bus.instances().empty());
    CHECK(! bus.isAnalysing());
    CHECK(bus.getAnalysis().tracks.empty());

    // ---- a late instance after the session emptied (host re-opening a project) ------------------
    {
        auto p = makeProcessor();
        pump(20);
        p->alignAll();
        CHECK(waitForAnalysis());
        CHECK(matricesConsistent(bus.getAnalysis(), 1));
        p.reset();
        pump(50);
    }
}
