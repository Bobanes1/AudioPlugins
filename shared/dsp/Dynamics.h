#pragma once

#include <juce_core/juce_core.h>
#include <cmath>

namespace apb::dsp
{
    inline float gainToDb (float g) noexcept { return 20.0f * std::log10 (juce::jmax (g, 1.0e-6f)); }
    inline float dbToGain (float db) noexcept { return std::pow (10.0f, db * 0.05f); }

    /** Zeitkonstante (ms) -> Koeffizient fuer einpolige Glaettung. */
    inline float timeCoeff (float ms, double sr) noexcept
    {
        return ms <= 0.0f ? 0.0f : (float) std::exp (-1.0 / (0.001 * ms * sr));
    }

    /** Huellkurven-Folger mit getrenntem Attack/Release (Peak oder RMS), Ausgabe linear. */
    struct EnvelopeFollower
    {
        float attack = 0.0f, release = 0.0f, env = 0.0f;
        bool rms = false;

        void set (float attackMs, float releaseMs, double sr) noexcept
        {
            attack = timeCoeff (attackMs, sr);
            release = timeCoeff (releaseMs, sr);
        }

        float process (float x) noexcept
        {
            const auto in = rms ? x * x : std::abs (x);
            const auto c = in > env ? attack : release;
            env = in + c * (env - in);
            return rms ? std::sqrt (env) : env;
        }

        void reset() noexcept { env = 0.0f; }
    };

    /**
        Statische Kompressor-Kennlinie im dB-Bereich mit Soft-Knee.
        Liefert die Pegelreduktion in dB (>= 0) fuer einen Eingangspegel in dB.
    */
    inline float compressorGainReduction (float inDb, float thresholdDb, float ratio, float kneeDb) noexcept
    {
        const auto over = inDb - thresholdDb;
        const auto slope = 1.0f - 1.0f / juce::jmax (1.0f, ratio);

        if (kneeDb > 0.0f && std::abs (over) <= kneeDb * 0.5f)
        {
            const auto x = over + kneeDb * 0.5f;
            return slope * x * x / (2.0f * kneeDb);
        }
        return over > 0.0f ? slope * over : 0.0f;
    }
}
