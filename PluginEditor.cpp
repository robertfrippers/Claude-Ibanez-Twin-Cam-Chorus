#include "PluginEditor.h"

namespace
{
// Ibanez blue, the black skirts, the grey-green knob faces and the white print.
const juce::Colour blueTop   { 0xff0287fa };
const juce::Colour blueBody  { 0xff0580e6 };
const juce::Colour blueEdge  { 0xff0560b8 };
const juce::Colour blueLight { 0xff56b9ff };
const juce::Colour blackBody { 0xff20232a };
const juce::Colour printed   { 0xfff4f7fb };
const juce::Colour lit       { 0xff62d2ff };
const juce::Colour dimWord   { 0xff6d7c8c };
const juce::Colour darkPanel { 0xff1d2025 };

juce::Font font (float height, bool bold = false)
{
    return juce::Font (juce::FontOptions (height, bold ? juce::Font::bold : juce::Font::plain));
}

constexpr float kPi = 3.14159265f;

// The pedal artwork is laid out in the pixels of the photo (645 x 1122) and placed here.
constexpr float scale = 0.651f, originX = 40.0f, originY = 24.0f;
juce::Point<float> at (float x, float y) { return { originX + x * scale, originY + y * scale }; }
juce::Rectangle<float> box (float x0, float y0, float x1, float y1)
{
    return juce::Rectangle<float> (at (x0, y0), at (x1, y1));
}

constexpr float knobSize = 104.0f;
const juce::Point<float> speedA = at (158.0f, 148.0f), widthA = at (158.0f, 336.0f),
                         speedB = at (468.0f, 150.0f), widthB = at (468.0f, 340.0f);
const juce::Point<float> ledCentre = at (313.0f, 82.0f);
const juce::Rectangle<float> padArea = box (205.0f, 585.0f, 582.0f, 1072.0f);
constexpr float sideX = 508.0f, sideW = 364.0f;
}

TwinCamLookAndFeel::TwinCamLookAndFeel()
{
    setColour (juce::Slider::textBoxTextColourId, printed);
    setColour (juce::Slider::textBoxBackgroundColourId, juce::Colours::transparentBlack);
    setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
    setColour (juce::Label::textColourId, printed);
    setColour (juce::TextEditor::textColourId, juce::Colours::white);
    setColour (juce::BubbleComponent::backgroundColourId, juce::Colour (0xff0b0e12));
    setColour (juce::BubbleComponent::outlineColourId, blueLight);
}

// Black skirt with a ring of dots, a grey-green face, a dark wedge and a white pointer.
void TwinCamLookAndFeel::drawRotarySlider (juce::Graphics& g, int x, int y, int w, int h, float position,
                                           float startAngle, float endAngle, juce::Slider&)
{
    const auto bounds = juce::Rectangle<int> (x, y, w, h).toFloat();
    const auto centre = bounds.getCentre();
    const float skirt = juce::jmin (bounds.getWidth(), bounds.getHeight()) * 0.5f * 0.73f;
    const float angle = startAngle + position * (endAngle - startAngle);
    const auto circle = [centre] (float r) { return juce::Rectangle<float> (r * 2.0f, r * 2.0f).withCentre (centre); };

    // Ten-and-one dots round the knob.
    g.setColour (juce::Colour (0xff0b1220));
    for (int i = 0; i <= 10; ++i)
    {
        const float a = startAngle + (float) i / 10.0f * (endAngle - startAngle);
        g.fillEllipse (juce::Rectangle<float> (3.4f, 3.4f).withCentre (centre.getPointOnCircumference (skirt * 1.22f, a)));
    }

    // Soft shadow on the blue, then the skirt.
    g.setColour (juce::Colour (0xff03264d).withAlpha (0.45f));
    g.fillEllipse (circle (skirt * 1.04f).translated (1.5f, 4.0f));
    g.setGradientFill ({ juce::Colour (0xff3b3e44), centre.x - skirt * 0.7f, centre.y - skirt * 0.9f,
                         juce::Colour (0xff08090b), centre.x + skirt * 0.5f, centre.y + skirt, false });
    g.fillEllipse (circle (skirt));
    g.setColour (juce::Colour (0xff000000).withAlpha (0.7f));
    g.drawEllipse (circle (skirt), 1.2f);
    g.setColour (juce::Colours::white.withAlpha (0.10f));
    g.drawEllipse (circle (skirt * 0.97f), 1.0f);

    // Face.
    const float face = skirt * 0.80f;
    g.setGradientFill ({ juce::Colour (0xffb7c4b8), centre.x - face * 0.6f, centre.y - face, juce::Colour (0xff7f8d83),
                         centre.x + face * 0.6f, centre.y + face, false });
    g.fillEllipse (circle (face));

    // Fine texture.
    juce::Random random (7);
    for (int i = 0; i < 160; ++i)
    {
        const float r = face * std::sqrt (random.nextFloat()), a = random.nextFloat() * 2.0f * kPi;
        g.setColour ((random.nextBool() ? juce::Colours::white : juce::Colours::black).withAlpha (0.10f));
        g.fillRect (juce::Rectangle<float> (1.3f, 1.3f).withCentre (centre.getPointOnCircumference (r, a)));
    }

    g.setColour (juce::Colours::black.withAlpha (0.45f));
    g.drawEllipse (circle (face), 1.0f);

    // The dark wedge that runs clockwise from the pointer.
    juce::Path wedge;
    wedge.addPieSegment (circle (face * 0.97f), angle, angle + 0.62f, 0.0f);
    g.setColour (juce::Colour (0xff313a35).withAlpha (0.82f));
    g.fillPath (wedge);

    juce::Path pointer;
    pointer.addRoundedRectangle (-1.9f, -face * 0.98f, 3.8f, face * 0.88f, 1.5f);
    g.setColour (juce::Colour (0xfff7f9f7));
    g.fillPath (pointer, juce::AffineTransform::rotation (angle).translated (centre));
}

