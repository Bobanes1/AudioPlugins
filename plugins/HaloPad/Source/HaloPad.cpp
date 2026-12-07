#include "PluginBase.h"
#include "dsp/FdnReverb.h"
#include "dsp/Oscillators.h"
#include "dsp/Svf.h"
#include "dsp/Wavetable.h"

namespace
{
    using namespace apb::dsp;

    struct Sound : public juce::SynthesiserSound
    {
        bool appliesToNote (int) override    { return true; }
        bool appliesToChannel (int) override { return true; }
    };

    constexpr int maxUnison = 5;
}

//==============================================================================
/** Eine Pad-Stimme: 2 Wavetable-Oszillatoren mit Unison, Rauschen, Stereo-Tiefpass mit LFO. */
class HaloVoice : public juce::SynthesiserVoice
{
public:
    explicit HaloVoice (apb::PluginBase& p, juce::uint32 seed)
    {
        posA = p.raw ("posa");       posB = p.raw ("posb");        tuneB = p.raw ("tuneb");
        balance = p.raw ("balance"); morph = p.raw ("morph");      air = p.raw ("air");
        unison = p.raw ("unison");   detune = p.raw ("detune");    cutoff = p.raw ("cutoff");
        resonance = p.raw ("resonance"); motion = p.raw ("motion");
        attack = p.raw ("attack");   decay = p.raw ("decay");      sustain = p.raw ("sustain");
        release = p.raw ("release");
        noise.seed (seed);
        rng.setSeed ((juce::int64) seed);
    }

    void prepare (double sr) { env.setSampleRate (sr); }

    bool canPlaySound (juce::SynthesiserSound* s) override { return dynamic_cast<Sound*> (s) != nullptr; }

    void startNote (int note, float velocity, juce::SynthesiserSound*, int) override
    {
        freq = (float) juce::MidiMessage::getMidiNoteInHertz (note);
        level = 0.6f + 0.4f * velocity;
        for (auto& o : oscA) o = rng.nextFloat();
        for (auto& o : oscB) o = rng.nextFloat();
        morphPhase = rng.nextFloat();
        filterPhase = rng.nextFloat();
        for (auto& f : filters) f.reset();
        airFilter.reset();
        updateEnvelope();
        env.noteOn();
    }

