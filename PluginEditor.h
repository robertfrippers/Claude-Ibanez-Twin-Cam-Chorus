#pragma once
#include "PluginProcessor.h"
#include "PresetBar.h"
#include <array>

// Knobs and words drawn entirely in code, after the pedal: black skirts with grey-green faces.
class TwinCamLookAndFeel final : public juce::LookAndFeel_V4
{
public:
    TwinCamLookAndFeel();
    void drawRotarySlider (juce::Graphics&, int x, int y, int w, int h, float position,
                           float startAngle, float endAngle, juce::Slider&) override;
};

// A row of printed words; the chosen one lights up. Click a word, use the wheel or the
// arrow keys.
class WordSwitch final : public juce::Component
{
public:
    WordSwitch (juce::RangedAudioParameter&, juce::StringArray words);

    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;
    bool keyPressed (const juce::KeyPress&) override;

    int selected = 0;

private:
    void choose (int index);

    juce::StringArray labels;
    juce::RangedAudioParameter& parameter;
    juce::ParameterAttachment attachment;
};

class TwinCamEditor final : public juce::AudioProcessorEditor, private juce::Timer
{
public:
    explicit TwinCamEditor (TwinCamProcessor&);
    ~TwinCamEditor() override;

    void paint (juce::Graphics&) override;
    void resized() override;

    static constexpr int designWidth = 900, designHeight = 780;

private:
    // Scrolling picture of the delay time and the two LFOs.
    class ModDisplay final : public juce::Component
    {
    public:
        static constexpr int length = 240;
        void push (float a, float b, float delayMs, float clockHz, bool on);
        void paint (juce::Graphics&) override;

    private:
        std::array<float, length> lfoA {}, lfoB {}, delay {};
        float delayNow = 8.0f, clockNow = 64000.0f;
        bool engaged = true;
    };

    // The big rubber pad: clicking it is stepping on the switch.
    class Pad final : public juce::Button
    {
    public:
        explicit Pad (const juce::String& name) : juce::Button (name) { setClickingTogglesState (true); }
        void paintButton (juce::Graphics&, bool highlighted, bool down) override;
    };

    // Everything is laid out at the design size and scaled as one piece.
    class Panel final : public juce::Component
    {
    public:
        explicit Panel (TwinCamProcessor&);
        void paint (juce::Graphics&) override;
        void tick();

    private:
        struct Knob
        {
            juce::Slider slider;
            juce::Label label;
            std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> attachment;
        };

        void addKnob (const char* id, const juce::String& text, const juce::String& unit,
                      juce::Point<float> centre, bool onPedal);
        static juce::Image renderBackground();

        TwinCamProcessor& processor;
        const juce::Image backdrop { renderBackground() };
        juce::OwnedArray<Knob> knobs;
        ModDisplay display;
        Pad pad { "Effect on or bypass" };
        WordSwitch output, input, footswitch;
        std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> padAttachment;
        bool on = true;
    };

    void timerCallback() override { panel.tick(); }

    TwinCamLookAndFeel lookAndFeel;
    PresetBar presetBar;
    Panel panel;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (TwinCamEditor)
};
