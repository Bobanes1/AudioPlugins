#include "PluginBase.h"
#include "dsp/FdnReverb.h"
#include "dsp/Oscillators.h"
#include "dsp/Svf.h"

using namespace apb::dsp;

/**
    Dust Box - Lo-Fi. Reihenfolge: Wow & Flutter (modulierte Verzoegerung) -> Sample-Rate-Reduktion
    (Sample & Hold) -> Bitcrusher -> Geraete-Filter -> Tone -> Knistern + Rauschen -> Mix.
    Der trockene Anteil wird um dieselbe Grundverzoegerung verschoben (als Latenz gemeldet).
*/
class DustBox : public apb::PluginBase
{
public:
    void prepare (double sampleRate, int) override
    {
        sr = (float) sampleRate;
        baseDelay = juce::roundToInt (0.008 * sampleRate);       // 8 ms Mitte der Leier-Verzoegerung
        for (auto& d : delay) d.prepare (baseDelay * 2 + 8);
        setLatencySamples (baseDelay - 1); // read(d) liegt d-1 Samples zurueck
        mixValue.reset (sampleRate, 0.05);
        outGain.reset (sampleRate, 0.05);
        resetState();
    }

    void resetState() override
    {
        for (auto& d : delay) d.clear();
        for (auto& c : chans) c = {};
        chans[0].noise.seed (0x1234567u);
        chans[1].noise.seed (0x7654321u);
        wowPhase = flutterPhase = 0.0f;
        holdPhase = 1.0f;
    }

    void process (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&) override
    {
        const auto bits = get ("bits");
        const auto levels = std::pow (2.0f, bits - 1.0f);
        const auto holdStep = 1.0f / juce::jmax (1.0f, get ("downsample"));
        const auto wobble = get ("wobble") / 100.0f;
        const auto crackle = get ("crackle") / 100.0f;
        const auto hiss = get ("hiss") / 100.0f;
        const int filter = getChoice ("filter");
        mixValue.setTargetValue (get ("mix") / 100.0f);
        outGain.setTargetValue (juce::Decibels::decibelsToGain (get ("output")));

        // Geraete-Filter: Hochpass + Tiefpass + leichte Resonanz
        static constexpr float hpHz[] = { 10.0f, 350.0f, 250.0f, 70.0f };
        static constexpr float lpHz[] = { 22000.0f, 3400.0f, 5000.0f, 6500.0f };
        static constexpr float qs[]   = { 0.707f, 1.2f, 1.0f, 0.8f };
        const auto toneHz = juce::jmin (get ("tone"), lpHz[filter]);

        // Knistern: Wahrscheinlichkeit pro Sample (unabhaengig von der Samplerate)
        const auto crackleProb = crackle * crackle * 60.0f / sr;
        const auto wowInc = juce::MathConstants<float>::twoPi * 0.6f / sr;
        const auto flutterInc = juce::MathConstants<float>::twoPi * 7.3f / sr;
        const auto wowDepth = wobble * 0.004f * sr;    // bis 4 ms
        const auto flutterDepth = wobble * 0.0004f * sr;

        const int numCh = juce::jmin (2, buffer.getNumChannels());
        for (int ch = 0; ch < numCh; ++ch)
        {
            auto& c = chans[(size_t) ch];
            c.hp.set (hpHz[filter], qs[filter], sr);
            c.lp.set (lpHz[filter], qs[filter], sr);
            c.tone.set (toneHz, 0.707f, sr);
            c.hissFilter.set (6000.0f, sr);
            c.crackleFilter.set (1500.0f, sr);
        }

        for (int i = 0; i < buffer.getNumSamples(); ++i)
        {
            wowPhase += wowInc;         if (wowPhase > juce::MathConstants<float>::twoPi) wowPhase -= juce::MathConstants<float>::twoPi;
            flutterPhase += flutterInc; if (flutterPhase > juce::MathConstants<float>::twoPi) flutterPhase -= juce::MathConstants<float>::twoPi;
            const auto mod = wowDepth * std::sin (wowPhase) + flutterDepth * std::sin (flutterPhase);
            const auto readPos = juce::jlimit (1.0f, (float) baseDelay * 2.0f, (float) baseDelay + mod);

            holdPhase += holdStep;
            const bool sampleNow = holdPhase >= 1.0f;
            if (sampleNow) holdPhase -= 1.0f;

            const auto mix = mixValue.getNextValue();
            const auto out = outGain.getNextValue();

            for (int ch = 0; ch < numCh; ++ch)
            {
                auto& c = chans[(size_t) ch];
                auto* d = buffer.getWritePointer (ch);
                delay[(size_t) ch].push (d[i]);
                const auto dry = delay[(size_t) ch].read (baseDelay);
                auto x = delay[(size_t) ch].readFrac (readPos);

                if (sampleNow) c.held = x;
                x = std::round (c.held * levels) / levels;

                if (filter > 0)
                {
                    c.hp.process (x);  x = c.hp.hp;
                    c.lp.process (x);  x = c.lp.lp;
                    if (filter == 3) x = std::tanh (x * 1.4f) / 1.4f;
                }
                c.tone.process (x); x = c.tone.lp;

                // Vinyl-Knistern: zufaellige, kurz abklingende Impulse
                if (crackle > 0.0f && (c.noise.next() * 0.5f + 0.5f) < crackleProb)
                {
                    const auto r = c.noise.next();
                    c.crackleEnv = 0.6f * r * r * r + (r > 0 ? 0.08f : -0.08f);
                }
                c.crackleEnv *= 0.82f;
                x += c.crackleFilter.highpass (c.crackleEnv) * crackle;
                x += c.hissFilter.lowpass (c.noise.next()) * hiss * 0.04f;

                d[i] = (dry + mix * (x - dry)) * out;
            }
        }

    }

private:
    struct Channel
    {
        Svf hp, lp, tone;
        OnePole hissFilter, crackleFilter;
        Noise noise;
        float held = 0.0f, crackleEnv = 0.0f;
    };

    float sr = 44100.0f;
    int baseDelay = 1;
    std::array<DelayLine, 2> delay;
    std::array<Channel, 2> chans;
    float wowPhase = 0.0f, flutterPhase = 0.0f, holdPhase = 1.0f;
    juce::SmoothedValue<float> mixValue { 1.0f };
    juce::SmoothedValue<float, juce::ValueSmoothingTypes::Multiplicative> outGain { 1.0f };
};

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new DustBox();
}
