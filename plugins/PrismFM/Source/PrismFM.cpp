#include "PluginBase.h"

namespace
{
    struct Sound : public juce::SynthesiserSound
    {
        bool appliesToNote (int) override    { return true; }
        bool appliesToChannel (int) override { return true; }
    };

    constexpr int numOps = 4;

    /** Ein Algorithmus: welche Operatoren (Bitmaske) jeden Operator modulieren, und welche Traeger sind.
        Modulatoren haben immer einen hoeheren Index als ihr Ziel -> Berechnung von Op4 abwaerts. */
    struct Algorithm { std::array<int, numOps> modulatedBy; int carriers; };

    constexpr int op (int i) { return 1 << i; }

    constexpr Algorithm algorithms[] = {
        { { op (1), op (2), op (3), 0 },         op (0) },                   // 1: 4>3>2>1
        { { op (1), op (2) | op (3), 0, 0 },     op (0) },                   // 2: (3+4)>2>1
        { { op (1) | op (2), 0, op (3), 0 },     op (0) },                   // 3: 4>3>1 + 2>1
        { { op (1), 0, op (3), 0 },              op (0) | op (2) },          // 4: 4>3 + 2>1
        { { op (3), op (3), op (3), 0 },         op (0) | op (1) | op (2) }, // 5: 4>(1,2,3)
        { { 0, 0, op (3), 0 },                   op (0) | op (1) | op (2) }, // 6: 4>3, 1, 2
        { { 0, op (2), op (3), 0 },              op (0) | op (1) },          // 7: 4>3>2 + 1
        { { 0, 0, 0, 0 },                        op (0) | op (1) | op (2) | op (3) }, // 8: additiv
    };
}

//==============================================================================
/** Eine FM-Stimme: 4 Sinus-Operatoren mit Phasenmodulation und je eigener Huellkurve. */
class FmVoice : public juce::SynthesiserVoice
{
public:
    explicit FmVoice (apb::PluginBase& p)
    {
        for (int k = 0; k < numOps; ++k)
        {
            const juce::String prefix = "op" + juce::String (k + 1);
            auto& o = ops[(size_t) k];
            o.ratio = p.raw (prefix + "ratio");     o.level = p.raw (prefix + "level");
            o.attack = p.raw (prefix + "attack");   o.decay = p.raw (prefix + "decay");
            o.sustain = p.raw (prefix + "sustain"); o.release = p.raw (prefix + "release");
        }
        algo = p.raw ("algo");
        feedback = p.raw ("feedback");
        velocitySens = p.raw ("velocity");
    }

    void prepare (double sr)
    {
        for (auto& o : ops) o.env.setSampleRate (sr);
    }

    bool canPlaySound (juce::SynthesiserSound* s) override { return dynamic_cast<Sound*> (s) != nullptr; }

    void startNote (int note, float velocity, juce::SynthesiserSound*, int) override
    {
        freq = (float) juce::MidiMessage::getMidiNoteInHertz (note);
        vel = velocity;
        for (auto& o : ops)
        {
            o.phase = 0.0f;
            o.out = 0.0f;
            o.env.reset();
            o.env.noteOn();
        }
        fb1 = fb2 = 0.0f;
        updateEnvelopes();
    }

