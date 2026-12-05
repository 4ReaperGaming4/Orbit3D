#pragma once

#include "PluginProcessor.h"
#include "Scene3D.h"
#include <memory>
#include <vector>

//==============================================================================
// Milestone 3: OpenGL 3D room on top, full control strip underneath.
//==============================================================================
class Orbit3DAudioProcessorEditor : public juce::AudioProcessorEditor
{
public:
    explicit Orbit3DAudioProcessorEditor (Orbit3DAudioProcessor&);
    ~Orbit3DAudioProcessorEditor() override = default;

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    struct Knob
    {
        juce::Slider slider;
        juce::Label  label;
        std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> attachment;
    };

    Knob& addKnob (const juce::String& paramID, const juce::String& text);

    Orbit3DAudioProcessor& processorRef;

    Scene3D scene;

    juce::Label titleLabel, hintLabel, sourceALabel, sourceBLabel, roomLabel;
    juce::ComboBox modeBox;
    juce::ToggleButton limiterButton { "Limiter" };

    std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> modeAttachment;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> limiterAttachment;

    std::vector<std::unique_ptr<Knob>> knobs;   // 0-2 source A, 3-5 source B, 6-11 room/output

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (Orbit3DAudioProcessorEditor)
};