    void stopNote (float, bool allowTailOff) override
    {
        if (allowTailOff)
        {
            env.noteOff();
        }
        else
        {
            env.reset();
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

        updateEnvelope();
        const auto sr = (float) getSampleRate();
        const int n = juce::jlimit (1, maxUnison, juce::roundToInt (unison->load()));
        const auto d = detune->load() / 100.0f;
        const auto maxCents = 4.0f * d + 30.0f * d * d;
        const auto freqB = freq * std::pow (2.0f, tuneB->load() / 12.0f);
        const auto bal = balance->load() / 100.0f;
        const auto gA = std::cos (bal * juce::MathConstants<float>::halfPi);
        const auto gB = std::sin (bal * juce::MathConstants<float>::halfPi);
        const auto basePosA = posA->load() / 100.0f * 3.0f;
        const auto basePosB = posB->load() / 100.0f * 3.0f;
        const auto morphDepth = morph->load() / 100.0f * 1.5f;
        const auto airLevel = air->load() / 100.0f * 0.5f;
        const auto baseCutoff = cutoff->load();
        const auto q = 0.6f + resonance->load() / 100.0f * 5.0f;
        const auto motionDepth = motion->load() / 100.0f * 2.0f;      // Oktaven
        const auto morphInc = 0.11f / sr, filterInc = 0.07f / sr;

        std::array<float, maxUnison> incA {}, incB {}, gainL {}, gainR {};
        const auto norm = 1.0f / std::sqrt ((float) n);
        for (int k = 0; k < n; ++k)
        {
            const auto pos = n == 1 ? 0.0f : (float) k / (float) (n - 1) * 2.0f - 1.0f;
            const auto ratio = std::pow (2.0f, pos * maxCents / 1200.0f);
            incA[(size_t) k] = freq * ratio / sr;
            incB[(size_t) k] = freqB / ratio / sr;      // B gegenlaeufig verstimmt -> breiter
            const auto angle = (pos * juce::jmin (1.0f, 0.3f + d) + 1.0f) * juce::MathConstants<float>::pi * 0.25f;
            gainL[(size_t) k] = std::cos (angle) * norm * 1.41f;
            gainR[(size_t) k] = std::sin (angle) * norm * 1.41f;
        }

        airFilter.set (juce::jmin (sr * 0.45f, 6000.0f), 0.7f, sr);
        const auto& bank = WavetableBank::get();
        const bool stereo = out.getNumChannels() > 1;

        for (int i = 0; i < num; ++i)
        {
            const auto lfo = std::sin (juce::MathConstants<float>::twoPi * morphPhase);
            morphPhase += morphInc; if (morphPhase >= 1.0f) morphPhase -= 1.0f;
            const auto pa = basePosA + morphDepth * lfo;
            const auto pb = basePosB - morphDepth * lfo;

            if ((i & 15) == 0)
            {
                const auto flfo = std::sin (juce::MathConstants<float>::twoPi * filterPhase);
                const auto c = juce::jlimit (40.0f, sr * 0.45f, baseCutoff * std::pow (2.0f, motionDepth * flfo));
                for (auto& f : filters) f.set (c, q, sr);
            }
            filterPhase += filterInc; if (filterPhase >= 1.0f) filterPhase -= 1.0f;

            float l = 0.0f, r = 0.0f;
            for (int k = 0; k < n; ++k)
            {
                const auto s = gA * bank.lookup (oscA[(size_t) k], pa, incA[(size_t) k])
                             + gB * bank.lookup (oscB[(size_t) k], pb, incB[(size_t) k]);
                l += s * gainL[(size_t) k];
                r += s * gainR[(size_t) k];
                oscA[(size_t) k] += incA[(size_t) k]; if (oscA[(size_t) k] >= 1.0f) oscA[(size_t) k] -= 1.0f;
                oscB[(size_t) k] += incB[(size_t) k]; if (oscB[(size_t) k] >= 1.0f) oscB[(size_t) k] -= 1.0f;
            }

            airFilter.process (noise.next());
            const auto a = airLevel * airFilter.bp;
            filters[0].process (l + a);
            filters[1].process (r + a);

            const auto e = env.getNextSample() * level * 0.18f;
            if (stereo)
            {
                out.addSample (0, start + i, filters[0].lp * e);
                out.addSample (1, start + i, filters[1].lp * e);
            }
            else
            {
                out.addSample (0, start + i, 0.5f * (filters[0].lp + filters[1].lp) * e);
            }

            if (! env.isActive())
            {
                clearCurrentNote();
                break;
            }
        }
    }

private:
    void updateEnvelope()
    {
        juce::ADSR::Parameters p;
        p.attack  = attack->load() / 1000.0f;
        p.decay   = decay->load() / 1000.0f;
        p.sustain = sustain->load() / 100.0f;
        p.release = release->load() / 1000.0f;
        env.setParameters (p);
    }

    std::atomic<float> *posA, *posB, *tuneB, *balance, *morph, *air, *unison, *detune, *cutoff,
                       *resonance, *motion, *attack, *decay, *sustain, *release;
    std::array<float, maxUnison> oscA {}, oscB {};
    std::array<Svf, 2> filters;
    Svf airFilter;
    Noise noise;
    juce::Random rng;
    juce::ADSR env;
    float freq = 440.0f, level = 1.0f, morphPhase = 0.0f, filterPhase = 0.0f;
};

//==============================================================================
/** Halo Pad - Wavetable-Flaechen-Synthesizer (8 Stimmen) mit Chorus und Hall. */
class HaloPad : public apb::PluginBase
{
public:
    HaloPad()
    {
        WavetableBank::get(); // Tabellen schon beim Laden berechnen, nicht im Audio-Thread
        for (int i = 0; i < 8; ++i)
            synth.addVoice (new HaloVoice (*this, 0x9e3779b9u * (juce::uint32) (i + 1)));
        synth.addSound (new Sound());
    }