//==============================================================================
WordSwitch::WordSwitch (juce::RangedAudioParameter& p, juce::StringArray words)
    : labels (std::move (words)), parameter (p),
      attachment (p, [this] (float v) { selected = juce::roundToInt (v); repaint(); }, nullptr)
{
    setWantsKeyboardFocus (true);
    setTitle (p.getName (40));
    attachment.sendInitialUpdate();
}

void WordSwitch::choose (int index)
{
    index = juce::jlimit (0, labels.size() - 1, index);

    if (index != selected)
    {
        selected = index;
        attachment.setValueAsCompleteGesture ((float) index);
        repaint();
    }
}

void WordSwitch::mouseDown (const juce::MouseEvent& e)
{
    choose ((int) (e.position.x / (float) getWidth() * (float) labels.size()));
}

void WordSwitch::mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails& d)
{
    choose (selected + (d.deltaY > 0.0f ? -1 : 1));
}

bool WordSwitch::keyPressed (const juce::KeyPress& key)
{
    if (key == juce::KeyPress::rightKey || key == juce::KeyPress::downKey) { choose (selected + 1); return true; }
    if (key == juce::KeyPress::leftKey || key == juce::KeyPress::upKey)    { choose (selected - 1); return true; }
    return false;
}

// Printed words in a recessed strip; the chosen one sits in a lit pill.
void WordSwitch::paint (juce::Graphics& g)
{
    const auto strip = getLocalBounds().toFloat().reduced (0.5f);
    g.setColour (juce::Colour (0xff0c0e12));
    g.fillRoundedRectangle (strip, 8.0f);
    g.setColour (juce::Colour (0xff2c3138));
    g.drawRoundedRectangle (strip, 8.0f, 1.0f);

    const float cell = (float) getWidth() / (float) labels.size();

    for (int i = 0; i < labels.size(); ++i)
    {
        const auto area = juce::Rectangle<float> ((float) i * cell, 0.0f, cell, (float) getHeight()).reduced (3.0f);
        const bool on = i == selected;

        if (on)
        {
            g.setGradientFill ({ juce::Colour (0xff0d3a63), area.getX(), area.getY(), juce::Colour (0xff072442), area.getX(), area.getBottom(), false });
            g.fillRoundedRectangle (area, 6.0f);
            g.setColour (lit.withAlpha (0.55f));
            g.drawRoundedRectangle (area, 6.0f, 1.2f);
        }

        g.setFont (font (13.0f, true));
        g.setColour (on ? lit : dimWord);
        g.drawText (labels[i], area.toNearestInt(), juce::Justification::centred);
    }

    if (hasKeyboardFocus (false))
    {
        g.setColour (lit);
        g.drawRoundedRectangle (getLocalBounds().toFloat().reduced (0.5f), 8.0f, 1.4f);
    }
}

