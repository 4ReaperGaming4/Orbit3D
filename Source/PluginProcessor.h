#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_audio_utils/juce_audio_utils.h>
#include <juce_dsp/juce_dsp.h>
#include <array>

//==============================================================================
// Orbit3D - two-source binaural spatial processor.
// Milestone 1: stage-1 binaural panner (ITD + head-shadow ILD + distance),
// plus a Freeverb-based room. Real KEMAR HRTF convolution arrives in M2.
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

    // Public so the editor can build itself from the same layout.
    juce::AudioProcessorValueTreeState apvts;

private:
    //==========================================================================
    // One binaural voice. A voice takes a mono input and produces a stereo
    // (left-ear / right-ear) contribution for a single position.
    struct Voice
    {
        juce::dsp::DelayLine<float, juce::dsp::DelayLineInterpolationTypes::Linear>
            delayL { 256 }, delayR { 256 };

        // Head-shadow one-pole low-pass state (one per ear).
        float lpStateL = 0.0f, lpStateR = 0.0f;

        // Smoothed derived values (avoid zipper noise while sources move).
        juce::SmoothedValue<float> sDelayL, sDelayR;   // samples
        juce::SmoothedValue<float> sGainL,  sGainR;    // linear
        juce::SmoothedValue<float> sCutL,   sCutR;     // one-pole coeff 0..1

        void prepare (double sampleRate, int maxDelaySamples);
        void setPosition (float azimuthDeg, float elevationDeg, float distance,
                          double sampleRate);
        void process (float monoIn, float& outL, float& outR);
    };

    static juce::AudioProcessorValueTreeState::ParameterLayout createLayout();

    std::array<Voice, 2> voices;        // 0 = source A (L in), 1 = source B (R in)
    juce::Reverb room;                  // stage-1 room (Freeverb)
    juce::Reverb::Parameters roomParams;

    juce::AudioBuffer<float> directBuffer;  // binaural direct path
    juce::AudioBuffer<float> roomBuffer;    // room feed / wet

    juce::SmoothedValue<float> outGain, dryWet;

    double currentSampleRate = 44100.0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (Orbit3DAudioProcessor)
};
