#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_audio_utils/juce_audio_utils.h>
#include "Engine.h"
#include "Presets.h"

class TwinCamProcessor final : public juce::AudioProcessor
{
public:
    TwinCamProcessor();
    ~TwinCamProcessor() override = default;

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    void reset() override;
    bool isBusesLayoutSupported (const BusesLayout&) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    using juce::AudioProcessor::processBlock;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return JucePlugin_Name; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    double getTailLengthSeconds() const override { return 1.0; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock&) override;
    void setStateInformation (const void*, int) override;

    juce::AudioProcessorValueTreeState parameters;
    PresetStore presets;

    // For the interface lamp and display.
    std::atomic<float> lfoA { 0.0f }, lfoB { 0.0f }, delayNow { 8.0f }, clockNow { 64000.0f };

private:
    static juce::AudioProcessorValueTreeState::ParameterLayout createLayout();
    tc::Params readParams() const;
    float value (const char* id) const { return parameters.getRawParameterValue (id)->load(); }

    tc::Engine engine;
    juce::AudioBuffer<float> work;
    int maxBlock = 512;
    bool prepared = false;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (TwinCamProcessor)
};