//==============================================================================
void TwinCamEditor::Pad::paintButton (juce::Graphics& g, bool highlighted, bool down)
{
    const auto area = getLocalBounds().toFloat();

    if (down)
    {
        g.setColour (juce::Colours::black.withAlpha (0.35f));
        g.fillRoundedRectangle (area, 10.0f);
    }
    else if (highlighted)
    {
        g.setColour (juce::Colours::white.withAlpha (0.05f));
        g.fillRoundedRectangle (area, 10.0f);
    }

    if (hasKeyboardFocus (false))
    {
        g.setColour (lit);
        g.drawRoundedRectangle (area.reduced (2.0f), 10.0f, 1.6f);
    }
}

//==============================================================================
void TwinCamEditor::ModDisplay::push (float a, float b, float delayMs, float clockHz, bool on)
{
    std::copy (lfoA.begin() + 1, lfoA.end(), lfoA.begin());
    std::copy (lfoB.begin() + 1, lfoB.end(), lfoB.begin());
    std::copy (delay.begin() + 1, delay.end(), delay.begin());
    lfoA.back() = a;
    lfoB.back() = b;
    delay.back() = delayMs;
    delayNow = delayMs;
    clockNow = clockHz;
    engaged = on;
    repaint();
}

void TwinCamEditor::ModDisplay::paint (juce::Graphics& g)
{
    const auto area = getLocalBounds().toFloat();
    g.setGradientFill ({ juce::Colour (0xff070b10), 0.0f, 0.0f, juce::Colour (0xff0d141c), 0.0f, area.getBottom(), false });
    g.fillRoundedRectangle (area, 8.0f);
    g.setColour (juce::Colour (0xff2c3138));
    g.drawRoundedRectangle (area.reduced (0.5f), 8.0f, 1.0f);

    const auto plot = area.reduced (10.0f, 26.0f).withTrimmedBottom (4.0f);
    g.setColour (juce::Colour (0xff17222e));
    for (int i = 0; i <= 4; ++i)
        g.drawHorizontalLine ((int) (plot.getY() + plot.getHeight() * (float) i / 4.0f), plot.getX(), plot.getRight());

    auto trace = [&] (const std::array<float, length>& values, float low, float high, juce::Colour colour, float thickness)
    {
        juce::Path path;
        for (int i = 0; i < length; ++i)
        {
            const float v = juce::jlimit (0.0f, 1.0f, (values[(size_t) i] - low) / (high - low));
            const juce::Point<float> p (plot.getX() + plot.getWidth() * (float) i / (float) (length - 1),
                                        plot.getBottom() - v * plot.getHeight());
            if (i == 0) path.startNewSubPath (p); else path.lineTo (p);
        }
        g.setColour (colour);
        g.strokePath (path, juce::PathStrokeType (thickness, juce::PathStrokeType::curved));
    };

    trace (lfoA, -1.0f, 1.0f, lit.withAlpha (engaged ? 0.28f : 0.1f), 1.0f);
    trace (lfoB, -1.0f, 1.0f, juce::Colour (0xfff0f4ff).withAlpha (engaged ? 0.22f : 0.08f), 1.0f);
    trace (delay, 4.0f, 22.0f, juce::Colour (0xff3da5ff).withAlpha (engaged ? 1.0f : 0.3f), 2.0f);

    g.setFont (font (11.5f, true));
    g.setColour (dimWord);
    g.drawText ("DELAY", 12, 6, 50, 16, juce::Justification::centredLeft);
    g.setColour (lit);
    g.drawText (juce::String (delayNow, 1) + " ms", 58, 6, 70, 16, juce::Justification::centredLeft);
    g.setColour (dimWord);
    g.drawText ("CLOCK", getWidth() - 160, 6, 50, 16, juce::Justification::centredRight);
    g.setColour (lit);
    g.drawText (juce::String (clockNow / 1000.0f, 1) + " kHz", getWidth() - 106, 6, 96, 16, juce::Justification::centredRight);
}

