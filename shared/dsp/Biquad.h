#pragma once

#include <juce_core/juce_core.h>
#include <array>
#include <cmath>
#include <complex>

namespace apb::dsp
{
    /**
        Biquad-Filter nach dem RBJ-Kochbuch (Direktform II transponiert), ohne Allokation.
        Koeffizienten koennen jederzeit (z.B. pro Block) neu berechnet werden.
        Bis zu 2 Kanaele mit eigenem Zustand.
    */
    struct Biquad
    {
        enum class Type { bell, lowShelf, highShelf, lowpass, highpass };

        float b0 = 1.0f, b1 = 0.0f, b2 = 0.0f, a1 = 0.0f, a2 = 0.0f;
        std::array<float, 2> z1 {}, z2 {};

        void reset() noexcept { z1 = {}; z2 = {}; }

        /** gainDb nur fuer bell/shelf; q: Guete (shelf: 0.707 = normale Flanke). */
        void set (Type type, double sr, double freq, double q, double gainDb = 0.0) noexcept
        {
            freq = juce::jlimit (10.0, sr * 0.49, freq);
            q = juce::jmax (0.05, q);
            const auto A = std::pow (10.0, gainDb / 40.0);
            const auto w0 = juce::MathConstants<double>::twoPi * freq / sr;
            const auto cw = std::cos (w0), sw = std::sin (w0);
            const auto alpha = sw / (2.0 * q);

            double nb0 = 1, nb1 = 0, nb2 = 0, na0 = 1, na1 = 0, na2 = 0;
            switch (type)
            {
                case Type::bell:
                    nb0 = 1 + alpha * A; nb1 = -2 * cw; nb2 = 1 - alpha * A;
                    na0 = 1 + alpha / A; na1 = -2 * cw; na2 = 1 - alpha / A;
                    break;
                case Type::lowShelf:
                {
                    const auto s = 2 * std::sqrt (A) * alpha;
                    nb0 = A * ((A + 1) - (A - 1) * cw + s);
                    nb1 = 2 * A * ((A - 1) - (A + 1) * cw);
                    nb2 = A * ((A + 1) - (A - 1) * cw - s);
                    na0 = (A + 1) + (A - 1) * cw + s;
                    na1 = -2 * ((A - 1) + (A + 1) * cw);
                    na2 = (A + 1) + (A - 1) * cw - s;
                    break;
                }
                case Type::highShelf:
                {
                    const auto s = 2 * std::sqrt (A) * alpha;
                    nb0 = A * ((A + 1) + (A - 1) * cw + s);
                    nb1 = -2 * A * ((A - 1) + (A + 1) * cw);
                    nb2 = A * ((A + 1) + (A - 1) * cw - s);
                    na0 = (A + 1) - (A - 1) * cw + s;
                    na1 = 2 * ((A - 1) - (A + 1) * cw);
                    na2 = (A + 1) - (A - 1) * cw - s;
                    break;
                }
                case Type::lowpass:
                    nb0 = (1 - cw) / 2; nb1 = 1 - cw; nb2 = (1 - cw) / 2;
                    na0 = 1 + alpha; na1 = -2 * cw; na2 = 1 - alpha;
                    break;
                case Type::highpass:
                    nb0 = (1 + cw) / 2; nb1 = -(1 + cw); nb2 = (1 + cw) / 2;
                    na0 = 1 + alpha; na1 = -2 * cw; na2 = 1 - alpha;
                    break;
            }
            b0 = (float) (nb0 / na0); b1 = (float) (nb1 / na0); b2 = (float) (nb2 / na0);
            a1 = (float) (na1 / na0); a2 = (float) (na2 / na0);
        }

        float process (float x, int ch) noexcept
        {
            auto& s1 = z1[(size_t) ch];
            auto& s2 = z2[(size_t) ch];
            const auto y = b0 * x + s1;
            s1 = b1 * x - a1 * y + s2;
            s2 = b2 * x - a2 * y;
            return y;
        }

        /** Betragsfrequenzgang in dB bei hz (fuer Kurvenanzeigen). */
        float magnitudeDb (double hz, double sr) const noexcept
        {
            const auto w = juce::MathConstants<double>::twoPi * hz / sr;
            const std::complex<double> z1c = std::polar (1.0, -w), z2c = std::polar (1.0, -2.0 * w);
            const auto num = (double) b0 + (double) b1 * z1c + (double) b2 * z2c;
            const auto den = 1.0 + (double) a1 * z1c + (double) a2 * z2c;
            return (float) (20.0 * std::log10 (juce::jmax (1.0e-9, std::abs (num / den))));
        }
    };

    /**
        Butterworth-Hoch-/Tiefpass mit waehlbarer Steilheit: 12, 24 oder 48 dB/Oktave
        (Kaskade aus 1, 2 oder 4 Biquads mit den passenden Gueten).
    */
    struct ButterworthCut
    {
        std::array<Biquad, 4> stages;
        int numStages = 1;

        void reset() noexcept { for (auto& s : stages) s.reset(); }

        /** slopeIndex: 0 = 12 dB, 1 = 24 dB, 2 = 48 dB/Okt. */
        void set (bool highpass, double sr, double freq, int slopeIndex) noexcept
        {
            const int order = 2 << juce::jlimit (0, 2, slopeIndex); // 2, 4, 8
            const int n = order / 2;
            if (n != numStages)
                reset();
            numStages = n;
            for (int k = 0; k < n; ++k)
            {
                const auto q = 1.0 / (2.0 * std::sin (juce::MathConstants<double>::pi * (2.0 * k + 1.0) / (2.0 * order)));
                stages[(size_t) k].set (highpass ? Biquad::Type::highpass : Biquad::Type::lowpass, sr, freq, q);
            }
        }

        float process (float x, int ch) noexcept
        {
            for (int k = 0; k < numStages; ++k)
                x = stages[(size_t) k].process (x, ch);
            return x;
        }

        float magnitudeDb (double hz, double sr) const noexcept
        {
            float db = 0.0f;
            for (int k = 0; k < numStages; ++k)
                db += stages[(size_t) k].magnitudeDb (hz, sr);
            return db;
        }
    };
}
