#include "PluginEditor.h"

Orbit3DAudioProcessorEditor::Orbit3DAudioProcessorEditor (Orbit3DAudioProcessor& p)
    : AudioProcessorEditor (&p), processorRef (p), generic (p)
{
    addAndMakeVisible (generic);
    setResizable (true, true);
    setSize (420, 560);
}

void Orbit3DAudioProcessorEditor::paint (juce::Graphics& g)
{
    g.fillAll (getLookAndFeel().findColour (juce::ResizableWindow::backgroundColourId));
}

void Orbit3DAudioProcessorEditor::resized()
{
    generic.setBounds (getLocalBounds());
}