//==============================================================================
TwinCamEditor::Panel::Panel (TwinCamProcessor& p)
    : processor (p),
      output (*p.parameters.getParameter ("output"), { "STEREO", "OUT 1", "OUT 2" }),
      input (*p.parameters.getParameter ("inputChannel"), { "LEFT", "RIGHT", "L+R" }),
      footswitch (*p.parameters.getParameter ("engaged"), { "BYPASS", "ON" })
{
    addKnob ("speedA", "", "", speedA, true);
    addKnob ("widthA", "", "", widthA, true);
    addKnob ("speedB", "", "", speedB, true);
    addKnob ("widthB", "", "", widthB, true);
    addKnob ("mix", "MIX", " %", { sideX + 100.0f, 168.0f }, false);
    addKnob ("delay", "DELAY", "x", { sideX + 264.0f, 168.0f }, false);

    pad.setBounds (padArea.toNearestInt());
    addAndMakeVisible (pad);
    padAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (p.parameters, "engaged", pad);

    output.setBounds ((int) sideX + 32, 328, 300, 34);
    input.setBounds ((int) sideX + 32, 414, 300, 34);
    footswitch.setBounds ((int) sideX + 32, 500, 300, 34);
    display.setBounds ((int) sideX + 18, 578, (int) sideW - 36, 170);

    for (auto* c : { (juce::Component*) &output, (juce::Component*) &input, (juce::Component*) &footswitch, (juce::Component*) &display })
        addAndMakeVisible (c);
}

void TwinCamEditor::Panel::addKnob (const char* id, const juce::String& text, const juce::String& unit,
                                    juce::Point<float> centre, bool onPedal)
{
    auto* k = knobs.add (new Knob());
    const auto area = juce::Rectangle<float> (knobSize, knobSize + (onPedal ? 0.0f : 20.0f))
                          .withCentre ({ centre.x, centre.y + (onPedal ? 0.0f : 10.0f) }).toNearestInt();

    k->slider.setComponentID (id);
    k->slider.setTitle (text.isEmpty() ? juce::String (id) : text);
    k->slider.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
    k->slider.setRotaryParameters (1.25f * kPi, 2.75f * kPi, true);

    if (onPedal)
    {
        k->slider.setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
        k->slider.setPopupDisplayEnabled (true, true, nullptr);
    }
    else
    {
        k->slider.setTextBoxStyle (juce::Slider::TextBoxBelow, false, 90, 18);
        k->label.setText (text, juce::dontSendNotification);
        k->label.setJustificationType (juce::Justification::centred);
        k->label.setFont (font (14.0f, true));
        k->label.setColour (juce::Label::textColourId, lit);
        k->label.setBorderSize ({});
        k->label.setBounds (juce::Rectangle<int> (110, 20).withCentre ({ (int) centre.x, (int) centre.y - 72 }));
        addAndMakeVisible (k->label);
    }

    k->slider.setBounds (area);
    addAndMakeVisible (k->slider);
    k->attachment = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (
        processor.parameters, id, k->slider);

    if (! onPedal)
    {
        const int places = unit == "x" ? 2 : 0;
        k->slider.textFromValueFunction = [unit, places] (double v)
        {
            return (places > 0 ? juce::String (v, places) : juce::String (juce::roundToInt (v))) + unit;
        };
        k->slider.updateText();
    }

    if (auto* parameter = processor.parameters.getParameter (id))
        k->slider.setDoubleClickReturnValue (true, parameter->convertFrom0to1 (parameter->getDefaultValue()));
}

void TwinCamEditor::Panel::tick()
{
    on = pad.getToggleState();
    display.push (processor.lfoA.load(), processor.lfoB.load(), processor.delayNow.load(), processor.clockNow.load(), on);
    repaint (juce::Rectangle<int> (70, 70).withCentre (ledCentre.toInt()));
}

