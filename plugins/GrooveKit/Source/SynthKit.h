#pragma once

#include "PluginBase.h"
#include "dsp/Oscillators.h"
#include "dsp/Svf.h"

/*
    Synthetisiertes Drum-Kit (bisheriges Groove Kit): Kit "Electronic" und Ersatz,
    solange keine Samples installiert sind oder ein Kit noch geladen wird.
*/
namespace apb::groovekit
{
    constexpr float twoPi = juce::MathConstants<float>::twoPi;

    enum class Piece { kick, snare, rim, clap, closedHat, pedalHat, openHat, tom, crash, ride, rideBell };

    struct NoteInfo { Piece piece; float freq; float pan; };

    /** General-MIDI-Drum-Belegung. */
    inline std::optional<NoteInfo> lookupNote (int note)
    {
        switch (note)
        {
            case 35: case 36: return NoteInfo { Piece::kick, 0.0f, 0.0f };
            case 38: case 40: return NoteInfo { Piece::snare, 0.0f, 0.05f };
            case 37:          return NoteInfo { Piece::rim, 0.0f, 0.05f };
            case 39:          return NoteInfo { Piece::clap, 0.0f, 0.0f };
            case 42:          return NoteInfo { Piece::closedHat, 0.0f, 0.3f };
            case 44:          return NoteInfo { Piece::pedalHat, 0.0f, 0.3f };
            case 46:          return NoteInfo { Piece::openHat, 0.0f, 0.3f };
            case 41:          return NoteInfo { Piece::tom, 82.0f, -0.40f };
            case 43:          return NoteInfo { Piece::tom, 96.0f, -0.30f };
            case 45:          return NoteInfo { Piece::tom, 114.0f, -0.10f };
            case 47:          return NoteInfo { Piece::tom, 134.0f, 0.05f };
            case 48:          return NoteInfo { Piece::tom, 160.0f, 0.20f };
            case 50:          return NoteInfo { Piece::tom, 190.0f, 0.30f };
            case 49: case 52: return NoteInfo { Piece::crash, 1.0f, 0.45f };
            case 55: case 57: return NoteInfo { Piece::crash, 1.12f, -0.45f };
            case 51: case 59: return NoteInfo { Piece::ride, 1.0f, -0.40f };
            case 53:          return NoteInfo { Piece::rideBell, 1.0f, -0.40f };
            default:          return std::nullopt;
        }
    }

    /** Mixer-Kanal eines Kit-Teils (Index in die 6 Kanaele, siehe GrooveKit.cpp). */
    inline int groupOf (Piece p)
    {
        switch (p)
        {
            case Piece::kick:                                                 return 0;
            case Piece::snare: case Piece::rim: case Piece::clap:             return 1;
            case Piece::closedHat: case Piece::pedalHat: case Piece::openHat: return 2;
            case Piece::tom:                                                  return 3;
            case Piece::crash:                                                return 4;
            case Piece::ride: case Piece::rideBell:                           return 5;
        }
        return 4;
    }

    using apb::dsp::Svf;
    using apb::dsp::Noise;

    /** Werte, die beim Anschlag eingefroren werden. */
    struct HitParams
    {
        int kit = 0;
        float tune = 1.0f, decay = 0.5f, snappy = 0.6f;
    };

    //==============================================================================
    class SynthDrumVoice
    {
    public:
        bool active = false;
        Piece piece = Piece::kick;
        juce::uint64 age = 0;

