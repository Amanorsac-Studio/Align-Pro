// vst3check - loads a VST3 through JUCE's hosting code exactly like a DAW scanner would,
// instantiates it, prepares it, runs a few blocks, opens/closes the editor, and reports.
//
// Usage: vst3check <plugin.vst3> [--stress]
//   --stress  lifecycle / automation / multi-instance stress (docs/STABILITY.md):
//             20 x (instantiate -> prepare at 44.1k/48k/96k with blocks of 32/256/2048 ->
//             200 blocks with random parameter automation from another thread -> editor open /
//             close twice -> state round-trip -> release -> destroy), then 6 instances processed
//             in parallel for 500 blocks and destroyed in random order. Exit code 0 = clean.
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_audio_utils/juce_audio_utils.h>
#include <algorithm>
#include <atomic>
#include <cstdio>
#include <random>
#include <thread>

namespace {

void pumpMessages(int ms = 10)
{
    juce::MessageManager::getInstance()->runDispatchLoopUntil(ms);
}

void fillTestSignal(juce::AudioBuffer<float>& buf, int blockIndex)
{
    // a click every ~100 ms plus a low sine, so the capture ring holds something drum-like
    const int n = buf.getNumSamples();
    for (int c = 0; c < buf.getNumChannels(); ++c)
        for (int i = 0; i < n; ++i)
        {
            const int t = blockIndex * n + i;
            const float click = (t % 4800) < 32 ? 0.8f : 0.0f;
            buf.setSample(c, i, click + 0.2f * std::sin((float) t * 0.02f));
        }
}

/// Random parameter automation from a non-audio thread while the caller processes.
struct Automator {
    juce::AudioPluginInstance& inst;
    std::atomic<bool> stop { false };
    std::thread thread;
    int changes = 0;

    explicit Automator(juce::AudioPluginInstance& i, unsigned seed) : inst(i)
    {
        thread = std::thread([this, seed]
        {
            std::mt19937 rng(seed);
            std::uniform_real_distribution<float> uni(0.0f, 1.0f);
            const auto& params = inst.getParameters();
            while (! stop.load())
            {
                if (! params.isEmpty())
                {
                    auto* p = params[(int) (rng() % (unsigned) params.size())];
                    p->setValueNotifyingHost(uni(rng));
                    ++changes;
                }
                std::this_thread::sleep_for(std::chrono::microseconds(200));
            }
        });
    }
    ~Automator()
    {
        stop.store(true);
        thread.join();
    }
};

int runStress(juce::AudioPluginFormatManager& fm, const juce::PluginDescription& desc)
{
    std::mt19937 rng(1234);
    const double rates[]  = { 44100.0, 48000.0, 96000.0 };
    const int    blocks[] = { 32, 256, 2048 };

    std::printf("[stress] phase 1: 20 lifecycle iterations\n");
    for (int iter = 0; iter < 20; ++iter)
    {
        const double sr  = rates[iter % 3];
        const int    blk = blocks[(iter / 3) % 3];
        juce::String error;
        auto inst = fm.createPluginInstance(desc, sr, blk, error);
        if (inst == nullptr) { std::printf("[stress] iteration %d: INSTANTIATE FAILED: %s\n", iter, error.toRawUTF8()); return 1; }

        // odd iterations restore a state before prepareToPlay (hosts do that on session load)
        juce::MemoryBlock state;
        inst->getStateInformation(state);
        if (iter % 2 == 1)
            inst->setStateInformation(state.getData(), (int) state.getSize());

        const int numCh = (iter % 5 == 0) ? 1 : 2;
        inst->setPlayConfigDetails(numCh, numCh, sr, blk);
        inst->prepareToPlay(sr, blk);
        pumpMessages();

        {
            Automator automation(*inst, (unsigned) iter);
            juce::AudioBuffer<float> buf(numCh, blk);
            juce::MidiBuffer midi;
            for (int b = 0; b < 200; ++b)
            {
                fillTestSignal(buf, b);
                if (b % 7 == 3)
                    inst->processBlockBypassed(buf, midi);
                else
                    inst->processBlock(buf, midi);
                if (b % 50 == 49)
                    pumpMessages(1);
            }
            // odd-sized / empty buffers a host may throw at us
            juce::AudioBuffer<float> empty(numCh, 0);
            inst->processBlock(empty, midi);
            juce::AudioBuffer<float> small(numCh, 1);
            small.clear();
            inst->processBlock(small, midi);
            pumpMessages();
            std::printf("[stress] iteration %2d: sr %.0f block %4d ch %d: 200 blocks, %d automation changes, latency %d\n",
                        iter, sr, blk, numCh, automation.changes, inst->getLatencySamples());
        }

        for (int e = 0; e < 2; ++e)
        {
            std::unique_ptr<juce::AudioProcessorEditor> ed(inst->createEditorAndMakeActive());
            if (ed == nullptr) { std::printf("[stress] iteration %d: EDITOR FAILED\n", iter); return 1; }
            pumpMessages(30);
            ed.reset();
            pumpMessages();
        }

        juce::MemoryBlock state2;
        inst->getStateInformation(state2);
        inst->setStateInformation(state2.getData(), (int) state2.getSize());
        pumpMessages();
        inst->releaseResources();
        inst.reset();
        pumpMessages();
    }

    std::printf("[stress] phase 2: 6 simultaneous instances, 500 blocks in parallel threads\n");
    constexpr int kInstances = 6;
    std::vector<std::unique_ptr<juce::AudioPluginInstance>> instances;
    for (int i = 0; i < kInstances; ++i)
    {
        juce::String error;
        auto inst = fm.createPluginInstance(desc, 48000.0, 256, error);
        if (inst == nullptr) { std::printf("[stress] instance %d: INSTANTIATE FAILED: %s\n", i, error.toRawUTF8()); return 1; }
        inst->setPlayConfigDetails(2, 2, 48000.0, 256);
        inst->prepareToPlay(48000.0, 256);
        instances.push_back(std::move(inst));
    }
    pumpMessages(50);
    {
        std::vector<std::thread> threads;
        std::atomic<int> done { 0 };
        for (int i = 0; i < kInstances; ++i)
            threads.emplace_back([&, i]
            {
                juce::AudioBuffer<float> buf(2, 256);
                juce::MidiBuffer midi;
                for (int b = 0; b < 500; ++b)
                {
                    fillTestSignal(buf, b + i * 37);
                    instances[(size_t) i]->processBlock(buf, midi);
                }
                ++done;
            });
        Automator automation(*instances[0], 99);
        while (done.load() < kInstances)
            pumpMessages(5);
        for (auto& t : threads)
            t.join();
    }
    pumpMessages(50);
    // editors on two of them at once (every editor shows the whole session)
    {
        std::unique_ptr<juce::AudioProcessorEditor> e0(instances[0]->createEditorAndMakeActive());
        std::unique_ptr<juce::AudioProcessorEditor> e1(instances[3]->createEditorAndMakeActive());
        pumpMessages(100);
    }
    std::vector<int> order;
    for (int i = 0; i < kInstances; ++i)
        order.push_back(i);
    std::shuffle(order.begin(), order.end(), rng);
    for (int idx : order)
    {
        instances[(size_t) idx]->releaseResources();
        instances[(size_t) idx].reset();
        pumpMessages(5);
        std::printf("[stress] destroyed instance %d\n", idx);
    }
    pumpMessages(50);
    std::printf("[stress] OK\n");
    return 0;
}

} // namespace