    void prepare (double sampleRate, int maxBlock) override
    {
        sr = sampleRate;
        synth.setCurrentPlaybackSampleRate (sampleRate);
        for (int i = 0; i < synth.getNumVoices(); ++i)
            if (auto* v = dynamic_cast<HaloVoice*> (synth.getVoice (i)))
                v->prepare (sampleRate);

        reverb.prepare (sampleRate);
        FdnReverb::Params p;
        p.size = 0.85f; p.sizeMultiplier = 1.3f; p.decaySeconds = 5.5f; p.dampingHz = 7000.0f; p.lowCutHz = 150.0f;
        p.diffusion = 0.8f; p.density = 0.9f; p.modDepth = 0.6f; p.modRate = 0.4f; p.width = 1.0f;
        reverb.setParams (p);
        for (auto& d : chorus) d.prepare ((int) std::ceil (0.05 * sampleRate));
        for (auto* v : { &inL, &inR, &wetL, &wetR, &spaceAmt }) v->assign ((size_t) maxBlock, 0.0f);

        space.reset (sampleRate, 0.05);
        volume.reset (sampleRate, 0.05);
        volume.setCurrentAndTargetValue (juce::Decibels::decibelsToGain (get ("volume")));
        resetState();
    }

    void resetState() override
    {
        synth.allNotesOff (0, false);
        reverb.reset();
        for (auto& d : chorus) d.clear();
        chorusPhase = 0.0f;
    }

    void process (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi) override
    {
        synth.renderNextBlock (buffer, midi, 0, buffer.getNumSamples());
        space.setTargetValue (get ("space") / 100.0f);
        volume.setTargetValue (juce::Decibels::decibelsToGain (get ("volume")));

        const int numCh = buffer.getNumChannels();
        auto* left = buffer.getWritePointer (0);
        auto* right = numCh > 1 ? buffer.getWritePointer (1) : nullptr;
        const int total = buffer.getNumSamples();
        const int chunk = (int) inL.size();
        const auto chorusInc = 0.35f / (float) sr;
        const auto baseDelay = (float) (0.012 * sr), depth = (float) (0.004 * sr);

        for (int startIdx = 0; startIdx < total; startIdx += chunk)
        {
            const int n = juce::jmin (chunk, total - startIdx);
            float* l = left + startIdx;
            float* r = right != nullptr ? right + startIdx : nullptr;

            // Chorus: zwei gegenlaeufig modulierte Verzoegerungen
            for (int i = 0; i < n; ++i)
            {
                const auto sp = space.getNextValue();
                const auto inLs = l[i], inRs = r != nullptr ? r[i] : l[i];
                chorus[0].push (inLs);
                chorus[1].push (inRs);
                const auto ph = juce::MathConstants<float>::twoPi * chorusPhase;
                chorusPhase += chorusInc; if (chorusPhase >= 1.0f) chorusPhase -= 1.0f;
                const auto cl = chorus[0].readFrac (baseDelay + depth * std::sin (ph));
                const auto cr = chorus[1].readFrac (baseDelay + depth * std::cos (ph));
                const auto cm = juce::jmin (0.5f, sp * 1.2f);
                inL[(size_t) i] = inLs + cm * (cl - inLs * 0.3f);
                inR[(size_t) i] = inRs + cm * (cr - inRs * 0.3f);
                spaceAmt[(size_t) i] = sp;
            }

            reverb.process (inL.data(), inR.data(), wetL.data(), wetR.data(), n);

            for (int i = 0; i < n; ++i)
            {
                const auto sp = spaceAmt[(size_t) i];
                const auto g = volume.getNextValue();
                const auto outL = inL[(size_t) i] * (1.0f - 0.4f * sp) + 0.9f * sp * wetL[(size_t) i];
                const auto outR = inR[(size_t) i] * (1.0f - 0.4f * sp) + 0.9f * sp * wetR[(size_t) i];
                if (r != nullptr)
                {
                    l[i] = std::tanh (outL * g);
                    r[i] = std::tanh (outR * g);
                }
                else
                {
                    l[i] = std::tanh (0.5f * (outL + outR) * g);
                }
            }
        }
    }

private:
    double sr = 44100.0;
    juce::Synthesiser synth;
    FdnReverb reverb;
    std::array<DelayLine, 2> chorus;
    std::vector<float> inL, inR, wetL, wetR, spaceAmt;
    float chorusPhase = 0.0f;
    juce::SmoothedValue<float> space, volume;
};

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new HaloPad();
}