        void start (const NoteInfo& info, float velocity, const HitParams& hp, float sampleRate, juce::uint32 seed)
        {
            active = true;
            piece = info.piece;
            sr = sampleRate;
            n = 0;
            vel = velocity;
            p = hp;
            choke = 1.0f;
            choking = false;
            noise.state = seed | 1u;
            phases.fill (0.0f);
            f1 = {}; f2 = {}; f3 = {};

            const auto pan = info.pan;
            panL = std::cos ((pan + 1.0f) * juce::MathConstants<float>::pi * 0.25f) * 1.414f;
            panR = std::sin ((pan + 1.0f) * juce::MathConstants<float>::pi * 0.25f) * 1.414f;
            panL = juce::jmin (1.0f, panL);
            panR = juce::jmin (1.0f, panR);

            const bool vintage = p.kit == 1, electronic = p.kit == 2;
            const auto bright = 0.6f + 0.4f * vel; // fester = heller

            switch (piece)
            {
                case Piece::kick:
                    baseFreq = (electronic ? 48.0f : 54.0f) * p.tune;
                    decayTime = (electronic ? 0.25f : 0.12f) + p.decay * (electronic ? 1.4f : 0.6f);
                    f1.set (vintage ? 2500.0f : 6000.0f, 0.7f, sr);   // Klick-Filter
                    break;
                case Piece::snare:
                    baseFreq = (vintage ? 170.0f : 190.0f) * p.tune;
                    decayTime = 0.08f + 0.25f * p.snappy;
                    f1.set (1800.0f, 0.7f, sr);                       // Teppich Hochpass
                    f2.set ((vintage ? 6000.0f : 9000.0f) * bright, 0.7f, sr);
                    break;
                case Piece::rim:
                    baseFreq = 1650.0f * p.tune;
                    decayTime = 0.025f;
                    f1.set (3200.0f, 3.0f, sr);
                    break;
                case Piece::clap:
                    decayTime = 0.18f;
                    f1.set (1150.0f * p.tune, 1.6f, sr);
                    break;
                case Piece::closedHat:
                case Piece::pedalHat:
                case Piece::openHat:
                    baseFreq = (electronic ? 330.0f : 300.0f) * p.tune;
                    decayTime = piece == Piece::closedHat ? 0.045f : piece == Piece::pedalHat ? 0.07f
                                                         : 0.15f + 0.9f * p.decay;
                    f1.set (vintage ? 6500.0f : 7500.0f, 0.8f, sr);
                    f2.set ((vintage ? 9000.0f : 11000.0f) * bright, 0.9f, sr);
                    break;
                case Piece::tom:
                    baseFreq = info.freq * p.tune * (electronic ? 0.9f : 1.0f);
                    decayTime = (electronic ? 0.25f : 0.35f) * (110.0f / juce::jmax (60.0f, baseFreq)) + 0.12f;
                    f1.set (700.0f, 0.7f, sr);
                    break;
                case Piece::crash:
                    baseFreq = 420.0f * info.freq * p.tune;
                    decayTime = 0.6f + 2.4f * p.decay;
                    f1.set (vintage ? 3500.0f : 4500.0f, 0.7f, sr);
                    f2.set (12000.0f * bright, 0.6f, sr);
                    break;
                case Piece::ride:
                case Piece::rideBell:
                    baseFreq = (piece == Piece::rideBell ? 760.0f : 560.0f) * p.tune;
                    decayTime = 0.9f + 2.6f * p.decay;
                    f1.set (piece == Piece::rideBell ? 2400.0f : 3600.0f, piece == Piece::rideBell ? 1.5f : 1.0f, sr);
                    f2.set (10000.0f * bright, 0.7f, sr);
                    break;
            }
            maxSamples = (int) (sr * (decayTime * 7.0f + 0.05f));
        }

        /** Hi-Hat-Choke: offene Hi-Hat schnell abdaempfen. */
        void chokeNow() { choking = true; }

        int group() const noexcept { return groupOf (piece); }

        /** Rendert additiv in die Stereo-Puffer seines Mixer-Kanals. */
        void render (float* outL, float* outR, int num)
        {
            const auto gain = vel;
            const auto chokeCoeff = std::exp (-1.0f / (0.006f * sr));

            for (int i = 0; i < num; ++i)
            {
                const auto t = (float) n / sr;
                auto s = sample (t);

                if (choking)
                    choke *= chokeCoeff;
                s *= choke * gain;

                outL[i] += s * panL;
                outR[i] += s * panR;

                if (++n >= maxSamples || choke < 1.0e-4f)
                {
                    active = false;
                    return;
                }
            }
        }

    private:
        float osc (int idx, float freq)
        {
            auto& ph = phases[(size_t) idx];
            ph += freq / sr;
            ph -= std::floor (ph);
            return ph;
        }

        float sine (int idx, float freq)   { return std::sin (twoPi * osc (idx, freq)); }
        float square (int idx, float freq) { return osc (idx, freq) < 0.5f ? 1.0f : -1.0f; }

        /** Sechs unharmonische Rechtecke = metallischer Becken-Grundklang. */
        float metal (float base)
        {
            static constexpr float ratios[6] = { 1.0f, 1.4471f, 1.6170f, 1.9265f, 2.5028f, 2.6637f };
            float m = 0.0f;
            for (int k = 0; k < 6; ++k)
                m += square (k, base * ratios[k]);
            return m / 6.0f;
        }

