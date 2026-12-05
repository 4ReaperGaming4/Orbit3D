#pragma once

#include "PluginProcessor.h"

//==============================================================================
// Milestone 1 uses JUCE's auto-generated control panel so we can verify the
// audio engine and FL Studio automation first. The OpenGL 3D room replaces
// this in Milestone 3.
//==============================================================================
class Orbit3DAudioProcessorEditor : public juce::AudioProcessorEditor
{
public:
    explicit Orbit3DAudioProcessorEditor (Orbit3DAudioProcessor&);
    ~Orbit3DAudioProcessorEditor() override = default;

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    Orbit3DAudioProcessor& processorRef;
    juce::GenericAudioProcessorEditor generic;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (Orbit3DAudioProcessorEditor)
};