int main(int argc, char** argv)
{
    if (argc < 2) { std::printf("usage: vst3check <plugin.vst3> [--stress]\n"); return 2; }
    bool stress = false;
    for (int i = 2; i < argc; ++i)
        if (juce::String(argv[i]) == "--stress")
            stress = true;
    juce::ScopedJuceInitialiser_GUI gui;

    juce::AudioPluginFormatManager fm;
    fm.addFormat(std::make_unique<juce::VST3PluginFormat>());
    juce::OwnedArray<juce::PluginDescription> found;
    juce::KnownPluginList list;
    for (auto* format : fm.getFormats())
        list.scanAndAddFile(argv[1], true, found, *format);

    if (found.isEmpty()) { std::printf("SCAN FAILED: no plugin found in %s\n", argv[1]); return 1; }
    for (auto* d : found)
        std::printf("found: %s | %s | %s | id %s | %s\n", d->name.toRawUTF8(), d->manufacturerName.toRawUTF8(),
                    d->category.toRawUTF8(), d->createIdentifierString().toRawUTF8(), d->isInstrument ? "instrument" : "effect");

    juce::String error;
    auto inst = fm.createPluginInstance(*found[0], 48000.0, 512, error);
    if (inst == nullptr) { std::printf("INSTANTIATE FAILED: %s\n", error.toRawUTF8()); return 1; }
    std::printf("instantiated: %s, %d params, latency %d, buses in %d out %d\n", inst->getName().toRawUTF8(),
                inst->getParameters().size(), inst->getLatencySamples(), inst->getBusCount(true), inst->getBusCount(false));

    inst->setPlayConfigDetails(2, 2, 48000.0, 512);
    inst->prepareToPlay(48000.0, 512);
    juce::AudioBuffer<float> buf(2, 512);
    juce::MidiBuffer midi;
    for (int i = 0; i < 20; ++i) { buf.clear(); for (int n = 0; n < 512; ++n) buf.setSample(0, n, std::sin(n * 0.1f)); inst->processBlock(buf, midi); }
    std::printf("processed 20 blocks, latency now %d, out peak %.3f\n", inst->getLatencySamples(), buf.getMagnitude(0, 512));

    juce::MemoryBlock state; inst->getStateInformation(state); inst->setStateInformation(state.getData(), (int) state.getSize());
    std::printf("state round-trip ok (%d bytes)\n", (int) state.getSize());

    if (inst->hasEditor()) {
        std::unique_ptr<juce::AudioProcessorEditor> ed(inst->createEditorAndMakeActive());
        std::printf("editor: %s %dx%d\n", ed ? "created" : "FAILED", ed ? ed->getWidth() : 0, ed ? ed->getHeight() : 0);
        ed.reset();
    }
    inst->releaseResources();
    inst.reset();
    pumpMessages(20);
    std::printf("OK\n");

    if (stress)
        return runStress(fm, *found[0]);
    return 0;
}