juce::Image TwinCamEditor::Panel::renderBackground()
{
    constexpr int resolution = 2;
    juce::Image image (juce::Image::ARGB, designWidth * resolution, designHeight * resolution, true);
    juce::Graphics g (image);
    g.addTransform (juce::AffineTransform::scale ((float) resolution));
    g.fillAll (juce::Colour (0xff0a0b0d));
    juce::Random random (21);

    // Shadow under the whole pedal.
    {
        juce::Path shadow;
        shadow.addRoundedRectangle (box (0.0f, 440.0f, 625.0f, 1118.0f).translated (0.0f, 6.0f), 16.0f);
        g.setColour (juce::Colours::black.withAlpha (0.6f));
        g.fillPath (shadow);
    }

    // The upper casting, then the wider lower body.
    const auto upper = box (25.0f, 10.0f, 600.0f, 452.0f), lower = box (4.0f, 440.0f, 621.0f, 1108.0f);

    auto paintBlue = [&] (juce::Rectangle<float> area, float radius, juce::Colour top, juce::Colour bottom)
    {
        juce::Path outline;
        outline.addRoundedRectangle (area, radius);
        g.setGradientFill ({ top, 0.0f, area.getY(), bottom, 0.0f, area.getBottom(), false });
        g.fillPath (outline);

        const juce::Graphics::ScopedSaveState state (g);
        g.reduceClipRegion (outline);

        // Matt, slightly mottled paint.
        for (int i = 0; i < 700; ++i)
        {
            const float px = area.getX() + random.nextFloat() * area.getWidth(), py = area.getY() + random.nextFloat() * area.getHeight();
            g.setColour ((random.nextBool() ? juce::Colours::white : juce::Colours::black).withAlpha (0.008f + random.nextFloat() * 0.012f));
            g.fillEllipse (px, py, 8.0f + random.nextFloat() * 22.0f, 8.0f + random.nextFloat() * 22.0f);
        }

        // Rolled edge: darker rim, light inner line.
        g.setColour (blueEdge);
        g.strokePath (outline, juce::PathStrokeType (5.0f));
        g.setColour (blueLight.withAlpha (0.55f));
        g.drawRoundedRectangle (area.reduced (5.0f), radius - 4.0f, 1.2f);
    };

    paintBlue (lower, 16.0f, blueBody.brighter (0.05f), blueBody.darker (0.15f));
    paintBlue (upper, 15.0f, blueTop, blueBody);
    g.setColour (juce::Colours::black.withAlpha (0.35f));
    g.fillRect (box (30.0f, 440.0f, 596.0f, 447.0f));

    // Header print and rule.
    g.setFont (font (9.0f, true));
    g.setColour (printed);
    g.drawText (juce::CharPointer_UTF8 ("\xe2\x96\xb2OUT"), box (115.0f, 24.0f, 205.0f, 44.0f).toNearestInt(), juce::Justification::centred);
    g.drawText (juce::CharPointer_UTF8 ("\xe2\x96\xb2" "B/D OUT"), box (235.0f, 24.0f, 325.0f, 44.0f).toNearestInt(), juce::Justification::centred);
    g.drawText (juce::CharPointer_UTF8 ("\xe2\x97\x8f" "9V DC"), box (320.0f, 24.0f, 410.0f, 44.0f).toNearestInt(), juce::Justification::centred);
    g.drawText (juce::CharPointer_UTF8 ("\xe2\x96\xbc" "IN"), box (420.0f, 24.0f, 510.0f, 44.0f).toNearestInt(), juce::Justification::centred);
    g.setColour (printed.withAlpha (0.8f));
    g.drawLine (at (85.0f, 47.0f).x, at (85.0f, 47.0f).y, at (540.0f, 47.0f).x, at (540.0f, 47.0f).y, 1.0f);

    // Knob titles, scale ends, and the brackets.
    auto name = [&] (const juce::String& text, juce::Point<float> knobCentre)
    {
        g.setColour (printed);
        g.setFont (font (16.5f, true).withExtraKerningFactor (0.03f));
        g.drawText (text, juce::Rectangle<float> (120.0f, 20.0f).withCentre ({ knobCentre.x, knobCentre.y - 55.0f }).toNearestInt(),
                    juce::Justification::centred);
        g.setFont (font (11.0f, true));
        g.drawText ("0", juce::Rectangle<float> (24.0f, 14.0f).withCentre ({ knobCentre.x - 33.0f, knobCentre.y + 53.0f }).toNearestInt(), juce::Justification::centred);
        g.drawText ("10", juce::Rectangle<float> (24.0f, 14.0f).withCentre ({ knobCentre.x + 33.0f, knobCentre.y + 53.0f }).toNearestInt(), juce::Justification::centred);
    };
    name ("SPEED", speedA); name ("WIDTH", widthA);
    name ("SPEED", speedB); name ("WIDTH", widthB);

    g.setColour (juce::Colour (0xff061630));
    {
        const auto topLeft = at (262.0f, 100.0f), bottomLeft = at (262.0f, 408.0f);
        const float tick = 22.0f * scale;
        g.drawLine (topLeft.x, topLeft.y, bottomLeft.x, bottomLeft.y, 1.6f);
        g.drawLine (topLeft.x - tick, topLeft.y, topLeft.x, topLeft.y, 1.6f);
        g.drawLine (bottomLeft.x - tick, bottomLeft.y, bottomLeft.x, bottomLeft.y, 1.6f);

        const auto topRight = at (362.0f, 100.0f), bottomRight = at (362.0f, 408.0f);
        g.drawLine (topRight.x, topRight.y, bottomRight.x, bottomRight.y, 1.6f);
        g.drawLine (topRight.x, topRight.y, topRight.x + tick, topRight.y, 1.6f);
        g.drawLine (bottomRight.x, bottomRight.y, bottomRight.x + tick, bottomRight.y, 1.6f);

        g.setColour (juce::Colour (0xff061630));
        g.setFont (font (12.5f, true));
        g.drawText (juce::CharPointer_UTF8 ("\xe2\x96\xbc"), juce::Rectangle<float> (18.0f, 16.0f).withCentre (at (262.0f, 262.0f)).toNearestInt(), juce::Justification::centred);
        g.drawText ("B", juce::Rectangle<float> (18.0f, 16.0f).withCentre (at (368.0f, 262.0f)).toNearestInt(), juce::Justification::centred);
    }

    // Black name plate.
    {
        const auto plate = box (33.0f, 465.0f, 592.0f, 553.0f);
        g.setColour (juce::Colours::black.withAlpha (0.5f));
        g.fillRoundedRectangle (plate.translated (0.0f, 2.5f), 6.0f);
        g.setGradientFill ({ juce::Colour (0xff2a2d33), 0.0f, plate.getY(), juce::Colour (0xff121417), 0.0f, plate.getBottom(), false });
        g.fillRoundedRectangle (plate, 6.0f);
        g.setColour (juce::Colour (0xff3a3e46));
        g.drawRoundedRectangle (plate.reduced (0.5f), 6.0f, 1.0f);

        g.setColour (printed);
        g.setFont (font (23.0f, true).withExtraKerningFactor (0.11f));
        g.drawText ("TWIN CAM", box (68.0f, 482.0f, 290.0f, 530.0f).toNearestInt(), juce::Justification::centredLeft);
        g.setFont (font (36.0f, true).withExtraKerningFactor (0.05f));
        g.drawText ("CHORUS", box (290.0f, 476.0f, 580.0f, 534.0f).toNearestInt(), juce::Justification::centredLeft);
    }

    // Left stripes panel, TC10 badge and the battery door.
    {
        const auto strip = box (33.0f, 555.0f, 180.0f, 1085.0f);
        g.setGradientFill ({ juce::Colour (0xff1b1e23), strip.getX(), 0.0f, juce::Colour (0xff101215), strip.getRight(), 0.0f, false });
        g.fillRoundedRectangle (strip, 5.0f);
        g.setColour (juce::Colour (0xff343840));
        g.drawRoundedRectangle (strip.reduced (0.5f), 5.0f, 1.0f);

        g.setColour (juce::Colour (0xff0b78ee));
        for (const float y : { 620.0f, 639.0f, 662.0f, 687.0f, 714.0f, 742.0f, 796.0f, 848.0f, 902.0f, 948.0f, 1004.0f, 1047.0f })
            g.drawLine (at (38.0f, y).x, at (38.0f, y).y, at (176.0f, y).x, at (176.0f, y).y, 1.3f);

        g.setColour (printed);
        g.setFont (font (22.0f, true).withExtraKerningFactor (0.02f));
        g.drawText ("TC10", box (60.0f, 574.0f, 155.0f, 616.0f).toNearestInt(), juce::Justification::centred);

        const auto door = box (4.0f, 922.0f, 84.0f, 1040.0f);
        g.setGradientFill ({ blueBody.brighter (0.05f), 0.0f, door.getY(), blueBody.darker (0.1f), 0.0f, door.getBottom(), false });
        g.fillRoundedRectangle (door, 5.0f);
        g.setColour (blueEdge);
        g.drawRoundedRectangle (door, 5.0f, 2.0f);
        g.setColour (juce::Colour (0xff0a0b0d));
        g.fillRoundedRectangle (box (0.0f, 940.0f, 22.0f, 1010.0f), 6.0f);

        g.setColour (printed);
        g.setFont (font (10.0f, true));
        g.drawText (juce::CharPointer_UTF8 ("\xe2\x97\x80" "OPEN"), box (88.0f, 975.0f, 176.0f, 1012.0f).toNearestInt(), juce::Justification::centred);
    }

    // The rubber pad in its blue surround.
    {
        const auto surround = box (183.0f, 560.0f, 600.0f, 1088.0f);
        g.setColour (blueEdge.darker (0.4f));
        g.fillRoundedRectangle (surround, 8.0f);
        g.setColour (juce::Colour (0xff0668d0));
        g.fillRoundedRectangle (surround.reduced (2.5f), 7.0f);

        g.setColour (juce::Colours::black.withAlpha (0.6f));
        g.fillRoundedRectangle (padArea.translated (0.0f, 3.0f), 9.0f);
        g.setGradientFill ({ juce::Colour (0xff23252a), 0.0f, padArea.getY(), juce::Colour (0xff0f1013), 0.0f, padArea.getBottom(), false });
        g.fillRoundedRectangle (padArea, 9.0f);

        juce::Path clip;
        clip.addRoundedRectangle (padArea, 9.0f);
        const juce::Graphics::ScopedSaveState state (g);
        g.reduceClipRegion (clip);

        // Flat upper bar, then the lugs.
        g.setGradientFill ({ juce::Colour (0xff17181c), 0.0f, padArea.getY(), juce::Colour (0xff2a2c32), 0.0f, at (0.0f, 650.0f).y, false });
        g.fillRect (box (205.0f, 585.0f, 582.0f, 650.0f));
        g.setColour (juce::Colour (0xff3d4048));
        g.drawLine (at (205.0f, 650.0f).x, at (205.0f, 650.0f).y, at (582.0f, 650.0f).x, at (582.0f, 650.0f).y, 1.2f);

        auto lug = [&] (float cx, float top, float width, float height)
        {
            juce::Path t;
            t.startNewSubPath (at (cx - width * 0.5f, top));
            t.lineTo (at (cx + width * 0.5f, top));
            t.lineTo (at (cx, top + height));
            t.closeSubPath();
            g.setColour (juce::Colour (0xff08090b));
            g.fillPath (t);
            g.setColour (juce::Colour (0xff4a4e57));
            g.strokePath (t.createPathWithRoundedCorners (3.0f), juce::PathStrokeType (1.4f));
        };

        // Rows of downward lugs, each row shifted half a pitch: the diamond ribbing.
        for (int row = 0; row < 5; ++row)
        {
            const float top = 672.0f + (float) row * 50.0f;
            for (int k = -1; k < 5; ++k)
                lug ((row % 2 == 0 ? 285.0f : 340.0f) + (float) k * 110.0f, top, 104.0f, 38.0f);
        }
        for (int row = 0; row < 2; ++row)
        {
            const float top = 1002.0f + (float) row * 46.0f;
            for (int k = -1; k < 5; ++k)
                lug ((row % 2 == 0 ? 285.0f : 340.0f) + (float) k * 110.0f, top, 104.0f, 34.0f);
        }
    }

    // The side panel for the added controls.
    {
        const juce::Rectangle<float> area (sideX, 24.0f, sideW, 731.0f);
        g.setColour (juce::Colours::black.withAlpha (0.5f));
        g.fillRoundedRectangle (area.translated (0.0f, 4.0f), 20.0f);
        g.setGradientFill ({ juce::Colour (0xff262a31), 0.0f, area.getY(), juce::Colour (0xff15171b), 0.0f, area.getBottom(), false });
        g.fillRoundedRectangle (area, 20.0f);
        g.setColour (blueEdge);
        g.drawRoundedRectangle (area.reduced (1.0f), 20.0f, 2.0f);
        g.setColour (blueLight.withAlpha (0.25f));
        g.drawRoundedRectangle (area.reduced (5.0f), 16.0f, 1.0f);

        g.setColour (blueTop);
        g.fillRoundedRectangle (juce::Rectangle<float> (sideX + 28.0f, 38.0f, sideW - 56.0f, 4.0f), 2.0f);
        g.setColour (printed);
        g.setFont (font (17.0f, true).withExtraKerningFactor (0.12f));
        g.drawText ("EXTRAS", juce::Rectangle<float> (sideX, 48.0f, sideW, 24.0f).toNearestInt(), juce::Justification::centred);
        g.setColour (dimWord);
        g.setFont (font (11.0f));
        g.drawText ("mix and delay trim are not on the pedal", juce::Rectangle<float> (sideX, 72.0f, sideW, 16.0f).toNearestInt(), juce::Justification::centred);

        auto heading = [&] (const juce::String& text, const juce::String& note, float y)
        {
            g.setColour (lit);
            g.setFont (font (13.0f, true).withExtraKerningFactor (0.1f));
            g.drawText (text, juce::Rectangle<float> (sideX + 32.0f, y, 150.0f, 18.0f).toNearestInt(), juce::Justification::centredLeft);
            g.setColour (dimWord);
            g.setFont (font (11.0f));
            g.drawText (note, juce::Rectangle<float> (sideX + 120.0f, y, sideW - 152.0f, 18.0f).toNearestInt(), juce::Justification::centredRight);
        };
        heading ("OUTPUT", "OUT 1 left, OUT 2 right: the wet is flipped", 304.0f);
        heading ("INPUT", "which side of a stereo input is used", 390.0f);
        heading ("FOOTSWITCH", "bypass is true bypass", 476.0f);
        heading ("MOTION", "delay time, and both LFOs", 556.0f);

        g.setColour (blueEdge.withAlpha (0.6f));
        for (const float y : { 280.0f, 372.0f, 458.0f, 544.0f })
            g.drawHorizontalLine ((int) y, sideX + 28.0f, sideX + sideW - 28.0f);
    }

    return image;
}

