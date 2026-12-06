#include "PluginBase.h"
#include "dsp/FdnReverb.h"

/** Aurora Verb - algorithmischer FDN-Hall mit vier Modi. */
class AuroraVerb : public apb::PluginBase
{
public:
    void prepare (double newSampleRate, int maxBlock) override
    {
        sampleRate = newSampleRate;
        reverb.prepare (sampleRate);
        for (auto& p : preDelay)
            p.prepare ((int) std::ceil (0.52 * sampleRate));

        wetL.assign ((size_t) maxBlock, 0.0f);
        wetR.assign ((size_t) maxBlock, 0.0f);
        inL.assign ((size_t) maxBlock, 0.0f);
        inR.assign ((size_t) maxBlock, 0.0f);

        preDelaySamples.reset (sampleRate, 0.2);
        preDelaySamples.setCurrentAndTargetValue (get ("predelay") * 0.001f * (float) sampleRate);
        mix.reset (sampleRate, 0.05);
        mix.setCurrentAndTargetValue (get ("mix") / 100.0f);
        outGain.reset (sampleRate, 0.05);
        outGain.setCurrentAndTargetValue (juce::Decibels::decibelsToGain (get ("output")));
        updateParams();
    }

    void resetState() override
    {
        reverb.reset();
        for (auto& p : preDelay) p.clear();
    }

    void process (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&) override
    {
        updateParams();
        preDelaySamples.setTargetValue (juce::jmax (1.0f, get ("predelay") * 0.001f * (float) sampleRate));
        mix.setTargetValue (get ("mix") / 100.0f);
        outGain.setTargetValue (juce::Decibels::decibelsToGain (get ("output")));

        auto* left  = buffer.getWritePointer (0);
        auto* right = buffer.getNumChannels() > 1 ? buffer.getWritePointer (1) : nullptr;
        const int total = buffer.getNumSamples();
        const int chunk = (int) wetL.size();

        // in Bloecken der vorbereiteten Groesse verarbeiten (falls der Host groessere Bloecke schickt)
        for (int start = 0; start < total; start += chunk)
            processChunk (left + start, right != nullptr ? right + start : nullptr, juce::jmin (chunk, total - start));
    }

private:
    void processChunk (float* l, float* r, int n)
    {
        // Pre-Delay
        for (int i = 0; i < n; ++i)
        {
            const auto d = preDelaySamples.getNextValue();
            preDelay[0].push (l[i]);
            preDelay[1].push (r != nullptr ? r[i] : l[i]);
            inL[(size_t) i] = preDelay[0].readFrac (d);
            inR[(size_t) i] = preDelay[1].readFrac (d);
        }

        reverb.process (inL.data(), inR.data(), wetL.data(), wetR.data(), n);

        for (int i = 0; i < n; ++i)
        {
            const auto m = mix.getNextValue();
            const auto g = outGain.getNextValue();
            const auto dry = std::cos (m * juce::MathConstants<float>::halfPi);
            const auto wet = std::sin (m * juce::MathConstants<float>::halfPi);

            if (r != nullptr)
            {
                l[i] = (l[i] * dry + wetL[(size_t) i] * wet) * g;
                r[i] = (r[i] * dry + wetR[(size_t) i] * wet) * g;
            }
            else
            {
                l[i] = (l[i] * dry + 0.5f * (wetL[(size_t) i] + wetR[(size_t) i]) * wet) * g;
            }
        }
    }

    void updateParams()
    {
        struct Mode { float sizeMul, density, modMul, minDiffusion, damping; };
        static constexpr Mode modes[] = {
            { 0.45f, 0.70f, 0.5f, 0.0f, 0.9f },   // Room
            { 1.00f, 0.55f, 1.0f, 0.0f, 1.0f },   // Hall
            { 0.70f, 0.95f, 0.6f, 0.8f, 1.2f },   // Plate (dicht und hell)
            { 1.80f, 1.00f, 2.5f, 0.6f, 0.8f },   // Nebula (riesig, schwebend)
        };
        const auto& m = modes[juce::jlimit (0, 3, getChoice ("mode"))];

        apb::dsp::FdnReverb::Params p;
        p.size           = get ("size") / 100.0f;
        p.sizeMultiplier = m.sizeMul;
        p.decaySeconds   = get ("decay");
        p.dampingHz      = juce::jmin (20000.0f, get ("damping") * m.damping);
        p.lowCutHz       = get ("lowcut");
        p.diffusion      = juce::jmax (m.minDiffusion, get ("diffusion") / 100.0f);
        p.density        = m.density;
        p.modDepth       = juce::jmin (1.0f, get ("moddepth") / 100.0f * m.modMul);
        p.modRate        = get ("modrate");
        p.width          = get ("width") / 100.0f;
        reverb.setParams (p);
    }

    double sampleRate = 44100.0;
    apb::dsp::FdnReverb reverb;
    std::array<apb::dsp::DelayLine, 2> preDelay;
    std::vector<float> inL, inR, wetL, wetR;
    juce::SmoothedValue<float> preDelaySamples, mix, outGain;
};

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new AuroraVerb();
}
