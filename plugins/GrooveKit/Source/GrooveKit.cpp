#include "PluginBase.h"
#include "dsp/FdnReverb.h"

namespace
{
    constexpr float twoPi = juce::MathConstants<float>::twoPi;

    enum class Piece { kick, snare, rim, clap, closedHat, pedalHat, openHat, tom, crash, ride, rideBell };
    enum class Group { kick, snare, hats, toms, cymbals };

    struct NoteInfo { Piece piece; float freq; float pan; };

    /** General-MIDI-Drum-Belegung. */
    std::optional<NoteInfo> lookupNote (int note)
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
            case 49: case 52: return NoteInfo { Piece::crash, 1.0f, -0.45f };
            case 55: case 57: return NoteInfo { Piece::crash, 1.12f, 0.45f };
            case 51: case 59: return NoteInfo { Piece::ride, 1.0f, 0.40f };
            case 53:          return NoteInfo { Piece::rideBell, 1.0f, 0.40f };
            default:          return std::nullopt;
        }
    }

    Group groupOf (Piece p)
    {
        switch (p)
        {
            case Piece::kick:                                        return Group::kick;
            case Piece::snare: case Piece::rim: case Piece::clap:    return Group::snare;
            case Piece::closedHat: case Piece::pedalHat: case Piece::openHat: return Group::hats;
            case Piece::tom:                                         return Group::toms;
            case Piece::crash: case Piece::ride: case Piece::rideBell: return Group::cymbals;
        }
        return Group::cymbals;
    }

    /** Zustandsvariablen-Filter (TPT/Simper) - leichtgewichtig fuer viele Stimmen. */
    struct Svf
    {
        float g = 0.0f, k = 1.0f, a1 = 0.0f, a2 = 0.0f, a3 = 0.0f, ic1 = 0.0f, ic2 = 0.0f;
        float lp = 0.0f, bp = 0.0f, hp = 0.0f;

        void set (float fc, float q, float sr)
        {
            g = std::tan (juce::MathConstants<float>::pi * juce::jlimit (10.0f, sr * 0.45f, fc) / sr);
            k = 1.0f / q;
            a1 = 1.0f / (1.0f + g * (g + k));
            a2 = g * a1;
            a3 = g * a2;
        }

        void process (float x)
        {
            const auto v3 = x - ic2;
            const auto v1 = a1 * ic1 + a2 * v3;
            const auto v2 = ic2 + a2 * ic1 + a3 * v3;
            ic1 = 2.0f * v1 - ic1;
            ic2 = 2.0f * v2 - ic2;
            lp = v2; bp = v1; hp = x - k * v1 - v2;
        }
    };

    struct Noise
    {
        juce::uint32 state = 0x12345678u;
        float next() noexcept
        {
            state ^= state << 13; state ^= state >> 17; state ^= state << 5;
            return (float) state * (2.0f / 4294967295.0f) - 1.0f;
        }
    };

    /** Werte, die beim Anschlag eingefroren werden. */
    struct HitParams
    {
        int kit = 0;
        float tune = 1.0f, decay = 0.5f, snappy = 0.6f;
    };

    //==============================================================================
    class DrumVoice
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

        /** Rendert additiv in die Stereo-Puffer. */
        void render (float* outL, float* outR, int num, const std::array<float, 5>& groupGain)
        {
            const auto gain = groupGain[(size_t) groupOf (piece)] * vel;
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

//==============================================================================
/** Groove Kit - synthetisiertes Drum-Instrument mit GM-Belegung. */
class GrooveKit : public apb::PluginBase
{
public:
    void prepare (double newSampleRate, int maxBlock) override
    {
        sampleRate = newSampleRate;
        for (auto& v : voices) v.active = false;
        busL.assign ((size_t) maxBlock, 0.0f);
        busR.assign ((size_t) maxBlock, 0.0f);
        roomL.assign ((size_t) maxBlock, 0.0f);
        roomR.assign ((size_t) maxBlock, 0.0f);
        room.prepare (sampleRate);
        volume.reset (sampleRate, 0.05);
        volume.setCurrentAndTargetValue (juce::Decibels::decibelsToGain (get ("volume")));
        roomMix.reset (sampleRate, 0.05);
        roomMix.setCurrentAndTargetValue (get ("room") / 100.0f);
    }

    void resetState() override
    {
        for (auto& v : voices) v.active = false;
        room.reset();
    }

    void process (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi) override
    {
        const auto total = buffer.getNumSamples();
        const auto chunkMax = (int) busL.size();

        std::array<float, 5> gains {
            juce::Decibels::decibelsToGain (get ("kick"), -35.9f),
            juce::Decibels::decibelsToGain (get ("snare"), -35.9f),
            juce::Decibels::decibelsToGain (get ("hats"), -35.9f),
            juce::Decibels::decibelsToGain (get ("toms"), -35.9f),
            juce::Decibels::decibelsToGain (get ("cymbals"), -35.9f) };

        apb::dsp::FdnReverb::Params rp;
        rp.size = 0.25f; rp.sizeMultiplier = 0.5f; rp.decaySeconds = 0.9f; rp.dampingHz = 6000.0f;
        rp.lowCutHz = 180.0f; rp.diffusion = 0.8f; rp.density = 0.8f; rp.modDepth = 0.1f; rp.modRate = 0.3f;
        room.setParams (rp);

        volume.setTargetValue (juce::Decibels::decibelsToGain (get ("volume")));
        roomMix.setTargetValue (get ("room") / 100.0f);
        const auto drive = get ("drive") / 100.0f;
        const auto driveGain = 1.0f + drive * 5.0f;
        const auto driveComp = 1.0f / std::tanh (driveGain);

        auto midiIt = midi.cbegin();
        int pos = 0;

        while (pos < total)
        {
            // bis zum naechsten MIDI-Event (oder Blockende) rendern
            int nextEvent = total;
            while (midiIt != midi.cend())
            {
                const auto meta = *midiIt;
                if (meta.samplePosition > pos) { nextEvent = juce::jmin (total, meta.samplePosition); break; }
                handleMidi (meta.getMessage());
                ++midiIt;
            }

            const auto len = juce::jmin (nextEvent - pos, chunkMax);
            std::fill (busL.begin(), busL.begin() + len, 0.0f);
            std::fill (busR.begin(), busR.begin() + len, 0.0f);

            for (auto& v : voices)
                if (v.active)
                    v.render (busL.data(), busR.data(), len, gains);

            room.process (busL.data(), busR.data(), roomL.data(), roomR.data(), len);

            auto* outL = buffer.getWritePointer (0) + pos;
            auto* outR = buffer.getNumChannels() > 1 ? buffer.getWritePointer (1) + pos : nullptr;

            for (int i = 0; i < len; ++i)
            {
                const auto rm = roomMix.getNextValue() * 1.6f;
                auto l = busL[(size_t) i] + rm * roomL[(size_t) i];
                auto r = busR[(size_t) i] + rm * roomR[(size_t) i];
                if (drive > 0.001f)
                {
                    l = std::tanh (l * driveGain) * driveComp;
                    r = std::tanh (r * driveGain) * driveComp;
                }
                const auto g = volume.getNextValue();
                if (outR != nullptr) { outL[i] = l * g; outR[i] = r * g; }
                else                 { outL[i] = 0.5f * (l + r) * g; }
            }
            pos += len;
        }
    }

private:
    void handleMidi (const juce::MidiMessage& m)
    {
        if (! m.isNoteOn())
            return;

        const auto info = lookupNote (m.getNoteNumber());
        if (! info)
            return;

        // Hi-Hat-Choke: geschlossene/Pedal-Hi-Hat stoppt offene Hi-Hat
        if (info->piece == Piece::closedHat || info->piece == Piece::pedalHat)
            for (auto& v : voices)
                if (v.active && v.piece == Piece::openHat)
                    v.chokeNow();

        HitParams hp;
        hp.kit = getChoice ("kit");
        hp.snappy = get ("snappy") / 100.0f;
        switch (groupOf (info->piece))
        {
            case Group::kick:    hp.tune = semis (get ("kicktune"));  hp.decay = get ("kickdecay") / 100.0f; break;
            case Group::snare:   hp.tune = semis (get ("snaretune")); break;
            case Group::hats:    hp.decay = get ("hatdecay") / 100.0f; break;
            case Group::toms:    hp.tune = semis (get ("tomtune")); break;
            case Group::cymbals: hp.decay = get ("cymdecay") / 100.0f; break;
        }

        // freie Stimme suchen, sonst die aelteste ueberschreiben
        DrumVoice* target = nullptr;
        for (auto& v : voices)
            if (! v.active) { target = &v; break; }
        if (target == nullptr)
        {
            target = &voices[0];
            for (auto& v : voices)
                if (v.age < target->age) target = &v;
        }

        target->age = ++hitCounter;
        const auto vel = m.getFloatVelocity();
        target->start (*info, vel * vel * 0.8f + 0.2f * vel, hp, (float) sampleRate,
                       (juce::uint32) (hitCounter * 2654435761u));
    }

    static float semis (float s) { return std::pow (2.0f, s / 12.0f); }

    double sampleRate = 44100.0;
    std::array<DrumVoice, 32> voices;
    juce::uint64 hitCounter = 0;
    std::vector<float> busL, busR, roomL, roomR;
    apb::dsp::FdnReverb room;
    juce::SmoothedValue<float> volume, roomMix;
};

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new GrooveKit();
}