void TwinCamEditor::Panel::paint (juce::Graphics& g)
{
    g.drawImage (backdrop, getLocalBounds().toFloat());

    // The red LED between the two knob columns.
    const float level = on ? 1.0f : 0.0f;
    const auto at = ledCentre;
    const auto disc = [at] (float r) { return juce::Rectangle<float> (r * 2.0f, r * 2.0f).withCentre (at); };

    if (on)
    {
        g.setGradientFill ({ juce::Colour (0xffff2a1a).withAlpha (0.55f), at.x, at.y, juce::Colour (0xffff2a1a).withAlpha (0.0f), at.x + 26.0f, at.y, true });
        g.fillEllipse (disc (26.0f));
    }

    g.setColour (juce::Colour (0xff0568c8));
    g.fillEllipse (disc (11.5f));
    g.setColour (juce::Colour (0xff03356e));
    g.drawEllipse (disc (11.5f), 1.4f);
    g.setColour (juce::Colour (0xff4b0809).interpolatedWith (juce::Colour (0xffff2a1c), level));
    g.fillEllipse (disc (8.5f));
    g.setColour (juce::Colours::white.withAlpha (0.25f + 0.45f * level));
    g.fillEllipse (juce::Rectangle<float> (4.0f, 3.2f).withCentre (at.translated (-2.2f, -2.6f)));
}

