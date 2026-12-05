#pragma once

#include <juce_dsp/juce_dsp.h>
#include "HRTFDatabase.h"

//==============================================================================
// Time-domain 128-tap FIR convolver with a click-free equal-power crossfade
// between the current and the newly selected HRTF. Reports NO added latency:
// the filter's group delay is the spatial effect itself.
//==============================================================================
struct Convolver
{
    static constexpr int N = 128;

    float hist[N] = { 0.0f };
    int   pos = 0;

    const float* active  = nullptr;
    const float* pending = nullptr;
    float xfade = 1.0f;     // 0 = fully pending, 1 = fully active
    float xinc  = 0.0f;

    void reset()
    {
        for (auto& h : hist) h = 0.0f;
        pos = 0; active = pending = nullptr; xfade = 1.0f; xinc = 0.0f;
    }

    void setTarget (const float* coeffs, float rampSamples)
    {
        if (coeffs == nullptr) return;
        if (active == nullptr) { active = coeffs; pending = nullptr; xfade = 1.0f; return; }
        if (coeffs == active && pending == nullptr) return;
        if (coeffs == pending) return;

        pending = coeffs;
        xfade = 0.0f;
        xinc  = 1.0f / juce::jmax (1.0f, rampSamples);
    }

    float process (float x)
    {
        hist[pos] = x;

        float ya = 0.0f, yp = 0.0f;
        int p = pos;

        if (pending != nullptr)
        {
            for (int i = 0; i < N; ++i)
            {
                const float s = hist[p];
                ya += s * active[i];
                yp += s * pending[i];
                if (--p < 0) p = N - 1;
            }
            const float g = xfade;
            const float out = ya * (1.0f - g) + yp * g;

            xfade += xinc;
            if (xfade >= 1.0f) { active = pending; pending = nullptr; xfade = 1.0f; }

            if (++pos >= N) pos = 0;
            return out;
        }

        if (active == nullptr) { if (++pos >= N) pos = 0; return 0.0f; }

        for (int i = 0; i < N; ++i)
        {
            ya += hist[p] * active[i];
            if (--p < 0) p = N - 1;
        }
        if (++pos >= N) pos = 0;
        return ya;
    }
};

//==============================================================================
// One binaural source: distance shaping (inverse-distance gain + air low-pass)
// feeding two HRTF convolvers (one per ear).
//==============================================================================
struct BinauralVoice
{
    Convolver earL, earR;
    float airState = 0.0f;
    juce::SmoothedValue<float> sGain, sAir;
    double sr = 44100.0;

    void prepare (double sampleRate)
    {
        sr = sampleRate;
        earL.reset(); earR.reset();
        airState = 0.0f;
        sGain.reset (sampleRate, 0.02);
        sAir .reset (sampleRate, 0.02);
    }

    void setPosition (const HRTFDatabase& db, float azParam, float elevDeg,
                      float distance, float rampSamples)
    {
        const float* l = nullptr; const float* r = nullptr; int taps = 0;
        db.getFilters (azParam, elevDeg, l, r, taps);
        earL.setTarget (l, rampSamples);
        earR.setTarget (r, rampSamples);

        const float g = juce::jlimit (0.0f, 1.0f, 1.0f / juce::jmax (0.2f, distance));
        sGain.setTargetValue (g);

        const float airHz = juce::jmap (juce::jlimit (0.2f, 10.0f, distance),
                                        0.2f, 10.0f, 20000.0f, 4000.0f);
        const float coeff = 1.0f - std::exp (-2.0f * juce::MathConstants<float>::pi
                                             * juce::jlimit (200.0f, 20000.0f, airHz)
                                             / (float) sr);
        sAir.setTargetValue (coeff);
    }

    void process (float monoIn, float& outL, float& outR)
    {
        const float g = sGain.getNextValue();
        const float a = sAir.getNextValue();
        airState += a * (monoIn - airState);
        const float x = airState * g;
        outL += earL.process (x);
        outR += earR.process (x);
    }
};

//==============================================================================
// Simple stereo early-reflection network: a fixed pattern of delayed, decaying
// taps, separate from the late (Freeverb) room. Driven by the "Early
// Reflections" amount so ER and late room are independent controls.
//==============================================================================
struct EarlyReflections
{
    struct Tap { int delaySamples; float gain; int ear; }; // ear 0 = L, 1 = R

    juce::AudioBuffer<float> line;  // mono delay line
    int writePos = 0, len = 0;
    double sr = 44100.0;
    std::vector<Tap> taps;

    void prepare (double sampleRate)
    {
        sr = sampleRate;
        len = (int) (0.1 * sr) + 4;
        line.setSize (1, len);
        line.clear();
        writePos = 0;

        const float ms[6] = { 6.3f, 10.1f, 14.7f, 19.3f, 24.1f, 29.0f };
        const float gn[6] = { 0.80f, -0.63f, 0.52f, -0.42f, 0.33f, -0.26f };
        const int   ea[6] = { 0, 1, 1, 0, 0, 1 };

        taps.clear();
        for (int i = 0; i < 6; ++i)
            taps.push_back ({ (int) (ms[i] * 0.001f * sr), gn[i], ea[i] });
    }

    void process (float monoIn, float amount, float& outL, float& outR)
    {
        line.setSample (0, writePos, monoIn);

        float l = 0.0f, r = 0.0f;
        for (auto& t : taps)
        {
            int rp = writePos - t.delaySamples;
            if (rp < 0) rp += len;
            const float s = line.getSample (0, rp) * t.gain;
            if (t.ear == 0) l += s; else r += s;
        }
        if (++writePos >= len) writePos = 0;

        outL += l * amount;
        outR += r * amount;
    }
};
