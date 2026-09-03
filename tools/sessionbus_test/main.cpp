// sessionbus_test - in-process stress test of SessionBus + AlignProProcessor (docs/STABILITY.md).
//
// Six processors are created in one process (like six tracks in a DAW), fed ~10 s of synthetic
// correlated drum audio through processBlock, analysed with alignAll(), then every manual
// override is exercised, two instances are deleted mid-way, the analysis is re-run, and finally
// all instances are destroyed while an analysis is running. The message loop is pumped with
// MessageManager::runDispatchLoopUntil so the async notifications are delivered as in a host.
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

} // namespace

int main()
{
    juce::ScopedJuceInitialiser_GUI gui;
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

    std::printf(failures == 0 ? "sessionbus_test: OK\n" : "sessionbus_test: %d FAILURES\n", failures);
    return failures == 0 ? 0 : 1;
}
