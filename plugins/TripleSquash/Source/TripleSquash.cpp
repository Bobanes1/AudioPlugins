#include "PluginBase.h"
#include "dsp/Dynamics.h"

using namespace apb::dsp;

/**
    Triple Squash - 3-Band-Kompressor (Linkwitz-Riley 4. Ordnung). Pro Band:
    Abwaertskompression oberhalb und Aufwaertskompression unterhalb fester Schwellen.
    Der trockene Anteil laeuft durch dieselbe Frequenzweiche (keine Phasen-Ausloeschung beim Mix).
*/
class TripleSquash : public apb::PluginBase
{
public:
    void prepare (double sampleRate, int maxBlock) override
    {
        sr = sampleRate;
        juce::dsp::ProcessSpec spec { sampleRate, (juce::uint32) maxBlock, 2 };
        split1.prepare (spec); split1.setType (juce::dsp::LinkwitzRileyFilterType::lowpass);
        split2.prepare (spec); split2.setType (juce::dsp::LinkwitzRileyFilterType::lowpass);
        allpass.prepare (spec); allpass.setType (juce::dsp::LinkwitzRileyFilterType::allpass);
        inGain.reset (sampleRate, 0.05);
        outGain.reset (sampleRate, 0.05);
        mixValue.reset (sampleRate, 0.05);
        for (auto& g : bandGain) g.reset (sampleRate, 0.05);
        resetState();
    }

    void resetState() override
    {
        split1.reset(); split2.reset(); allpass.reset();
        for (auto& b : bands) b.env = b.gainDb = 0.0f;
    }

    void process (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&) override
    {
        const auto depth = get ("depth") / 100.0f;
        const auto timeScale = get ("time") / 100.0f;
        const auto down = get ("downward") / 100.0f * depth;
        const auto up = get ("upward") / 100.0f * depth;

        const auto xlow = get ("xlow");
        const auto xhigh = juce::jmax (get ("xhigh"), xlow * 1.5f);
        split1.setCutoffFrequency (xlow);
        split2.setCutoffFrequency (xhigh);
        allpass.setCutoffFrequency (xhigh);

        inGain.setTargetValue (juce::Decibels::decibelsToGain (get ("ingain")));
        outGain.setTargetValue (juce::Decibels::decibelsToGain (get ("output")));
        mixValue.setTargetValue (get ("mix") / 100.0f);
        const float gainsDb[] = { get ("lowgain"), get ("midgain"), get ("highgain") };
        for (int b = 0; b < 3; ++b)
            bandGain[(size_t) b].setTargetValue (juce::Decibels::decibelsToGain (gainsDb[b]));

        // Zeiten pro Band (Bass langsamer, Hoehen schneller)
        static constexpr float attMs[] = { 40.0f, 15.0f, 6.0f };
        static constexpr float relMs[] = { 300.0f, 200.0f, 120.0f };
        std::array<float, 3> att {}, rel {};
        for (int b = 0; b < 3; ++b)
        {
            att[(size_t) b] = timeCoeff (attMs[b] * timeScale, sr);
            rel[(size_t) b] = timeCoeff (relMs[b] * timeScale, sr);
        }

        // Kennlinie: oberhalb -30 dB bis 30:1 nach unten, unterhalb -42 dB bis 4:1 nach oben (max. +30 dB)
        constexpr float downThr = -30.0f, upThr = -42.0f, maxBoost = 30.0f, floorDb = -90.0f;
        const auto downSlope = down * (1.0f - 1.0f / 30.0f);
        const auto upSlope = up * (1.0f - 1.0f / 4.0f);

        const int numCh = juce::jmin (2, buffer.getNumChannels());
        float maxGr = 0.0f;

        for (int i = 0; i < buffer.getNumSamples(); ++i)
        {
            const auto in = inGain.getNextValue();
            std::array<std::array<float, 3>, 2> split {};
            std::array<float, 3> level {};

            for (int ch = 0; ch < numCh; ++ch)
            {
                const auto x = buffer.getSample (ch, i) * in;
                float low, rest, mid, high;
                split1.processSample (ch, x, low, rest);
                split2.processSample (ch, rest, mid, high);
                low = allpass.processSample (ch, low); // Phasenabgleich zum Mitten/Hoehen-Pfad
                split[(size_t) ch] = { low, mid, high };
                for (int b = 0; b < 3; ++b)
                    level[(size_t) b] = juce::jmax (level[(size_t) b], std::abs (split[(size_t) ch][(size_t) b]));
            }

            std::array<float, 3> g {};
            for (int b = 0; b < 3; ++b)
            {
                auto& band = bands[(size_t) b];
                const auto l = level[(size_t) b];
                band.env = l + (l > band.env ? att[(size_t) b] : rel[(size_t) b]) * (band.env - l);
                const auto envDb = gainToDb (band.env);

                float targetDb = 0.0f;
                if (envDb > downThr)
                    targetDb = -(envDb - downThr) * downSlope;
                else if (envDb < upThr && envDb > floorDb) // Stille nicht hochziehen
                    targetDb = juce::jmin (maxBoost * up, (upThr - envDb) * upSlope)
                               * juce::jlimit (0.0f, 1.0f, (envDb - floorDb) / 20.0f);

                band.gainDb = targetDb; // Glaettung erfolgt bereits im Huellkurven-Folger
                maxGr = juce::jmax (maxGr, -targetDb);
                g[(size_t) b] = dbToGain (targetDb) * bandGain[(size_t) b].getNextValue();
            }

            const auto mix = mixValue.getNextValue();
            const auto out = outGain.getNextValue();
            for (int ch = 0; ch < numCh; ++ch)
            {
                float y = 0.0f;
                for (int b = 0; b < 3; ++b)
                    y += split[(size_t) ch][(size_t) b] * (1.0f + mix * (g[(size_t) b] - 1.0f));
                buffer.setSample (ch, i, y * out);
            }
        }

        setGainReduction (maxGr);
    }

private:
    struct Band { float env = 0.0f, gainDb = 0.0f; };

    double sr = 44100.0;
    juce::dsp::LinkwitzRileyFilter<float> split1, split2, allpass;
    std::array<Band, 3> bands;
    std::array<juce::SmoothedValue<float, juce::ValueSmoothingTypes::Multiplicative>, 3> bandGain;
    juce::SmoothedValue<float, juce::ValueSmoothingTypes::Multiplicative> inGain { 1.0f }, outGain { 1.0f };
    juce::SmoothedValue<float> mixValue { 1.0f };
};

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new TripleSquash();
}
