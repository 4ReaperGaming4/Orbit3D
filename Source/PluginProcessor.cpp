#include "PluginProcessor.h"
#include "PluginEditor.h"

namespace
{
    constexpr float kHeadRadius = 0.0875f;   // metres
    constexpr float kSpeedSound = 343.0f;    // m/s
    constexpr float kRefDistance = 1.0f;     // metres (unity gain reference)
    constexpr float kMaxITDms   = 0.0012f;   // max interaural delay to allocate
}

//==============================================================================
Orbit3DAudioProcessor::Orbit3DAudioProcessor()
    : AudioProcessor (BusesProperties()
          .withInput  ("Input",  juce::AudioChannelSet::stereo(), true)
          .withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, "PARAMS", createLayout())
{
}

//==============================================================================
juce::AudioProcessorValueTreeState::ParameterLayout
Orbit3DAudioProcessor::createLayout()
{
    using P    = juce::AudioParameterFloat;
    using Rng  = juce::NormalisableRange<float>;
    std::vector<std::unique_ptr<juce::RangedAudioParameter>> p;

    p.push_back (std::make_unique<juce::AudioParameterChoice>(
        juce::ParameterID { "mode", 1 }, "Mode",
        juce::StringArray { "HRTF Only", "Room Only", "HRTF + Room" }, 2));

    auto addSource = [&p] (const juce::String& id, const juce::String& name)
    {
        p.push_back (std::make_unique<P>(
            juce::ParameterID { "az" + id, 1 }, name + " Azimuth",
            Rng { -180.0f, 180.0f, 0.1f }, 0.0f));
        p.push_back (std::make_unique<P>(
            juce::ParameterID { "el" + id, 1 }, name + " Elevation",
            Rng { -40.0f, 90.0f, 0.1f }, 0.0f));
        p.push_back (std::make_unique<P>(
            juce::ParameterID { "dist" + id, 1 }, name + " Distance",
            Rng { 0.2f, 10.0f, 0.01f, 0.4f }, 1.0f));
    };
    addSource ("A", "Source A");
    addSource ("B", "Source B");

    p.push_back (std::make_unique<P>(juce::ParameterID { "er",   1 }, "Early Reflections", Rng { 0.0f, 100.0f, 0.1f }, 25.0f));
    p.push_back (std::make_unique<P>(juce::ParameterID { "room", 1 }, "Room Amount",       Rng { 0.0f, 100.0f, 0.1f }, 30.0f));
    p.push_back (std::make_unique<P>(juce::ParameterID { "size", 1 }, "Room Size",         Rng { 0.0f, 100.0f, 0.1f }, 50.0f));
    p.push_back (std::make_unique<P>(juce::ParameterID { "damp", 1 }, "Damping",           Rng { 0.0f, 100.0f, 0.1f }, 50.0f));
    p.push_back (std::make_unique<P>(juce::ParameterID { "drywet", 1 }, "Dry/Wet",         Rng { 0.0f, 100.0f, 0.1f }, 100.0f));
    p.push_back (std::make_unique<P>(juce::ParameterID { "gain", 1 }, "Output Gain",       Rng { -24.0f, 12.0f, 0.1f }, 0.0f));

    p.push_back (std::make_unique<juce::AudioParameterBool>(
        juce::ParameterID { "limiter", 1 }, "Limiter", true));

    return { p.begin(), p.end() };
}

//==============================================================================
void Orbit3DAudioProcessor::Voice::prepare (double sampleRate, int maxDelaySamples)
{
    juce::dsp::ProcessSpec spec;
    spec.sampleRate       = sampleRate;
    spec.maximumBlockSize = 512;
    spec.numChannels      = 1;

    delayL.setMaximumDelayInSamples (maxDelaySamples);
    delayR.setMaximumDelayInSamples (maxDelaySamples);
    delayL.prepare (spec);
    delayR.prepare (spec);
    delayL.reset();
    delayR.reset();
    lpStateL = lpStateR = 0.0f;

    const double ramp = 0.02; // 20 ms smoothing
    sDelayL.reset (sampleRate, ramp);
    sDelayR.reset (sampleRate, ramp);
    sGainL .reset (sampleRate, ramp);
    sGainR .reset (sampleRate, ramp);
    sCutL  .reset (sampleRate, ramp);
    sCutR  .reset (sampleRate, ramp);
}

