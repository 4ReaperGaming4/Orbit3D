#include "PluginEditor.h"

//==============================================================================
Orbit3DAudioProcessorEditor::Orbit3DAudioProcessorEditor (Orbit3DAudioProcessor& p)
    : AudioProcessorEditor (&p), processorRef (p), scene (p.apvts)
{
    addAndMakeVisible (scene);

    titleLabel.setText ("ORBIT3D", juce::dontSendNotification);
    titleLabel.setFont (juce::FontOptions (16.0f, juce::Font::bold));
    titleLabel.setColour (juce::Label::textColourId, juce::Colour (0xffe6edf7));
    addAndMakeVisible (titleLabel);

    hintLabel.setText ("Drag a sphere to move it  |  wheel = distance  |  drag the background to orbit  |  double-click to reset",
                       juce::dontSendNotification);
    hintLabel.setFont (juce::FontOptions (11.0f));
    hintLabel.setColour (juce::Label::textColourId, juce::Colour (0xff7d8ca6));
    hintLabel.setJustificationType (juce::Justification::centredRight);
    addAndMakeVisible (hintLabel);

    modeBox.addItemList ({ "HRTF Only", "Room Only", "HRTF + Room" }, 1);
    addAndMakeVisible (modeBox);
    modeAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment> (
        processorRef.apvts, "mode", modeBox);

    addAndMakeVisible (limiterButton);
    limiterAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (
        processorRef.apvts, "limiter", limiterButton);

    auto styleSection = [this] (juce::Label& l, const juce::String& text, juce::Colour colour)
    {
        l.setText (text, juce::dontSendNotification);
        l.setFont (juce::FontOptions (12.0f, juce::Font::bold));
        l.setColour (juce::Label::textColourId, colour);
        addAndMakeVisible (l);
    };

    styleSection (sourceALabel, "SOURCE A  (left in)",  juce::Colour (0xff32d6ff));
    styleSection (sourceBLabel, "SOURCE B  (right in)", juce::Colour (0xffff7a3c));
    styleSection (roomLabel,    "ROOM & OUTPUT",        juce::Colour (0xff9aa8bf));

    addKnob ("azA",   "Azimuth");
    addKnob ("elA",   "Elev");
    addKnob ("distA", "Dist");
    addKnob ("azB",   "Azimuth");
    addKnob ("elB",   "Elev");
    addKnob ("distB", "Dist");
    addKnob ("er",     "Early Refl");
    addKnob ("room",   "Room");
    addKnob ("size",   "Size");
    addKnob ("damp",   "Damping");
    addKnob ("drywet", "Dry/Wet");
    addKnob ("gain",   "Output");

    setResizable (true, true);
    setResizeLimits (720, 540, 1800, 1300);
    setSize (900, 660);
}

//==============================================================================
Orbit3DAudioProcessorEditor::Knob&
Orbit3DAudioProcessorEditor::addKnob (const juce::String& paramID, const juce::String& text)
{
    auto knob = std::make_unique<Knob>();

    knob->slider.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
    knob->slider.setTextBoxStyle (juce::Slider::TextBoxBelow, false, 62, 16);
    knob->slider.setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
    addAndMakeVisible (knob->slider);

    knob->label.setText (text, juce::dontSendNotification);
    knob->label.setFont (juce::FontOptions (11.0f));
    knob->label.setJustificationType (juce::Justification::centred);
    knob->label.setColour (juce::Label::textColourId, juce::Colour (0xff9aa8bf));
    addAndMakeVisible (knob->label);

    knob->attachment = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (
        processorRef.apvts, paramID, knob->slider);

    knobs.push_back (std::move (knob));
    return *knobs.back();
}

//==============================================================================
void Orbit3DAudioProcessorEditor::paint (juce::Graphics& g)
{
    g.fillAll (juce::Colour (0xff141922));

    auto panel = getLocalBounds().removeFromBottom (juce::jmax (210, getHeight() / 3)).toFloat();
    g.setColour (juce::Colour (0xff1b2230));
    g.fillRect (panel);
    g.setColour (juce::Colour (0xff2a3345));
    g.drawLine (panel.getX(), panel.getY(), panel.getRight(), panel.getY(), 1.0f);
}

void Orbit3DAudioProcessorEditor::resized()
{
    auto area = getLocalBounds();

    auto header = area.removeFromTop (30).reduced (10, 4);
    titleLabel.setBounds (header.removeFromLeft (90));
    hintLabel.setBounds (header);

    auto panel = area.removeFromBottom (juce::jmax (210, getHeight() / 3));
    scene.setBounds (area);

    panel.reduce (10, 8);

    auto topRow = panel.removeFromTop (26);
    modeBox.setBounds (topRow.removeFromLeft (150));
    topRow.removeFromLeft (12);
    limiterButton.setBounds (topRow.removeFromLeft (100));

    panel.removeFromTop (6);

    const int rowHeight = panel.getHeight() / 2;

    auto layoutRow = [this] (juce::Rectangle<int> row, int firstKnob, int numKnobs,
                             juce::Label* sectionLabel, int sectionWidth)
    {
        if (sectionLabel != nullptr)
            sectionLabel->setBounds (row.removeFromLeft (sectionWidth).reduced (0, row.getHeight() / 2 - 10));

        const int knobWidth = row.getWidth() / juce::jmax (1, numKnobs);

        for (int i = 0; i < numKnobs; ++i)
        {
            auto cell = row.removeFromLeft (knobWidth).reduced (4, 2);
            auto& knob = *knobs[(size_t) (firstKnob + i)];
            knob.label.setBounds (cell.removeFromTop (14));
            knob.slider.setBounds (cell);
        }
    };

    auto row1 = panel.removeFromTop (rowHeight);
    auto halfWidth = row1.getWidth() / 2;
    layoutRow (row1.removeFromLeft (halfWidth), 0, 3, &sourceALabel, 118);
    layoutRow (row1, 3, 3, &sourceBLabel, 118);

    auto row2 = panel;
    layoutRow (row2, 6, 6, &roomLabel, 118);
}
