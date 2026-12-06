#pragma once

#include <juce_core/juce_core.h>
#include <cmath>

namespace apb::dsp
{
    /** PolyBLEP-Korrektur gegen Aliasing an Sprungstellen. t = Phase 0..1, dt = Phasenschritt. */
    inline float polyBlep (float t, float dt) noexcept
    {
        if (t < dt)        { t /= dt; return t + t - t * t - 1.0f; }
        if (t > 1.0f - dt) { t = (t - 1.0f) / dt; return t * t + t + t + 1.0f; }
        return 0.0f;
    }

    /** Bandbegrenzter Oszillator: Saw, Square, Triangle, Sine. */
    struct Oscillator
    {
        enum Wave { saw = 0, square = 1, triangle = 2, sine = 3 };

        float phase = 0.0f, triState = 0.0f;

        void reset (float startPhase = 0.0f) noexcept { phase = startPhase; triState = 0.0f; }

        float next (int wave, float inc) noexcept
        {
            float y = 0.0f;
            switch (wave)
            {
                case saw:
                    y = 2.0f * phase - 1.0f - polyBlep (phase, inc);
                    break;
                case square:
                case triangle:
                {
                    y = phase < 0.5f ? 1.0f : -1.0f;
                    y += polyBlep (phase, inc);
                    y -= polyBlep (std::fmod (phase + 0.5f, 1.0f), inc);
                    if (wave == triangle)
                    {
                        triState = inc * 4.0f * y + (1.0f - inc * 0.5f) * triState;
                        y = triState;
                    }
                    break;
                }
                default:
                    y = std::sin (phase * juce::MathConstants<float>::twoPi);
                    break;
            }

            phase += inc;
            if (phase >= 1.0f) phase -= 1.0f;
            return y;
        }
    };

    /** Schneller weisser Rauschgenerator (xorshift), -1..1. */
    struct Noise
    {
        juce::uint32 state = 0x12345678u;
        void seed (juce::uint32 s) noexcept { state = s | 1u; }
        float next() noexcept
        {
            state ^= state << 13; state ^= state >> 17; state ^= state << 5;
            return (float) state * (2.0f / 4294967295.0f) - 1.0f;
        }
    };
}
