#pragma once

#include <juce_core/juce_core.h>
#include <cmath>

namespace apb::dsp
{
    /**
        Zustandsvariablen-Filter (TPT / Simper). Liefert Tief-, Band- und Hochpass gleichzeitig.
        Leichtgewichtig (kein Speicher ausser 2 Zustaenden) - ideal fuer viele Stimmen.
    */
    struct Svf
    {
        float g = 0.0f, k = 1.0f, a1 = 0.0f, a2 = 0.0f, a3 = 0.0f, ic1 = 0.0f, ic2 = 0.0f;
        float lp = 0.0f, bp = 0.0f, hp = 0.0f;

        /** fc in Hz, q > 0 (0.707 = neutral), sr = Samplerate. */
        void set (float fc, float q, float sr) noexcept
        {
            g = std::tan (juce::MathConstants<float>::pi * juce::jlimit (10.0f, sr * 0.45f, fc) / sr);
            k = 1.0f / juce::jmax (0.05f, q);
            a1 = 1.0f / (1.0f + g * (g + k));
            a2 = g * a1;
            a3 = g * a2;
        }

        void process (float x) noexcept
        {
            const auto v3 = x - ic2;
            const auto v1 = a1 * ic1 + a2 * v3;
            const auto v2 = ic2 + a2 * ic1 + a3 * v3;
            ic1 = 2.0f * v1 - ic1;
            ic2 = 2.0f * v2 - ic2;
            lp = v2; bp = v1; hp = x - k * v1 - v2;
        }

        float notch() const noexcept { return lp + hp; }
        void reset() noexcept        { ic1 = ic2 = lp = bp = hp = 0.0f; }
    };

    /** Einpoliger Tief-/Hochpass (6 dB/Okt). */
    struct OnePole
    {
        float a = 0.5f, z = 0.0f;
        void set (float fc, float sr) noexcept { a = 1.0f - std::exp (-juce::MathConstants<float>::twoPi * fc / sr); }
        float lowpass (float x) noexcept       { z += a * (x - z); return z; }
        float highpass (float x) noexcept      { z += a * (x - z); return x - z; }
        void reset() noexcept                  { z = 0.0f; }
    };
}