void Orbit3DAudioProcessor::Voice::setPosition (float azDeg, float elDeg,
                                                float distance, double sampleRate)
{
    juce::ignoreUnused (elDeg); // elevation shaping comes with real HRTFs (M2)

    const float azRad = juce::degreesToRadians (azDeg);
    const float absAz = std::abs (azRad);

    // Woodworth interaural time difference (seconds) -> samples.
    const float itdSec = (kHeadRadius / kSpeedSound) * (absAz + std::sin (absAz));
    const float itdSamples = itdSec * (float) sampleRate;

    // Positive azimuth = source to the LEFT -> right ear is the far ear.
    const bool sourceOnLeft = azDeg >= 0.0f;
    const float farDelay  = itdSamples;
    const float nearDelay = 0.0f;

    // Head-shadow attenuation and low-pass on the far ear.
    const float shadow = juce::jmap (std::abs (azDeg), 0.0f, 180.0f, 1.0f, 0.35f);
    const float farCutHz = juce::jmap (std::abs (azDeg), 0.0f, 180.0f, 20000.0f, 2500.0f);

    auto cutToCoeff = [sampleRate] (float hz)
    {
        hz = juce::jlimit (200.0f, 20000.0f, hz);
        return 1.0f - std::exp (-2.0f * juce::MathConstants<float>::pi
                                * hz / (float) sampleRate);
    };

    // Distance: inverse-distance gain + gentle air low-pass.
    const float distGain = juce::jlimit (0.0f, 1.0f, kRefDistance / juce::jmax (0.2f, distance));
    const float airCutHz = juce::jmap (juce::jlimit (0.2f, 10.0f, distance),
                                       0.2f, 10.0f, 20000.0f, 4000.0f);
    const float airCoeff = cutToCoeff (airCutHz);

    if (sourceOnLeft)
    {
        sDelayL.setTargetValue (nearDelay);
        sDelayR.setTargetValue (farDelay);
        sGainL .setTargetValue (distGain);
        sGainR .setTargetValue (distGain * shadow);
        sCutL  .setTargetValue (airCoeff);
        sCutR  .setTargetValue (juce::jmin (airCoeff, cutToCoeff (farCutHz)));
    }
    else
    {
        sDelayL.setTargetValue (farDelay);
        sDelayR.setTargetValue (nearDelay);
        sGainL .setTargetValue (distGain * shadow);
        sGainR .setTargetValue (distGain);
        sCutL  .setTargetValue (juce::jmin (airCoeff, cutToCoeff (farCutHz)));
        sCutR  .setTargetValue (airCoeff);
    }
}

void Orbit3DAudioProcessor::Voice::process (float monoIn, float& outL, float& outR)
{
    const float dL = sDelayL.getNextValue();
    const float dR = sDelayR.getNextValue();

    delayL.pushSample (0, monoIn);
    delayR.pushSample (0, monoIn);
    float l = delayL.popSample (0, dL, true);
    float r = delayR.popSample (0, dR, true);

    const float aL = sCutL.getNextValue();
    const float aR = sCutR.getNextValue();
    lpStateL += aL * (l - lpStateL);
    lpStateR += aR * (r - lpStateR);

    outL += lpStateL * sGainL.getNextValue();
    outR += lpStateR * sGainR.getNextValue();
}

//==============================================================================
void Orbit3DAudioProcessor::prepareToPlay (double sampleRate, int samplesPerBlock)
{
    currentSampleRate = sampleRate;

    const int maxDelay = (int) std::ceil (kMaxITDms * sampleRate) + 8;
    for (auto& v : voices)
        v.prepare (sampleRate, maxDelay);

    room.setSampleRate (sampleRate);
    room.reset();

    directBuffer.setSize (2, samplesPerBlock);
    roomBuffer.setSize   (2, samplesPerBlock);

    outGain.reset (sampleRate, 0.02);
    dryWet .reset (sampleRate, 0.02);

    // We report ZERO latency: ITD/room delays are part of the effect, not
    // host-compensated latency.
    setLatencySamples (0);
}

bool Orbit3DAudioProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    return layouts.getMainInputChannelSet()  == juce::AudioChannelSet::stereo()
        && layouts.getMainOutputChannelSet() == juce::AudioChannelSet::stereo();
}

