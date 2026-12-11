#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include "Parameters.h"

class SummitMasterProcessor final : public juce::AudioProcessor
{
public:
    SummitMasterProcessor();
    ~SummitMasterProcessor() override = default;

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    void reset() override;
    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    using AudioProcessor::processBlock;

    // Host bypass (e.g. FL Studio's mixer-slot / wrapper bypass) is routed to our own
    // latency-compensated, click-free bypass instead of JUCE's default.
    juce::AudioProcessorParameter* getBypassParameter() const override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return JucePlugin_Name; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 0.0; }

    // Factory presets appear in FL Studio's preset menu via the program interface
    int getNumPrograms() override;
    int getCurrentProgram() override { return currentProgram; }
    void setCurrentProgram (int index) override;
    const juce::String getProgramName (int index) override;
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock& destData) override;
    void setStateInformation (const void* data, int sizeInBytes) override;

    juce::AudioProcessorValueTreeState apvts;
    summit::EngineMeters& getMeters() noexcept { return engine.getMeters(); }

    // Which editor page is showing (0 = Master, 1 = Drums). Saved with the project.
    std::atomic<int> uiPage { 0 };

private:
    summit::MasteringEngine engine;
    summit::params::ParameterReader reader;
    int currentProgram = 0;
    bool wasPlaying = false;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SummitMasterProcessor)
};
