// vst3check - loads a VST3 through JUCE's hosting code exactly like a DAW scanner would,
// instantiates it, prepares it, runs a few blocks, opens/closes the editor, and reports.
// Usage: vst3check <path-to-.vst3>
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_audio_utils/juce_audio_utils.h>
#include <cstdio>

int main(int argc, char** argv)
{
    if (argc < 2) { std::printf("usage: vst3check <plugin.vst3>\n"); return 2; }
    juce::ScopedJuceInitialiser_GUI gui;

    juce::AudioPluginFormatManager fm;
    fm.addFormat(new juce::VST3PluginFormat());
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
    std::printf("OK\n");
    return 0;
}
