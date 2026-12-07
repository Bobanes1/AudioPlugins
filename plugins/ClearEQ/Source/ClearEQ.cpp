#include "PluginBase.h"
#include "dsp/Biquad.h"

using apb::dsp::Biquad;
using apb::dsp::ButterworthCut;

/**
    Clear EQ - 7-Band-EQ. Die Koeffizienten werden alle 32 Samples aus geglaetteten Parametern
    neu berechnet (kein "Zippern" beim Drehen). Kurve fuer die Anzeige kommt aus getResponseDb().
*/
class ClearEQ : public apb::PluginBase
{
public:
    void prepare (double sampleRate, int) override
    {
        sr = sampleRate;
        resetSmoothers (sampleRate);
        resetState();
    }

    void resetState() override
    {
        lowCut.reset(); highCut.reset();
        for (auto& b : bands) b.reset();
        snapSmoothers();
    }

    void process (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&) override
    {
        setTargets();
        const int lcSlope = getChoice ("lcslope"), hcSlope = getChoice ("hcslope");
        const int numCh = juce::jmin (2, buffer.getNumChannels());
        const int n = buffer.getNumSamples();

        for (int start = 0; start < n; start += chunk)
        {
            const int len = juce::jmin (chunk, n - start);
            skipSmoothers (len);
            updateFilters (lcSlope, hcSlope);

            for (int ch = 0; ch < numCh; ++ch)
            {
                auto* d = buffer.getWritePointer (ch, start);
                for (int i = 0; i < len; ++i)
                {
                    auto x = d[i];
                    if (lcSlope > 0) x = lowCut.process (x, ch);
                    for (auto& b : bands) x = b.process (x, ch);
                    if (hcSlope > 0) x = highCut.process (x, ch);
                    d[i] = x * outGain;
                }
            }
        }
    }

    /** Frequenzgang aus den aktuellen (ungeglaetteten) Parametern. */
    float getResponseDb (float hz) const override
    {
        const auto rate = getCurrentSampleRate() > 0 ? getCurrentSampleRate() : 48000.0;
        float db = get ("output");

        if (const int s = getChoice ("lcslope"); s > 0)
        {
            ButterworthCut c; c.set (true, rate, get ("lcfreq"), s - 1);
            db += c.magnitudeDb (hz, rate);
        }
        if (const int s = getChoice ("hcslope"); s > 0)
        {
            ButterworthCut c; c.set (false, rate, get ("hcfreq"), s - 1);
            db += c.magnitudeDb (hz, rate);
        }

        Biquad b;
        b.set (Biquad::Type::lowShelf, rate, get ("lsfreq"), 0.707, get ("lsgain"));   db += b.magnitudeDb (hz, rate);
        b.set (Biquad::Type::bell, rate, get ("b1freq"), get ("b1q"), get ("b1gain"));   db += b.magnitudeDb (hz, rate);
        b.set (Biquad::Type::bell, rate, get ("b2freq"), get ("b2q"), get ("b2gain"));   db += b.magnitudeDb (hz, rate);
        b.set (Biquad::Type::bell, rate, get ("b3freq"), get ("b3q"), get ("b3gain"));   db += b.magnitudeDb (hz, rate);
        b.set (Biquad::Type::highShelf, rate, get ("hsfreq"), 0.707, get ("hsgain"));   db += b.magnitudeDb (hz, rate);
        return db;
    }

private:
    static constexpr int chunk = 32;

    // geglaettete Parameter: Frequenzen multiplikativ (gleichmaessig in Oktaven), Rest linear
    enum F { lcF, lsF, b1F, b2F, b3F, hsF, hcF, numF };
    enum L { lsG, b1G, b2G, b3G, hsG, b1Qi, b2Qi, b3Qi, outG, numL };
    static constexpr const char* freqIds[numF] = { "lcfreq", "lsfreq", "b1freq", "b2freq", "b3freq", "hsfreq", "hcfreq" };
    static constexpr const char* linIds[numL]  = { "lsgain", "b1gain", "b2gain", "b3gain", "hsgain", "b1q", "b2q", "b3q", "output" };

    void resetSmoothers (double rate)
    {
        for (auto& f : freqSm) f.reset (rate, 0.05);
        for (auto& l : linSm)  l.reset (rate, 0.05);
    }

    void setTargets()
    {
        for (int i = 0; i < numF; ++i) freqSm[(size_t) i].setTargetValue (get (freqIds[i]));
        for (int i = 0; i < numL; ++i) linSm[(size_t) i].setTargetValue (get (linIds[i]));
    }

    void skipSmoothers (int n)
    {
        for (auto& f : freqSm) f.skip (n);
        for (auto& l : linSm)  l.skip (n);
    }

    void snapSmoothers()
    {
        for (int i = 0; i < numF; ++i) freqSm[(size_t) i].setCurrentAndTargetValue (get (freqIds[i]));
        for (int i = 0; i < numL; ++i) linSm[(size_t) i].setCurrentAndTargetValue (get (linIds[i]));
        updateFilters (getChoice ("lcslope"), getChoice ("hcslope"));
    }

    float f (F i) const { return freqSm[(size_t) i].getCurrentValue(); }
    float l (L i) const { return linSm[(size_t) i].getCurrentValue(); }

    void updateFilters (int lcSlope, int hcSlope)
    {
        if (lcSlope > 0) lowCut.set (true, sr, f (lcF), lcSlope - 1);
        if (hcSlope > 0) highCut.set (false, sr, f (hcF), hcSlope - 1);
        bands[0].set (Biquad::Type::lowShelf,  sr, f (lsF), 0.707, l (lsG));
        bands[1].set (Biquad::Type::bell,      sr, f (b1F), l (b1Qi), l (b1G));
        bands[2].set (Biquad::Type::bell,      sr, f (b2F), l (b2Qi), l (b2G));
        bands[3].set (Biquad::Type::bell,      sr, f (b3F), l (b3Qi), l (b3G));
        bands[4].set (Biquad::Type::highShelf, sr, f (hsF), 0.707, l (hsG));
        outGain = juce::Decibels::decibelsToGain (l (outG));
    }

    double sr = 44100.0;
    ButterworthCut lowCut, highCut;
    std::array<Biquad, 5> bands;
    float outGain = 1.0f;
    std::array<juce::SmoothedValue<float, juce::ValueSmoothingTypes::Multiplicative>, numF> freqSm;
    std::array<juce::SmoothedValue<float>, numL> linSm;
};

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new ClearEQ();
}
