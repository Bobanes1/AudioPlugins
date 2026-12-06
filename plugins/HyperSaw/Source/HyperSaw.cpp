#include "PluginBase.h"
#include "dsp/Oscillators.h"
#include "dsp/Svf.h"

namespace
{
    using apb::dsp::Oscillator;
    using apb::dsp::Svf;

    struct Sound : public juce::SynthesiserSound
    {
        bool appliesToNote (int) override    { return true; }
        bool appliesToChannel (int) override { return true; }
    };

    constexpr int maxUnison = 7;
}

//==============================================================================
/** Eine Stimme: bis zu 7 PolyBLEP-Saws, im Stereobild verteilt, Stereo-SVF. */
class HyperVoice : public juce::SynthesiserVoice
{
public:
    explicit HyperVoice (apb::PluginBase& p)
    {
        voices = p.raw ("voices");     detune = p.raw ("detune");       spread = p.raw ("spread");
        sub = p.raw ("sub");           cutoff = p.raw ("cutoff");       resonance = p.raw ("resonance");
        envAmount = p.raw ("envamount");
        attack = p.raw ("attack");     decay = p.raw ("decay");         sustain = p.raw ("sustain");
        release = p.raw ("release");
    }

    void prepare (double sr)
    {
        ampEnv.setSampleRate (sr);
        filterEnv.setSampleRate (sr);
    }

    bool canPlaySound (juce::SynthesiserSound* s) override { return dynamic_cast<Sound*> (s) != nullptr; }

    void startNote (int note, float velocity, juce::SynthesiserSound*, int) override
    {
        level = 0.4f + 0.6f * velocity;
        freq = (float) juce::MidiMessage::getMidiNoteInHertz (note);

        // zufaellige Startphasen -> kein "Flanger"-Einsatz bei jedem Anschlag
        auto& rng = juce::Random::getSystemRandom();
        for (auto& o : saws) o.reset (rng.nextFloat());
        subOsc.reset();
        filterL.reset(); filterR.reset();

        updateEnvelopes();
        ampEnv.noteOn();
        filterEnv.noteOn();
    }

    void stopNote (float, bool allowTailOff) override
    {
        if (allowTailOff)
        {
            ampEnv.noteOff();
            filterEnv.noteOff();
        }
        else
        {
            ampEnv.reset();
            filterEnv.reset();
            clearCurrentNote();
        }
    }

    using juce::SynthesiserVoice::renderNextBlock;
    void pitchWheelMoved (int) override {}
    void controllerMoved (int, int) override {}

    void renderNextBlock (juce::AudioBuffer<float>& out, int start, int num) override
    {
        if (! isVoiceActive())
            return;

        updateEnvelopes();

        const auto sr = (float) getSampleRate();
        const int n = juce::jlimit (1, maxUnison, juce::roundToInt (voices->load()));
        const auto d = detune->load() / 100.0f;
        const auto maxCents = 5.0f * d + 70.0f * d * d;   // feinfuehlig unten, breit oben
        const auto width = spread->load() / 100.0f;
        const auto subLevel = sub->load() / 100.0f;
        const auto baseCutoff = cutoff->load();
        const auto envAmt = envAmount->load() / 100.0f;
        const auto q = 0.6f + resonance->load() / 100.0f * 7.0f;

        // Verstimmung und Panorama je Saw
        std::array<float, maxUnison> inc {}, gainL {}, gainR {};
        const auto norm = 1.0f / std::sqrt ((float) n);
        for (int k = 0; k < n; ++k)
        {
            const auto pos = n == 1 ? 0.0f : (float) k / (float) (n - 1) * 2.0f - 1.0f; // -1..1
            inc[(size_t) k] = freq * std::pow (2.0f, pos * maxCents / 1200.0f) / sr;
            const auto pan = pos * width;                                            // -1..1
            const auto angle = (pan + 1.0f) * juce::MathConstants<float>::pi * 0.25f;
            gainL[(size_t) k] = std::cos (angle) * norm * 1.41f;
            gainR[(size_t) k] = std::sin (angle) * norm * 1.41f;
        }
        const auto incSub = freq * 0.5f / sr;
        const bool stereo = out.getNumChannels() > 1;

        for (int i = 0; i < num; ++i)
        {
            const auto fEnv = filterEnv.getNextSample();
            if ((i & 15) == 0)
            {
                const auto c = juce::jlimit (30.0f, sr * 0.45f, baseCutoff * std::pow (2.0f, envAmt * fEnv * 7.0f));
                filterL.set (c, q, sr);
                filterR.set (c, q, sr);
            }

            float l = 0.0f, r = 0.0f;
            for (int k = 0; k < n; ++k)
            {
                const auto s = saws[(size_t) k].next (Oscillator::saw, inc[(size_t) k]);
                l += s * gainL[(size_t) k];
                r += s * gainR[(size_t) k];
            }
            const auto s = subLevel * subOsc.next (Oscillator::sine, incSub);
            l += s; r += s;

            filterL.process (l);
            filterR.process (r);

            const auto a = ampEnv.getNextSample() * level * 0.25f;
            if (stereo)
            {
                out.addSample (0, start + i, filterL.lp * a);
                out.addSample (1, start + i, filterR.lp * a);
            }
            else
            {
                out.addSample (0, start + i, 0.5f * (filterL.lp + filterR.lp) * a);
            }

            if (! ampEnv.isActive())
            {
                clearCurrentNote();
                break;
            }
        }
    }

private:
    void updateEnvelopes()
    {
        juce::ADSR::Parameters p;
        p.attack  = attack->load() / 1000.0f;
        p.decay   = decay->load() / 1000.0f;
        p.sustain = sustain->load() / 100.0f;
        p.release = release->load() / 1000.0f;
        ampEnv.setParameters (p);
        filterEnv.setParameters (p);
    }

    std::atomic<float> *voices, *detune, *spread, *sub, *cutoff, *resonance, *envAmount,
                       *attack, *decay, *sustain, *release;
    std::array<Oscillator, maxUnison> saws;
    Oscillator subOsc;
    Svf filterL, filterR;
    juce::ADSR ampEnv, filterEnv;
    float freq = 440.0f, level = 1.0f;
};

//==============================================================================
/** Hyper Saw - polyphoner Supersaw-Synthesizer (8 Stimmen). */
class HyperSaw : public apb::PluginBase
{
public:
    HyperSaw()
    {
        for (int i = 0; i < 8; ++i)
            synth.addVoice (new HyperVoice (*this));
        synth.addSound (new Sound());
    }

    void prepare (double sampleRate, int) override
    {
        synth.setCurrentPlaybackSampleRate (sampleRate);
        for (int i = 0; i < synth.getNumVoices(); ++i)
            if (auto* v = dynamic_cast<HyperVoice*> (synth.getVoice (i)))
                v->prepare (sampleRate);

        volume.reset (sampleRate, 0.05);
        volume.setCurrentAndTargetValue (juce::Decibels::decibelsToGain (get ("volume")));
    }

    void resetState() override { synth.allNotesOff (0, false); }

    void process (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi) override
    {
        synth.renderNextBlock (buffer, midi, 0, buffer.getNumSamples());
        volume.setTargetValue (juce::Decibels::decibelsToGain (get ("volume")));
        volume.applyGain (buffer, buffer.getNumSamples());
    }

private:
    juce::Synthesiser synth;
    juce::SmoothedValue<float> volume;
};

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new HyperSaw();
}
