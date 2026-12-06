#pragma once

#include <juce_audio_basics/juce_audio_basics.h>
#include <array>
#include <cmath>
#include <vector>

namespace apb::dsp
{
    /** Ringpuffer mit ganzzahligem und fraktionalem (linear interpoliertem) Lesen. */
    class DelayLine
    {
    public:
        void prepare (int maxDelaySamples)
        {
            int size = 1;
            while (size < maxDelaySamples + 4)
                size <<= 1;
            buffer.assign ((size_t) size, 0.0f);
            mask = size - 1;
            writePos = 0;
        }

        void clear()                    { std::fill (buffer.begin(), buffer.end(), 0.0f); }
        void push (float x) noexcept    { buffer[(size_t) writePos] = x; writePos = (writePos + 1) & mask; }
        int maxDelay() const noexcept   { return mask - 2; }

        /** Liest das Sample von vor d Samples (d >= 1). */
        float read (int d) const noexcept { return buffer[(size_t) ((writePos - d) & mask)]; }

        float readFrac (float d) const noexcept
        {
            d = juce::jlimit (1.0f, (float) maxDelay(), d);
            const auto i = (int) d;
            const auto frac = d - (float) i;
            const auto a = read (i);
            const auto b = read (i + 1);
            return a + frac * (b - a);
        }

    private:
        std::vector<float> buffer { 0.0f, 0.0f };
        int mask = 1, writePos = 0;
    };

    /** Schroeder-Allpass (Diffusor). */
    class Allpass
    {
    public:
        void prepare (int delaySamples) { len = juce::jmax (1, delaySamples); line.prepare (len + 1); }
        void clear()                    { line.clear(); }

        float process (float x, float g) noexcept
        {
            const auto v = line.read (len);
            const auto w = x + g * v;
            line.push (w);
            return v - g * w;
        }

    private:
        DelayLine line;
        int len = 1;
    };

    /**
        Stereo-Hall mit 8-fachem Feedback-Delay-Netzwerk (Hadamard-Matrix),
        Eingangs-Diffusion, modulierten Delays, Daempfung und Low-Cut.
        Liefert nur das Hallsignal (100 % wet).
    */
    class FdnReverb
    {
    public:
        static constexpr int N = 8;

        struct Params
        {
            float size = 0.5f;           // 0..1
            float sizeMultiplier = 1.0f; // Modus (Room < Hall < Cloud)
            float decaySeconds = 2.0f;   // RT60
            float dampingHz = 8000.0f;   // Hoehen-Daempfung im Netz
            float lowCutHz = 80.0f;      // Hochpass am Ausgang
            float diffusion = 0.7f;      // 0..1  Eingangs-Diffusion
            float density = 0.5f;        // 0..1  Diffusion im Netz
            float modDepth = 0.3f;       // 0..1
            float modRate = 0.5f;        // Hz
            float width = 1.0f;          // 0..1  Stereobreite
        };

        void prepare (double newSampleRate)
        {
            sampleRate = newSampleRate;
            const auto maxDelay = (int) std::ceil (0.75 * sampleRate);
            for (auto& l : lines)
                l.prepare (maxDelay);

            static constexpr float apMs[N] = { 4.1f, 4.7f, 5.3f, 5.9f, 6.7f, 7.3f, 7.9f, 8.9f };
            for (int i = 0; i < N; ++i)
                loopAllpass[(size_t) i].prepare (ms (apMs[i]));

            static constexpr float inMsL[4] = { 4.77f, 3.59f, 12.73f, 9.31f };
            static constexpr float inMsR[4] = { 4.97f, 3.83f, 12.29f, 9.71f };
            for (int i = 0; i < 4; ++i)
            {
                inDiffL[(size_t) i].prepare (ms (inMsL[i]));
                inDiffR[(size_t) i].prepare (ms (inMsR[i]));
            }

            for (auto& d : delaySmooth)
                d.reset (sampleRate, 0.35);

            firstParams = true;
            reset();
        }

        void reset()
        {
            for (auto& l : lines) l.clear();
            for (auto& a : loopAllpass) a.clear();
            for (auto& a : inDiffL) a.clear();
            for (auto& a : inDiffR) a.clear();
            dampState.fill (0.0f);
            hpStateL = hpStateR = 0.0f;
            for (int i = 0; i < N; ++i)
                lfoPhase[(size_t) i] = juce::MathConstants<double>::twoPi * i / N;
        }