        float sample (float t)
        {
            const bool vintage = p.kit == 1, electronic = p.kit == 2;

            switch (piece)
            {
                case Piece::kick:
                {
                    const auto pitchTime = electronic ? 0.06f : 0.03f;
                    const auto f = baseFreq * (1.0f + (electronic ? 2.5f : 3.5f) * std::exp (-t / pitchTime));
                    auto body = sine (0, f) * std::exp (-t / decayTime);
                    f1.process (noise.next());
                    const auto click = f1.lp * std::exp (-t / 0.004f) * (electronic ? 0.15f : vintage ? 0.35f : 0.6f) * (0.5f + vel);
                    return std::tanh (1.6f * (body + click)) * 0.95f;
                }
                case Piece::snare:
                {
                    const auto drop = 1.0f + 0.2f * std::exp (-t / 0.01f);
                    const auto tone = (0.65f * sine (0, baseFreq * drop) + 0.35f * sine (1, baseFreq * 1.78f * drop))
                                      * std::exp (-t / (vintage ? 0.11f : 0.08f));
                    f1.process (noise.next());
                    f2.process (f1.hp);
                    const auto wires = f2.lp * std::exp (-t / decayTime) * (electronic ? 1.2f : 1.0f);
                    const auto sn = p.snappy;
                    return 0.9f * (tone * (1.0f - 0.4f * sn) + wires * (0.3f + 0.9f * sn));
                }
                case Piece::rim:
                {
                    f1.process (noise.next());
                    return (0.7f * sine (0, baseFreq) * std::exp (-t / 0.012f) + 0.6f * f1.bp * std::exp (-t / 0.008f));
                }
                case Piece::clap:
                {
                    // drei schnelle Anschlaege + Ausklang
                    float env = t < 0.03f ? std::exp (-std::fmod (t, 0.01f) / 0.0025f)
                                          : std::exp (-(t - 0.03f) / decayTime);
                    f1.process (noise.next());
                    return f1.bp * env * 1.8f;
                }
                case Piece::closedHat:
                case Piece::pedalHat:
                case Piece::openHat:
                {
                    const auto m = metal (baseFreq) * 0.8f + noise.next() * (electronic ? 0.15f : 0.35f);
                    f1.process (m);
                    f2.process (f1.hp);
                    const auto attack = juce::jmin (1.0f, t / 0.0008f);
                    return f2.lp * attack * std::exp (-t / decayTime) * 0.9f;
                }
                case Piece::tom:
                {
                    const auto f = baseFreq * (1.0f + 0.35f * std::exp (-t / 0.06f));
                    const auto body = (sine (0, f) + 0.15f * sine (1, f * 1.5f)) * std::exp (-t / decayTime);
                    f1.process (noise.next());
                    const auto stick = f1.lp * std::exp (-t / 0.015f) * 0.35f;
                    return std::tanh (1.3f * (body + stick)) * 0.9f;
                }
                case Piece::crash:
                {
                    const auto m = metal (baseFreq) * 0.6f + noise.next() * 0.5f;
                    f1.process (m);
                    f2.process (f1.hp);
                    const auto attack = juce::jmin (1.0f, t / 0.002f);
                    const auto env = 0.6f * std::exp (-t / (decayTime * 0.15f)) + 0.4f * std::exp (-t / decayTime);
                    return f2.lp * attack * env * 0.8f;
                }
                case Piece::ride:
                case Piece::rideBell:
                {
                    const bool bell = piece == Piece::rideBell;
                    const auto m = metal (baseFreq) * (bell ? 0.6f : 0.4f) + noise.next() * (bell ? 0.05f : 0.2f)
                                 + (bell ? 0.4f * sine (6, baseFreq * 3.01f) : 0.0f);
                    f1.process (m);
                    f2.process (f1.bp + 0.3f * f1.hp);
                    const auto ping = std::exp (-t / 0.03f) * 0.5f;
                    return f2.lp * (ping + std::exp (-t / decayTime)) * 0.7f;
                }
            }
            return 0.0f;
        }

        float sr = 44100.0f, vel = 1.0f, baseFreq = 100.0f, decayTime = 0.3f;
        float panL = 1.0f, panR = 1.0f, choke = 1.0f;
        bool choking = false;
        int n = 0, maxSamples = 0;
        HitParams p;
        Noise noise;
        Svf f1, f2, f3;
        std::array<float, 8> phases {};
    };
}

