#include "PluginBase.h"
#include "dsp/Biquad.h"
#include "dsp/Dynamics.h"
#include "dsp/FdnReverb.h"
#include "dsp/Svf.h"

using namespace apb::dsp;

/**
    Vox Chain - Vocal-Kette:
    Gate -> Low Cut -> EQ (Body/Presence/Air) -> Kompressor -> De-Esser -> Saettigung (2x OS)
    -> + Ping-Pong-Delay und Plate-Hall (Sends) -> Output.
*/
class VoxChain : public apb::PluginBase
{
public:
    void prepare (double sampleRate, int maxBlock) override
    {
        sr = sampleRate;
        oversampling = std::make_unique<juce::dsp::Oversampling<float>> (
            2, 1, juce::dsp::Oversampling<float>::filterHalfBandPolyphaseIIR, true, true);
        oversampling->initProcessing ((size_t) maxBlock);
        setLatencySamples (juce::roundToInt (oversampling->getLatencyInSamples()));

        reverb.prepare (sampleRate);
        apb::dsp::FdnReverb::Params p;
        p.size = 0.45f; p.sizeMultiplier = 0.7f; p.decaySeconds = 1.7f; p.dampingHz = 9000.0f; p.lowCutHz = 220.0f;
        p.diffusion = 0.85f; p.density = 0.95f; p.modDepth = 0.2f; p.modRate = 0.6f; p.width = 1.0f;
        reverb.setParams (p);

        for (auto& d : delayLines) d.prepare ((int) std::ceil (2.2 * sampleRate));
        for (auto* v : { &inL, &inR, &wetL, &wetR }) v->assign ((size_t) maxBlock, 0.0f);

        compFollower.set (5.0f, 110.0f, sampleRate);
        essFollower.set (0.5f, 50.0f, sampleRate);
        gateFollower.set (0.5f, 60.0f, sampleRate);
        gateOpen = timeCoeff (1.0f, sampleRate);
        gateClose = timeCoeff (120.0f, sampleRate);
        delaySend.reset (sampleRate, 0.05);
        reverbSend.reset (sampleRate, 0.05);
        outGain.reset (sampleRate, 0.05);
        delayTime.reset (sampleRate, 0.3);
        resetState();
    }

    void resetState() override
    {
        if (oversampling) oversampling->reset();
        reverb.reset();
        for (auto& d : delayLines) d.clear();
        lowCut.reset(); body.reset(); presence.reset(); air.reset(); essDetect.reset();
        for (auto& f : essSplit) f.reset();
        for (auto& f : fbHp) f.reset();
        for (auto& f : fbLp) f.reset();
        compFollower.reset(); essFollower.reset(); gateFollower.reset();
        gateGain = 1.0f; gateIsOpen = true;
    }