        void setParams (const Params& p)
        {
            params = p;
            static constexpr float baseMs[N] = { 31.7f, 37.9f, 41.3f, 46.9f, 53.1f, 59.3f, 67.1f, 73.7f };
            const auto scale = p.sizeMultiplier * (0.25f + 1.75f * juce::jlimit (0.0f, 1.0f, p.size));

            for (int i = 0; i < N; ++i)
            {
                const auto d = juce::jlimit (8.0f, (float) lines[(size_t) i].maxDelay() - 400.0f,
                                             baseMs[i] * scale * 0.001f * (float) sampleRate);
                if (firstParams) delaySmooth[(size_t) i].setCurrentAndTargetValue (d);
                else             delaySmooth[(size_t) i].setTargetValue (d);

                const auto sec = d / (float) sampleRate;
                feedback[(size_t) i] = std::pow (10.0f, -3.0f * sec / juce::jmax (0.05f, p.decaySeconds));
            }
            firstParams = false;

            dampCoeff = 1.0f - std::exp (-juce::MathConstants<float>::twoPi * juce::jmin (p.dampingHz, (float) sampleRate * 0.45f) / (float) sampleRate);
            hpCoeff = std::exp (-juce::MathConstants<float>::twoPi * p.lowCutHz / (float) sampleRate);
            modSamples = p.modDepth * 0.0045f * (float) sampleRate;
            lfoInc = juce::MathConstants<double>::twoPi * p.modRate / sampleRate;
        }

        /** Verarbeitet n Samples. inR darf gleich inL sein (Mono). */
        void process (const float* inL, const float* inR, float* outL, float* outR, int n) noexcept
        {
            const auto gIn1 = 0.75f * params.diffusion, gIn2 = 0.625f * params.diffusion;
            const auto gLoop = 0.6f * params.density;
            const auto w = juce::jlimit (0.0f, 1.0f, params.width);
            std::array<float, N> v {};

            for (int s = 0; s < n; ++s)
            {
                auto xl = inL[s], xr = inR[s];
                xl = inDiffL[3].process (inDiffL[2].process (inDiffL[1].process (inDiffL[0].process (xl, gIn1), gIn1), gIn2), gIn2);
                xr = inDiffR[3].process (inDiffR[2].process (inDiffR[1].process (inDiffR[0].process (xr, gIn1), gIn1), gIn2), gIn2);

                for (int i = 0; i < N; ++i)
                {
                    auto& ph = lfoPhase[(size_t) i];
                    ph += lfoInc * (1.0 + 0.13 * i);
                    if (ph > juce::MathConstants<double>::twoPi) ph -= juce::MathConstants<double>::twoPi;

                    const auto d = delaySmooth[(size_t) i].getNextValue() + modSamples * (float) std::sin (ph);
                    auto y = lines[(size_t) i].readFrac (d);
                    auto& ds = dampState[(size_t) i];
                    ds += dampCoeff * (y - ds);
                    v[(size_t) i] = loopAllpass[(size_t) i].process (ds, gLoop);
                }

                const auto l = 0.35f * (v[0] - v[2] + v[4] - v[6] + 0.5f * (v[1] + v[7]));
                const auto r = 0.35f * (v[1] - v[3] + v[5] - v[7] + 0.5f * (v[0] + v[6]));

                hadamard (v);

                for (int i = 0; i < N; ++i)
                    lines[(size_t) i].push (v[(size_t) i] * feedback[(size_t) i] + ((i & 1) == 0 ? xl : xr) * 0.5f);

                // Low-Cut (einpoliger Hochpass) + Stereobreite
                hpStateL = hpCoeff * hpStateL + (1.0f - hpCoeff) * l;
                hpStateR = hpCoeff * hpStateR + (1.0f - hpCoeff) * r;
                const auto hl = l - hpStateL, hr = r - hpStateR;
                const auto mid = 0.5f * (hl + hr), side = 0.5f * (hl - hr) * w;
                outL[s] = mid + side;
                outR[s] = mid - side;
            }
        }

    private:
        int ms (float m) const { return juce::jmax (1, (int) std::round (m * 0.001 * sampleRate)); }

        static void hadamard (std::array<float, N>& x) noexcept
        {
            for (int h = 1; h < N; h <<= 1)
                for (int i = 0; i < N; i += h << 1)
                    for (int j = i; j < i + h; ++j)
                    {
                        const auto a = x[(size_t) j], b = x[(size_t) (j + h)];
                        x[(size_t) j] = a + b;
                        x[(size_t) (j + h)] = a - b;
                    }
            constexpr float norm = 0.35355339059f; // 1/sqrt(8)
            for (auto& e : x) e *= norm;
        }

        double sampleRate = 44100.0;
        Params params;
        bool firstParams = true;
        std::array<DelayLine, N> lines;
        std::array<Allpass, N> loopAllpass;
        std::array<Allpass, 4> inDiffL, inDiffR;
        std::array<juce::SmoothedValue<float>, N> delaySmooth;
        std::array<float, N> feedback {}, dampState {};
        std::array<double, N> lfoPhase {};
        float dampCoeff = 0.5f, hpCoeff = 0.99f, hpStateL = 0.0f, hpStateR = 0.0f, modSamples = 0.0f;
        double lfoInc = 0.0;
    };
}