//==============================================================================
TwinCamEditor::TwinCamEditor (TwinCamProcessor& p)
    : AudioProcessorEditor (&p), presetBar (p.presets), panel (p)
{
    setLookAndFeel (&lookAndFeel);
    presetBar.setBounds (0, 0, designWidth, PresetBar::height);
    addAndMakeVisible (presetBar);
    panel.setBounds (0, PresetBar::height, designWidth, designHeight);
    addAndMakeVisible (panel);
    panel.sendLookAndFeelChange(); // rebuild slider text boxes with this style

    constexpr int fullHeight = designHeight + PresetBar::height;
    setResizable (true, true);
    setResizeLimits (designWidth * 2 / 3, fullHeight * 2 / 3, designWidth * 2, fullHeight * 2);
    getConstrainer()->setFixedAspectRatio ((double) designWidth / fullHeight);
    setSize (designWidth, fullHeight);
    panel.tick();
    startTimerHz (30);
}

TwinCamEditor::~TwinCamEditor() { setLookAndFeel (nullptr); }

void TwinCamEditor::paint (juce::Graphics& g) { g.fillAll (juce::Colour (0xff0a0b0d)); }

void TwinCamEditor::resized()
{
    const float scaleNow = juce::jmin ((float) getWidth() / designWidth,
                                       (float) getHeight() / (designHeight + PresetBar::height));
    presetBar.setTransform (juce::AffineTransform::scale (scaleNow));
    panel.setTransform (juce::AffineTransform::scale (scaleNow));
}