    void process (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&) override
    {
        const int numCh = juce::jmin (2, buffer.getNumChannels());
        const int n = buffer.getNumSamples();

        // --- Parameter (einmal pro Block)
        lowCut.set (true, sr, get ("lowcut"), 1);
        body.set (Biquad::Type::bell, sr, 200.0, 0.8, get ("body"));
        presence.set (Biquad::Type::bell, sr, 4000.0, 0.9, get ("presence"));
        air.set (Biquad::Type::highShelf, sr, 12000.0, 0.707, get ("air"));
        for (auto& f : essSplit) f.set (4500.0f, (float) sr);
        essDetect.set (Biquad::Type::highpass, sr, 5500.0, 0.707);

        const auto gateThr = get ("gate");
        const bool gateOn = gateThr > -79.5f;
        const auto amt = get ("comp") / 100.0f;
        const auto thr = -12.0f - 24.0f * amt, ratio = 1.5f + 4.5f * amt;
        const auto makeup = dbToGain (amt > 0.0f ? 0.6f * compressorGainReduction (-6.0f, thr, ratio, 6.0f) : 0.0f);
        const auto ess = get ("deess") / 100.0f;
        const auto essThr = -16.0f - 24.0f * ess;
        const auto warmth = get ("warmth") / 100.0f;

        float maxGr = 0.0f;

        // --- Stufe 1: Gate, Filter, EQ, Kompressor, De-Esser
        for (int i = 0; i < n; ++i)
        {
            float level = 0.0f;
            for (int ch = 0; ch < numCh; ++ch)
                level = juce::jmax (level, std::abs (buffer.getSample (ch, i)));

            // Gate mit Hysterese, schliesst auf -40 dB
            if (gateOn)
            {
                const auto envDb = gainToDb (gateFollower.process (level));
                if (envDb > gateThr)              gateIsOpen = true;
                else if (envDb < gateThr - 4.0f)  gateIsOpen = false;
                const auto target = gateIsOpen ? 1.0f : 0.01f;
                gateGain = target + (target > gateGain ? gateOpen : gateClose) * (gateGain - target);
            }
            else
            {
                gateGain = 1.0f;
            }

            std::array<float, 2> x {};
            float compLevel = 0.0f, essLevel = 0.0f;
            for (int ch = 0; ch < numCh; ++ch)
            {
                auto v = buffer.getSample (ch, i) * gateGain;
                v = lowCut.process (v, ch);
                v = body.process (v, ch);
                v = presence.process (v, ch);
                v = air.process (v, ch);
                x[(size_t) ch] = v;
                compLevel = juce::jmax (compLevel, std::abs (v));
            }

            // Kompressor (gekoppelt)
            float compGain = 1.0f;
            if (amt > 0.0f)
            {
                const auto gr = compressorGainReduction (gainToDb (compFollower.process (compLevel)), thr, ratio, 6.0f);
                compGain = dbToGain (-gr) * makeup;
                maxGr = juce::jmax (maxGr, gr);
            }

            for (int ch = 0; ch < numCh; ++ch)
            {
                x[(size_t) ch] *= compGain;
                essLevel = juce::jmax (essLevel, std::abs (essDetect.process (x[(size_t) ch], ch)));
            }

            // De-Esser: dynamisches High-Shelf (1. Ordnung, x - hp + hp * g ist immer monoton und bei g = 1 verlustfrei)
            float essGain = 1.0f;
            if (ess > 0.0f)
            {
                const auto over = gainToDb (essFollower.process (essLevel)) - essThr;
                const auto red = over > 0.0f ? juce::jmin (14.0f, over * 0.8f) : 0.0f;
                essGain = dbToGain (-red);
                maxGr = juce::jmax (maxGr, red);
            }
            for (int ch = 0; ch < numCh; ++ch)
            {
                const auto hp = essSplit[(size_t) ch].highpass (x[(size_t) ch]);
                buffer.setSample (ch, i, x[(size_t) ch] - hp + hp * essGain);
            }
        }

        // --- Stufe 2: Saettigung mit 2x Oversampling (immer aktiv -> konstante Latenz)
        {
            juce::dsp::AudioBlock<float> block (buffer.getArrayOfWritePointers(), (size_t) numCh, (size_t) n);
            auto os = oversampling->processSamplesUp (block);
            const auto drive = 1.0f + 4.0f * warmth;
            for (size_t ch = 0; ch < os.getNumChannels(); ++ch)
            {
                auto* d = os.getChannelPointer (ch);
                for (size_t i = 0; i < os.getNumSamples(); ++i)
                    d[i] += warmth * (std::tanh (d[i] * drive) / drive - d[i]);
            }
            oversampling->processSamplesDown (block);
        }

        // --- Stufe 3: Delay- und Hall-Send
        static constexpr double beats[] = { 0.5, 1.0, 0.75, 2.0 };
        delayTime.setTargetValue ((float) (beats[juce::jlimit (0, 3, getChoice ("delaytime"))] * 60.0 / getHostBpm() * sr));
        delaySend.setTargetValue (get ("delay") / 100.0f * 0.6f);
        reverbSend.setTargetValue (get ("reverb") / 100.0f * 0.7f);
        outGain.setTargetValue (juce::Decibels::decibelsToGain (get ("output")));
        for (auto& f : fbHp) f.set (250.0f, (float) sr);
        for (auto& f : fbLp) f.set (5000.0f, (float) sr);

        const int chunk = (int) inL.size();
        for (int start = 0; start < n; start += chunk)
        {
            const int len = juce::jmin (chunk, n - start);
            for (int i = 0; i < len; ++i)
            {
                inL[(size_t) i] = buffer.getSample (0, start + i);
                inR[(size_t) i] = buffer.getSample (numCh > 1 ? 1 : 0, start + i);
            }
            reverb.process (inL.data(), inR.data(), wetL.data(), wetR.data(), len);

            for (int i = 0; i < len; ++i)
            {
                const auto l = inL[(size_t) i], r = inR[(size_t) i];
                const auto dt = delayTime.getNextValue();

                // Ping-Pong: links -> rechts -> links ...
                const auto dl = delayLines[0].readFrac (dt), dr = delayLines[1].readFrac (dt);
                delayLines[0].push (0.5f * (l + r) + 0.45f * std::tanh (fbLp[0].lowpass (fbHp[0].highpass (dr))));
                delayLines[1].push (0.45f * std::tanh (fbLp[1].lowpass (fbHp[1].highpass (dl))));

                const auto ds = delaySend.getNextValue(), rs = reverbSend.getNextValue(), g = outGain.getNextValue();
                const auto outL = l + ds * dl + rs * wetL[(size_t) i];
                const auto outR = r + ds * dr + rs * wetR[(size_t) i];
                if (numCh > 1)
                {
                    buffer.setSample (0, start + i, outL * g);
                    buffer.setSample (1, start + i, outR * g);
                }
                else
                {
                    buffer.setSample (0, start + i, 0.5f * (outL + outR) * g);
                }
            }
        }

        setGainReduction (maxGr);
    }

private:
    double sr = 44100.0;
    std::unique_ptr<juce::dsp::Oversampling<float>> oversampling;
    FdnReverb reverb;
    std::array<DelayLine, 2> delayLines;
    std::array<OnePole, 2> fbHp, fbLp;
    std::vector<float> inL, inR, wetL, wetR;

    ButterworthCut lowCut;
    Biquad body, presence, air, essDetect;
    std::array<OnePole, 2> essSplit;
    EnvelopeFollower compFollower, essFollower, gateFollower;
    float gateGain = 1.0f, gateOpen = 0.0f, gateClose = 0.0f;
    bool gateIsOpen = true;

    juce::SmoothedValue<float> delaySend, reverbSend, delayTime;
    juce::SmoothedValue<float, juce::ValueSmoothingTypes::Multiplicative> outGain { 1.0f };
};

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new VoxChain();
}
