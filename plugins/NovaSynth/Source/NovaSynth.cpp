#include "PluginBase.h"

namespace
{
    /** PolyBLEP-Korrektur gegen Aliasing bei Saw/Square. */
    inline float polyBlep (float t, float dt)
    {
        if (t < dt)        { t /= dt; return t + t - t * t - 1.0f; }
        if (t > 1.0f - dt) { t = (t - 1.0f) / dt; return t * t + t + t + 1.0f; }
        return 0.0f;
    }

    struct Oscillator
    {
        float phase = 0.0f, triState = 0.0f;

        float next (int wave, float inc)
        {
            float y = 0.0f;
            switch (wave)
            {
                case 0: // Saw
                    y = 2.0f * phase - 1.0f - polyBlep (phase, inc);
                    break;
                case 1: // Square
                case 2: // Triangle (integriertes Rechteck)
                {
                    y = phase < 0.5f ? 1.0f : -1.0f;
                    y += polyBlep (phase, inc);
                    y -= polyBlep (std::fmod (phase + 0.5f, 1.0f), inc);
                    if (wave == 2)
                    {
                        triState = inc * 4.0f * y + (1.0f - inc * 0.5f) * triState;
                        y = triState;
                    }
                    break;
                }
                default: // Sine
                    y = std::sin (phase * juce::MathConstants<float>::twoPi);
                    break;
            }

            phase += inc;
            if (phase >= 1.0f) phase -= 1.0f;
            return y;
        }
    };

    struct Sound : public juce::SynthesiserSound
    {
        bool appliesToNote (int) override    { return true; }
        bool appliesToChannel (int) override { return true; }
    };
}

//==============================================================================
class NovaVoice : public juce::SynthesiserVoice
{
public:
    explicit NovaVoice (apb::PluginBase& p)
    {
        wave = p.raw ("wave");          detune = p.raw ("detune");     sub = p.raw ("sub");
        cutoff = p.raw ("cutoff");      resonance = p.raw ("resonance"); envAmount = p.raw ("envamount");
        attack = p.raw ("attack");      decay = p.raw ("decay");       sustain = p.raw ("sustain");
        release = p.raw ("release");    velSens = p.raw ("velocity");
    }

    void prepare (double sr, int maxBlock)
    {
        filter.prepare ({ sr, (juce::uint32) maxBlock, 1 });
        filter.setType (juce::dsp::StateVariableTPTFilterType::lowpass);
        ampEnv.setSampleRate (sr);
        filterEnv.setSampleRate (sr);
    }

    bool canPlaySound (juce::SynthesiserSound* s) override { return dynamic_cast<Sound*> (s) != nullptr; }

    void startNote (int note, float velocity, juce::SynthesiserSound*, int) override
    {
        const auto vs = velSens->load() / 100.0f;
        level = (1.0f - vs) + vs * velocity;
        freq = (float) juce::MidiMessage::getMidiNoteInHertz (note);

        osc1.phase = 0.0f;
        osc2.phase = juce::Random::getSystemRandom().nextFloat();
        subOsc.phase = 0.0f;
        osc1.triState = osc2.triState = 0.0f;
        filter.reset();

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
        const auto w = juce::roundToInt (wave->load());
        const auto inc1 = freq / sr;
        const auto inc2 = freq * std::pow (2.0f, detune->load() / 1200.0f) / sr;
        const auto incSub = freq * 0.5f / sr;
        const auto subLevel = sub->load() / 100.0f;
        const auto baseCutoff = cutoff->load();
        const auto envAmt = envAmount->load() / 100.0f;
        filter.setResonance (0.5f + resonance->load() / 100.0f * 6.0f);

        for (int i = 0; i < num; ++i)
        {
            // Filter alle 16 Samples nachfuehren (spart CPU)
            const auto fEnv = filterEnv.getNextSample();
            if ((i & 15) == 0)
            {
                const auto c = baseCutoff * std::pow (2.0f, envAmt * fEnv * 6.0f); // +/- 6 Oktaven
                filter.setCutoffFrequency (juce::jlimit (30.0f, sr * 0.45f, c));
            }

            auto s = 0.5f * (osc1.next (w, inc1) + osc2.next (w, inc2));
            s += subLevel * subOsc.next (3, incSub);
            s = filter.processSample (0, s);

            const auto a = ampEnv.getNextSample() * level * 0.3f;
            const auto v = s * a;

            for (int ch = 0; ch < out.getNumChannels(); ++ch)
                out.addSample (ch, start + i, v);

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

    std::atomic<float> *wave, *detune, *sub, *cutoff, *resonance, *envAmount,
                       *attack, *decay, *sustain, *release, *velSens;
    Oscillator osc1, osc2, subOsc;
    juce::dsp::StateVariableTPTFilter<float> filter;
    juce::ADSR ampEnv, filterEnv;
    float freq = 440.0f, level = 1.0f;
};

//==============================================================================
/** Nova Synth - polyphoner subtraktiver Synthesizer. */
class NovaSynth : public apb::PluginBase
{
public:
    NovaSynth()
    {
        for (int i = 0; i < 8; ++i)
            synth.addVoice (new NovaVoice (*this));
        synth.addSound (new Sound());
    }

    void prepare (double sampleRate, int maxBlock) override
    {
        synth.setCurrentPlaybackSampleRate (sampleRate);
        for (int i = 0; i < synth.getNumVoices(); ++i)
            if (auto* v = dynamic_cast<NovaVoice*> (synth.getVoice (i)))
                v->prepare (sampleRate, maxBlock);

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
    return new NovaSynth();
}
