#include "PluginProcessor.h"
#include "PluginEditor.h"

TwinCamProcessor::TwinCamProcessor()
    : AudioProcessor (BusesProperties()
                          .withInput ("Input", juce::AudioChannelSet::stereo(), true)
                          .withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      parameters (*this, nullptr, "TwinCam", createLayout()),
      presets (parameters, PresetStore::defaultFile ("TwinCam Audio", "Twin Cam Chorus"), { "engaged", "inputChannel" })
{
    presets.applySavedDefault();
}

juce::AudioProcessorValueTreeState::ParameterLayout TwinCamProcessor::createLayout()
{
    using namespace juce;
    AudioProcessorValueTreeState::ParameterLayout layout;

    auto knob = [&layout] (const char* id, const String& name, float low, float high, float step,
                           float initial, float centre = 0.0f)
    {
        NormalisableRange<float> range (low, high, step);

        if (centre > 0.0f)
            range.setSkewForCentre (centre);

        layout.add (std::make_unique<AudioParameterFloat> (ParameterID { id, 1 }, name, range, initial));
    };
    auto choice = [&layout] (const char* id, const String& name, const StringArray& items)
    {
        layout.add (std::make_unique<AudioParameterChoice> (ParameterID { id, 1 }, name, items, 0));
    };

    const tc::Params d;
    layout.add (std::make_unique<AudioParameterBool> (ParameterID { "engaged", 1 }, "Effect On", d.engaged));
    knob ("speedA", "Speed A", 0.0f, 10.0f, 0.01f, d.speedA);
    knob ("widthA", "Width A", 0.0f, 10.0f, 0.01f, d.widthA);
    knob ("speedB", "Speed B", 0.0f, 10.0f, 0.01f, d.speedB);
    knob ("widthB", "Width B", 0.0f, 10.0f, 0.01f, d.widthB);
    knob ("mix", "Mix", 0.0f, 100.0f, 0.1f, d.mix);
    knob ("delay", "Delay Trim", 0.7f, 2.5f, 0.01f, d.delay, 1.2f);
    choice ("output", "Output", { "Stereo (OUT 1 left, OUT 2 right)", "OUT 1 only", "OUT 2 only" });
    choice ("inputChannel", "Input Channel", { "Left", "Right", "L+R" });

    return layout;
}

bool TwinCamProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    const auto in = layouts.getMainInputChannelSet(), out = layouts.getMainOutputChannelSet();
    const auto mono = juce::AudioChannelSet::mono(), stereo = juce::AudioChannelSet::stereo();
    return (in == mono || in == stereo) && (out == mono || out == stereo);
}

tc::Params TwinCamProcessor::readParams() const
{
    tc::Params p;
    p.engaged = value ("engaged") > 0.5f;
    p.speedA = value ("speedA");  p.widthA = value ("widthA");
    p.speedB = value ("speedB");  p.widthB = value ("widthB");
    p.mix = value ("mix");        p.delay = value ("delay");
    p.output = juce::jlimit (0, 2, juce::roundToInt (value ("output")));

    if (getTotalNumOutputChannels() < 2 && p.output == 0)
        p.output = 1;

    return p;
}

void TwinCamProcessor::prepareToPlay (double sampleRate, int samplesPerBlock)
{
    maxBlock = juce::jmax (1, samplesPerBlock);
    work.setSize (2, maxBlock);
    engine.prepare (sampleRate, readParams());
    setLatencySamples (engine.latencySamples());
    prepared = true;
}

void TwinCamProcessor::reset()
{
    if (prepared)
        engine.reset();
}

void TwinCamProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    const juce::ScopedNoDenormals noDenormals;
    const int total = buffer.getNumSamples();
    const int numIn = getTotalNumInputChannels();
    const int numOut = juce::jmin (2, getTotalNumOutputChannels(), buffer.getNumChannels());

    if (! prepared || numOut == 0)
    {
        buffer.clear();
        return;
    }

    const auto params = readParams();
    const int channel = juce::roundToInt (value ("inputChannel"));

    // Hosts may exceed the announced block size, so work in pieces.
    for (int start = 0; start < total; start += maxBlock)
    {
        const int n = juce::jmin (maxBlock, total - start);
        auto* left = work.getWritePointer (0);
        auto* right = work.getWritePointer (1);

        if (numIn == 0)
            juce::FloatVectorOperations::clear (left, n);
        else if (numIn == 1 || channel == 0)
            juce::FloatVectorOperations::copy (left, buffer.getReadPointer (0, start), n);
        else if (channel == 1)
            juce::FloatVectorOperations::copy (left, buffer.getReadPointer (1, start), n);
        else
        {
            juce::FloatVectorOperations::copyWithMultiply (left, buffer.getReadPointer (0, start), 0.5f, n);
            juce::FloatVectorOperations::addWithMultiply (left, buffer.getReadPointer (1, start), 0.5f, n);
        }

        // A single bad sample from the host must not poison the filter states.
        for (int i = 0; i < n; ++i)
            left[i] = std::isfinite (left[i]) ? juce::jlimit (-16.0f, 16.0f, left[i]) : 0.0f;

        engine.process (left, right, n, params);

        for (int ch = 0; ch < numOut; ++ch)
            buffer.copyFrom (ch, start, work, ch, 0, n);
    }

    for (int ch = numOut; ch < buffer.getNumChannels(); ++ch)
        buffer.clear (ch, 0, total);

    lfoA = (float) engine.model().lfoValueA();
    lfoB = (float) engine.model().lfoValueB();
    delayNow = (float) engine.model().delayNowMs();
    clockNow = (float) engine.model().clockHz();
}

void TwinCamProcessor::getStateInformation (juce::MemoryBlock& destination)
{
    if (const auto xml = parameters.copyState().createXml())
        copyXmlToBinary (*xml, destination);
}

void TwinCamProcessor::setStateInformation (const void* data, int size)
{
    const auto xml = getXmlFromBinary (data, size);

    if (xml != nullptr && xml->hasTagName (parameters.state.getType()))
        parameters.replaceState (juce::ValueTree::fromXml (*xml));
}

juce::AudioProcessorEditor* TwinCamProcessor::createEditor()
{
    return new TwinCamEditor (*this);
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new TwinCamProcessor();
}