//==============================================================================
void Orbit3DAudioProcessor::processBlock (juce::AudioBuffer<float>& buffer,
                                          juce::MidiBuffer&)
{
    juce::ScopedNoDenormals noDenormals;
    const int numSamples = buffer.getNumSamples();

    const int mode = (int) apvts.getRawParameterValue ("mode")->load();

    // Update source positions once per block.
    voices[0].setPosition (apvts.getRawParameterValue ("azA")->load(),
                           apvts.getRawParameterValue ("elA")->load(),
                           apvts.getRawParameterValue ("distA")->load(),
                           currentSampleRate);
    voices[1].setPosition (apvts.getRawParameterValue ("azB")->load(),
                           apvts.getRawParameterValue ("elB")->load(),
                           apvts.getRawParameterValue ("distB")->load(),
                           currentSampleRate);

    // Update room parameters.
    roomParams.roomSize  = apvts.getRawParameterValue ("size")->load() * 0.01f;
    roomParams.damping   = apvts.getRawParameterValue ("damp")->load() * 0.01f;
    roomParams.wetLevel  = 1.0f;   // we blend manually
    roomParams.dryLevel  = 0.0f;
    roomParams.width     = 1.0f;
    roomParams.freezeMode = 0.0f;
    room.setParameters (roomParams);

    const float erAmt   = apvts.getRawParameterValue ("er")->load()   * 0.01f;
    const float roomAmt = apvts.getRawParameterValue ("room")->load() * 0.01f;
    outGain.setTargetValue (juce::Decibels::decibelsToGain (
        apvts.getRawParameterValue ("gain")->load()));
    dryWet.setTargetValue (apvts.getRawParameterValue ("drywet")->load() * 0.01f);

    const bool limiterOn = apvts.getRawParameterValue ("limiter")->load() > 0.5f;

    directBuffer.setSize (2, numSamples, false, false, true);
    roomBuffer.setSize   (2, numSamples, false, false, true);

    auto* inL = buffer.getReadPointer (0);
    auto* inR = buffer.getReadPointer (1);

    auto* dirL = directBuffer.getWritePointer (0);
    auto* dirR = directBuffer.getWritePointer (1);
    auto* rmL  = roomBuffer.getWritePointer (0);
    auto* rmR  = roomBuffer.getWritePointer (1);

    // 1) Direct binaural path + mono room feed.
    for (int n = 0; n < numSamples; ++n)
    {
        const float a = inL[n];   // source A
        const float b = inR[n];   // source B

        float oL = 0.0f, oR = 0.0f;
        voices[0].process (a, oL, oR);
        voices[1].process (b, oL, oR);
        dirL[n] = oL;
        dirR[n] = oR;

        const float feed = 0.5f * (a + b) * (0.5f + erAmt);
        rmL[n] = feed;
        rmR[n] = feed;
    }

    // 2) Room reverb (stereo, 100% wet).
    room.processStereo (rmL, rmR, numSamples);

    // 3) Combine by mode, apply dry/wet, output gain and limiter.
    auto* outL = buffer.getWritePointer (0);
    auto* outR = buffer.getWritePointer (1);

    for (int n = 0; n < numSamples; ++n)
    {
        float wetL = 0.0f, wetR = 0.0f;

        switch (mode)
        {
            case 0: // HRTF Only
                wetL = dirL[n];
                wetR = dirR[n];
                break;
            case 1: // Room Only
                wetL = rmL[n] * roomAmt;
                wetR = rmR[n] * roomAmt;
                break;
            default: // HRTF + Room
                wetL = dirL[n] + rmL[n] * roomAmt;
                wetR = dirR[n] + rmR[n] * roomAmt;
                break;
        }

        const float mix = dryWet.getNextValue();
        const float g   = outGain.getNextValue();
        float yL = (inL[n] * (1.0f - mix) + wetL * mix) * g;
        float yR = (inR[n] * (1.0f - mix) + wetR * mix) * g;

        if (limiterOn)
        {
            yL = juce::jlimit (-1.0f, 1.0f, yL);
            yR = juce::jlimit (-1.0f, 1.0f, yR);
        }

        outL[n] = yL;
        outR[n] = yR;
    }
}

//==============================================================================
juce::AudioProcessorEditor* Orbit3DAudioProcessor::createEditor()
{
    return new Orbit3DAudioProcessorEditor (*this);
}

void Orbit3DAudioProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    if (auto state = apvts.copyState(); state.isValid())
        if (auto xml = state.createXml())
            copyXmlToBinary (*xml, destData);
}

void Orbit3DAudioProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    if (auto xml = getXmlFromBinary (data, sizeInBytes))
        if (xml->hasTagName (apvts.state.getType()))
            apvts.replaceState (juce::ValueTree::fromXml (*xml));
}

//==============================================================================
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new Orbit3DAudioProcessor();
}
