#include "PluginBase.h"
#include "dsp/Dynamics.h"
#include "dsp/Svf.h"

using namespace apb::dsp;

/**
    Punch Comp - Feed-forward-Kompressor im dB-Bereich.
    Steuersignal (eigenes Signal oder Sidechain) -> Hochpass -> Pegel in dB -> Kennlinie
    -> Glaettung der Pegelreduktion mit Attack/Release -> Verstaerkung auf alle Kanaele (gekoppelt).
*/
class PunchComp : public apb::PluginBase
{
public:
    void prepare (double sampleRate, int) override
    {
        sr = sampleRate;
        makeupGain.reset (sampleRate, 0.05);
        mixValue.reset (sampleRate, 0.05);
        resetState();
    }

    void resetState() override
    {
        for (auto& f : scFilter) f.reset();
        grDb = 0.0f;
        rmsState = 0.0f;
        makeupGain.setCurrentAndTargetValue (dbToGain (makeupTargetDb())); // kein Nachlaufen nach Preset-Wechsel
    }

    void process (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&) override
    {
        const int mode = getChoice ("mode");
        const auto threshold = get ("threshold");
        const auto ratio = get ("ratio");
        const auto knee = get ("knee");
        auto attackMs = get ("attack");
        const auto releaseMs = get ("release");
        if (mode == 1) attackMs = juce::jmax (attackMs, 5.0f);   // Opto: nie ganz schnell

        const auto attCoeff = timeCoeff (attackMs, sr);
        const auto rmsCoeff = timeCoeff (8.0f, sr);

        for (auto& f : scFilter) f.set (get ("schp"), (float) sr);

        makeupGain.setTargetValue (dbToGain (makeupTargetDb()));
        mixValue.setTargetValue (get ("mix") / 100.0f);

        const auto* sc = getBool ("extsc") ? getSidechain() : nullptr;
        const int numCh = buffer.getNumChannels();
        const int numSc = sc != nullptr ? sc->getNumChannels() : 0;
        const auto& det = numSc > 0 ? *sc : buffer;
        const int numDet = juce::jmin (2, numSc > 0 ? numSc : numCh);

        float maxGr = 0.0f;
        for (int i = 0; i < buffer.getNumSamples(); ++i)
        {
            // gekoppeltes Steuersignal: lautester Kanal nach dem Hochpass
            float level = 0.0f;
            for (int ch = 0; ch < numDet; ++ch)
                level = juce::jmax (level, std::abs (scFilter[(size_t) ch].highpass (det.getSample (ch, i))));

            if (mode == 2) // Vintage: kurzer RMS-Detektor (runder, "atmet" mehr)
            {
                rmsState = level * level + rmsCoeff * (rmsState - level * level);
                level = std::sqrt (rmsState) * 1.41f;
            }

            const auto target = compressorGainReduction (gainToDb (level), threshold, ratio, knee);

            float relMs = releaseMs;
            if (mode == 1) relMs *= 1.0f + grDb / 6.0f; // Opto: starke Kompression laesst langsamer los
            const auto coeff = target > grDb ? attCoeff : timeCoeff (relMs, sr);
            grDb = target + coeff * (grDb - target);
            maxGr = juce::jmax (maxGr, grDb);

            const auto g = dbToGain (-grDb) * makeupGain.getNextValue();
            const auto mix = mixValue.getNextValue();

            for (int ch = 0; ch < numCh; ++ch)
            {
                auto* d = buffer.getWritePointer (ch);
                const auto dry = d[i];
                auto wet = dry * g;
                if (mode == 2)
                    wet = std::tanh (wet * 1.15f) / 1.15f; // leichte Roehrenfaerbung
                d[i] = dry + mix * (wet - dry);
            }
        }

        setGainReduction (maxGr);
    }

private:
    /** Makeup in dB; Auto-Makeup gleicht etwa die halbe Reduktion bei 0 dBFS aus (max. 18 dB). */
    float makeupTargetDb() const
    {
        auto db = get ("makeup");
        if (getBool ("automakeup"))
            db += juce::jmin (18.0f, 0.5f * compressorGainReduction (0.0f, get ("threshold"), get ("ratio"), get ("knee")));
        return db;
    }

    double sr = 44100.0;
    std::array<OnePole, 2> scFilter;
    float grDb = 0.0f, rmsState = 0.0f;
    juce::SmoothedValue<float, juce::ValueSmoothingTypes::Multiplicative> makeupGain { 1.0f };
    juce::SmoothedValue<float> mixValue { 1.0f };
};

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new PunchComp();
}
