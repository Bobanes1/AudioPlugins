#pragma once

#include <juce_core/juce_core.h>
#include <array>
#include <cmath>
#include <vector>

namespace apb::dsp
{
    /**
        Bandbegrenzte Wavetables zum Morphen: Saw -> Square -> Formant ("Ah") -> Glas.
        Jede Form liegt in Mipmaps vor (pro Oktave halbe Obertonzahl), damit hohe Noten nicht aliasen.
        Die Tabellen werden einmal additiv berechnet und von allen Instanzen geteilt.
    */
    class WavetableBank
    {
    public:
        static constexpr int tableSize = 2048, numLevels = 10, numFrames = 4;

        static const WavetableBank& get()
        {
            static const WavetableBank bank; // thread-sicher initialisiert (C++11 "magic static")
            return bank;
        }

        /** phase 0..1, position 0..(numFrames-1) (Morph), inc = Phasenschritt pro Sample. */
        float lookup (float phase, float position, float inc) const noexcept
        {
            // Mipmap-Stufe: hoechster Oberton (1024 >> level) muss unter ~0.45 * Samplerate bleiben
            int level = 0;
            const auto maxHarm = 0.45f / juce::jmax (1.0e-6f, inc);
            while (level < numLevels - 1 && (float) (1024 >> level) > maxHarm)
                ++level;

            position = juce::jlimit (0.0f, (float) (numFrames - 1), position);
            const int f0 = juce::jmin ((int) position, numFrames - 2);
            const auto frac = position - (float) f0;

            const auto p = phase * (float) tableSize;
            const int i0 = (int) p & (tableSize - 1);
            const int i1 = (i0 + 1) & (tableSize - 1);
            const auto t = p - std::floor (p);

            const auto& a = tables[(size_t) (f0 * numLevels + level)];
            const auto& b = tables[(size_t) ((f0 + 1) * numLevels + level)];
            const auto va = a[(size_t) i0] + t * (a[(size_t) i1] - a[(size_t) i0]);
            const auto vb = b[(size_t) i0] + t * (b[(size_t) i1] - b[(size_t) i0]);
            return va + frac * (vb - va);
        }

    private:
        WavetableBank()
        {
            std::vector<float> sine ((size_t) tableSize);
            for (int i = 0; i < tableSize; ++i)
                sine[(size_t) i] = std::sin (juce::MathConstants<float>::twoPi * (float) i / (float) tableSize);

            tables.resize ((size_t) (numFrames * numLevels));
            for (int f = 0; f < numFrames; ++f)
            {
                for (int l = 0; l < numLevels; ++l)
                    build (tables[(size_t) (f * numLevels + l)], sine, f, 1024 >> l);

                // alle Stufen einer Form mit demselben Faktor normieren (keine Pegelspruenge zwischen Oktaven)
                float peak = 1.0e-6f;
                for (auto v : tables[(size_t) (f * numLevels)]) peak = juce::jmax (peak, std::abs (v));
                for (int l = 0; l < numLevels; ++l)
                    for (auto& v : tables[(size_t) (f * numLevels + l)]) v /= peak;
            }
        }

        /** Amplitude des Obertons h (1-basiert) fuer Form f. */
        static float harmonic (int f, int h)
        {
            const auto fh = (float) h;
            switch (f)
            {
                case 0:  return 1.0f / fh;                                  // Saw
                case 1:  return (h % 2 == 1) ? 1.0f / fh : 0.0f;            // Square
                case 2:                                                     // Formant "Ah" (~800/1200 Hz bei C3)
                {
                    const auto f1 = std::exp (-0.5f * std::pow ((fh - 6.0f) / 1.6f, 2.0f));
                    const auto f2 = 0.6f * std::exp (-0.5f * std::pow ((fh - 9.5f) / 1.8f, 2.0f));
                    const auto f3 = 0.25f * std::exp (-0.5f * std::pow ((fh - 20.0f) / 3.0f, 2.0f));
                    return (h == 1 ? 0.6f : 0.0f) + (f1 + f2 + f3) / std::sqrt (fh);
                }
                default:                                                    // Glas: wenige, glockige Teiltoene
                {
                    static constexpr int partials[] = { 1, 2, 4, 5, 8, 11, 16 };
                    static constexpr float amps[]   = { 1.0f, 0.5f, 0.45f, 0.25f, 0.3f, 0.15f, 0.12f };
                    for (int i = 0; i < 7; ++i)
                        if (partials[i] == h) return amps[i];
                    return 0.0f;
                }
            }
        }

        static void build (std::vector<float>& t, const std::vector<float>& sine, int frame, int maxHarm)
        {
            t.assign ((size_t) tableSize, 0.0f);
            for (int h = 1; h <= maxHarm; ++h)
            {
                const auto a = harmonic (frame, h);
                if (a < 1.0e-5f) continue;
                for (int i = 0; i < tableSize; ++i)
                    t[(size_t) i] += a * sine[(size_t) ((h * i) & (tableSize - 1))];
            }
        }

        std::vector<std::vector<float>> tables;
    };
}