    void stopNote (float, bool allowTailOff) override
    {
        for (auto& o : ops)
        {
            if (allowTailOff) o.env.noteOff();
            else              o.env.reset();
        }
        if (! allowTailOff)
            clearCurrentNote();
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
        const auto& alg = algorithms[juce::jlimit (0, 7, juce::roundToInt (algo->load()))];
        const auto vs = velocitySens->load() / 100.0f;
        const auto velGain = 1.0f - vs + vs * vel;              // Lautstaerke der Traeger
        const auto velIndex = 1.0f - vs + vs * vel * 1.2f;      // Helligkeit (Modulationsindex)
        const auto fbAmount = feedback->load() / 100.0f * 1.6f;

        int numCarriers = 0;
        std::array<float, numOps> inc {}, gain {};
        for (int k = 0; k < numOps; ++k)
        {
            const auto& o = ops[(size_t) k];
            inc[(size_t) k] = juce::jmin (0.45f, freq * o.ratio->load() / sr);
            const auto l = o.level->load() / 100.0f;
            if ((alg.carriers & op (k)) != 0)
            {
                gain[(size_t) k] = l * velGain;
                ++numCarriers;
            }
            else
            {
                gain[(size_t) k] = l * l * 7.0f * velIndex;      // Modulationsindex in Radiant
            }
        }
        const auto outScale = 0.45f / std::sqrt ((float) juce::jmax (1, numCarriers));
        const bool stereo = out.getNumChannels() > 1;
        constexpr auto twoPi = juce::MathConstants<float>::twoPi;

        for (int i = 0; i < num; ++i)
        {
            float sum = 0.0f;
            for (int k = numOps - 1; k >= 0; --k)
            {
                auto& o = ops[(size_t) k];
                float pm = 0.0f;
                for (int m = k + 1; m < numOps; ++m)
                    if ((alg.modulatedBy[(size_t) k] & op (m)) != 0)
                        pm += ops[(size_t) m].out;
                if (k == numOps - 1)
                    pm += fbAmount * 0.5f * (fb1 + fb2);

                const auto s = std::sin (twoPi * o.phase + pm);
                if (k == numOps - 1) { fb2 = fb1; fb1 = s; }

                o.out = s * gain[(size_t) k] * o.env.getNextSample();
                if ((alg.carriers & op (k)) != 0)
                    sum += o.out;

                o.phase += inc[(size_t) k];
                if (o.phase >= 1.0f) o.phase -= 1.0f;
            }

            sum *= outScale;
            out.addSample (0, start + i, sum);
            if (stereo) out.addSample (1, start + i, sum);

            // Stimme endet, wenn alle Traeger verklungen sind
            if ((i & 31) == 0)
            {
                bool anyActive = false;
                for (int k = 0; k < numOps; ++k)
                    if ((alg.carriers & op (k)) != 0 && ops[(size_t) k].env.isActive())
                        anyActive = true;
                if (! anyActive)
                {
                    for (auto& o : ops) o.env.reset();
                    clearCurrentNote();
                    break;
                }
            }
        }
    }

private:
    struct Operator
    {
        std::atomic<float> *ratio = nullptr, *level = nullptr, *attack = nullptr, *decay = nullptr,
                           *sustain = nullptr, *release = nullptr;
        juce::ADSR env;
        float phase = 0.0f, out = 0.0f;
    };

    void updateEnvelopes()
    {
        for (auto& o : ops)
        {
            juce::ADSR::Parameters p;
            p.attack  = o.attack->load() / 1000.0f;
            p.decay   = o.decay->load() / 1000.0f;
            p.sustain = o.sustain->load() / 100.0f;
            p.release = o.release->load() / 1000.0f;
            o.env.setParameters (p);
        }
    }

    std::array<Operator, numOps> ops;
    std::atomic<float> *algo, *feedback, *velocitySens;
    float freq = 440.0f, vel = 1.0f, fb1 = 0.0f, fb2 = 0.0f;
};

//==============================================================================
/** Prism FM - 4-Operator-FM-Synthesizer (8 Stimmen). */
class PrismFM : public apb::PluginBase
{
public:
    PrismFM()
    {
        for (int i = 0; i < 8; ++i)
            synth.addVoice (new FmVoice (*this));
        synth.addSound (new Sound());
    }

    void prepare (double sampleRate, int) override
    {
        synth.setCurrentPlaybackSampleRate (sampleRate);
        for (int i = 0; i < synth.getNumVoices(); ++i)
            if (auto* v = dynamic_cast<FmVoice*> (synth.getVoice (i)))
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

        // sanfte Begrenzung, falls viele Stimmen gleichzeitig klingen
        for (int ch = 0; ch < buffer.getNumChannels(); ++ch)
        {
            auto* d = buffer.getWritePointer (ch);
            for (int i = 0; i < buffer.getNumSamples(); ++i)
                d[i] = std::tanh (d[i]);
        }
    }

private:
    juce::Synthesiser synth;
    juce::SmoothedValue<float> volume;
};

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new PrismFM();
}
