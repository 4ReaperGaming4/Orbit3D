#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_audio_utils/juce_audio_utils.h>
#include <juce_dsp/juce_dsp.h>
#include <array>

#include "HRTFDatabase.h"
#include "SpatialDSP.h"

//==============================================================================
// Orbit3D - two-source binaural spatial processor.
// Milestone 2: real MIT KEMAR HRTF convolution + separate early reflections and
// late room. Zero reported latency. OpenGL GUI arrives in Milestone 3.
//==============================================================================
class Orbit3DAudioProcessor : public juce::AudioProcessor
{
public:
    Orbit3DAudioProcessor();
    ~Orbit3DAudioProcessor() override = default;

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return "Orbit3D"; }
    bool acceptsMidi() const override  { return false; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 3.0; }

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock& destData) override;
    void setStateInformation (const void* data, int sizeInBytes) override;

    juce::AudioProcessorValueTreeState apvts;

private:
    static juce::AudioProcessorValueTreeState::ParameterLayout createLayout();

    HRTFDatabase hrtfDb;
    std::array<BinauralVoice, 2> voices;   // 0 = source A (L in), 1 = source B (R in)
    EarlyReflections earlyRefl;
    juce::Reverb room;
    juce::Reverb::Parameters roomParams;

    juce::AudioBuffer<float> directBuffer;  // binaural direct path
    juce::AudioBuffer<float> erBuffer;      // early reflections
    juce::AudioBuffer<float> roomBuffer;    // late room (Freeverb)

    juce::SmoothedValue<float> outGain, dryWet;
    double currentSampleRate = 44100.0;
    float  rampSamples = 660.0f;            // ~15 ms HRTF crossfade

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (Orbit3DAudioProcessor)
};
