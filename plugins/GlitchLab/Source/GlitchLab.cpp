#include "PluginBase.h"
#include "dsp/Svf.h"

using namespace apb::dsp;

/**
    Glitch Lab - taktgenaue Stutter-Effekte.
    Das Eingangssignal laeuft staendig in einen Ringpuffer (8 s). Ein Glitch (per Schalter oder
    per Zufall am Taktende) liest daraus: wiederholt, rueckwaerts, abbremsend oder zerhackt.
*/
class GlitchLab : public apb::PluginBase
{
public:
    enum Mode { repeat, reverse, tapeStop, tranceGate, randomMode };

    void prepare (double sampleRate, int) override
    {
        sr = sampleRate;
        const auto needed = (size_t) std::ceil (8.0 * sampleRate);
        size_t size = 1;
        while (size < needed) size <<= 1;
        for (auto& r : ring) r.assign (size, 0.0f);
        mask = (int64_t) size - 1;
        rampCoef = 1.0f - timeCoef (3.0f);
        outGain.reset (sampleRate, 0.05);
        resetState();
    }

    void resetState() override
    {
        for (auto& r : ring) std::fill (r.begin(), r.end(), 0.0f);
        for (auto& f : filters) f.reset();
        writeIdx = 0; t = 0; running = false; ramp = 0.0f;
        lastBar = -1; freePpq = 0.0; autoThisBar = false;
    }

    void process (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&) override
    {
        const int numCh = juce::jmin (2, buffer.getNumChannels());
        const int n = buffer.getNumSamples();

        const auto bps = getHostBpm() / 60.0 / sr;        // Beats pro Sample
        const auto samplesPerBeat = 1.0 / bps;
        double ppq = freePpq;
        if (auto hostPpq = getHostPpq(); hostPpq.has_value() && isHostPlaying())
            ppq = *hostPpq;
        freePpq = ppq + bps * n;

        static constexpr double rateBeats[] = { 1.0, 0.5, 0.25, 0.125, 0.0625 };
        static constexpr double lengthBeats[] = { 1.0, 2.0, 4.0 };
        const auto rateLen = juce::jmax (16.0, rateBeats[juce::jlimit (0, 4, getChoice ("rate"))] * samplesPerBeat);
        const auto lenBeats = lengthBeats[juce::jlimit (0, 2, getChoice ("length"))];
        const bool manual = getBool ("active");
        const auto autoProb = get ("auto") / 100.0f;
        const auto pitch = get ("pitch");
        const auto gate = get ("gate") / 100.0f;
        const auto filterAmt = get ("filter") / 100.0f;
        const auto mix = get ("mix") / 100.0f;
        outGain.setTargetValue (juce::Decibels::decibelsToGain (get ("output")));
        const auto fade = (float) (0.002 * sr);

        for (int i = 0; i < n; ++i)
        {
            // --- Takt-Logik (4/4): am Taktanfang entscheiden, ob am Taktende ein Glitch kommt
            const auto beat = ppq + bps * i;
            const auto bar = (int64_t) std::floor (beat / 4.0);
            if (bar != lastBar)
            {
                lastBar = bar;
                autoThisBar = autoProb > 0.0f && random.nextFloat() < autoProb;
            }
            const bool autoOn = autoThisBar && (beat - (double) bar * 4.0) >= 4.0 - lenBeats;
            const bool want = manual || autoOn;

            // --- Aufnahme
            float dry[2] {};
            for (int ch = 0; ch < 2; ++ch)
            {
                dry[ch] = buffer.getSample (juce::jmin (ch, numCh - 1), i);
                ring[(size_t) ch][(size_t) (writeIdx & mask)] = dry[ch];
            }

            // --- Start/Ende
            if (want && ! running)
            {
                running = true;
                t = 0;
                startIdx = writeIdx;
                sliceLen = rateLen;
                stopLen = lenBeats * samplesPerBeat;
                tapeRead = 0.0;
                activeMode = getChoice ("mode");
                if (activeMode == randomMode)
                    activeMode = random.nextInt (4);
                for (auto& f : filters) f.reset();
            }
            else if (! want && running)
            {
                running = false;
            }

            ramp += ((running ? 1.0f : 0.0f) - ramp) * rampCoef;
            if (! running && ramp < 1.0e-4f)
            {
                ramp = 0.0f;
                for (int ch = 0; ch < numCh; ++ch)
                    buffer.setSample (ch, i, dry[ch] * outGain.getCurrentValue());
                outGain.skip (1);
                ++writeIdx;
                continue;
            }

            // --- Glitch-Signal
            float wet[2] {};
            float amp = 1.0f;
            const auto L = sliceLen;
            const auto k = (int64_t) ((double) t / L);
            const auto pos = (double) t - (double) k * L;

            switch (activeMode)
            {
                case repeat:
                {
                    const auto speed = (double) juce::jlimit (0.25f, 4.0f, std::pow (2.0f, pitch * (float) k / 12.0f));
                    const auto off = std::fmod (pos * speed, L);
                    readBoth (startIdx + off, wet);
                    amp = gateEnvelope (pos, L, gate, fade, k > 0);
                    break;
                }
                case reverse:
                {
                    // spielt das jeweils vorige Stueck rueckwaerts (beim ersten das Stueck vor dem Ausloesen)
                    readBoth ((double) startIdx + (double) k * L - 1.0 - pos, wet);
                    amp = juce::jlimit (0.0f, 1.0f, (float) juce::jmin (pos, L - pos) / fade);
                    break;
                }
                case tapeStop:
                {
                    const auto p = juce::jmin (1.0, (double) t / juce::jmax (1.0, stopLen));
                    const auto speed = std::pow (1.0 - p, 1.4);
                    tapeRead += speed;
                    readBoth ((double) startIdx + tapeRead, wet);
                    amp = (float) juce::jmin (1.0, (1.0 - p) * 20.0);
                    break;
                }
                default: // Trance Gate: Live-Signal mit festem Rhythmus
                {
                    static constexpr bool pattern[] = { true, false, true, true, false, true, true, false };
                    wet[0] = dry[0]; wet[1] = dry[1];
                    amp = pattern[k & 7] ? gateEnvelope (pos, L, gate, fade, true) : 0.0f;
                    break;
                }
            }

            // --- Filter-Sweep ueber die Dauer des Glitches
            if (std::abs (filterAmt) > 0.01f)
            {
                if ((t & 31) == 0)
                {
                    const auto progress = (float) juce::jmin (1.0, (double) t / juce::jmax (1.0, lenBeats * samplesPerBeat));
                    const auto depth = std::abs (filterAmt) * progress;
                    const auto fc = filterAmt < 0.0f ? 20000.0f * std::pow (0.015f, depth)  // bis 300 Hz
                                                     : 20.0f * std::pow (150.0f, depth);    // bis 3 kHz
                    for (auto& f : filters) f.set (fc, 0.9f, (float) sr);
                }
                for (int ch = 0; ch < 2; ++ch)
                {
                    filters[(size_t) ch].process (wet[ch]);
                    wet[ch] = filterAmt < 0.0f ? filters[(size_t) ch].lp : filters[(size_t) ch].hp;
                }
            }

            const auto m = ramp * mix;
            const auto g = outGain.getNextValue();
            for (int ch = 0; ch < numCh; ++ch)
            {
                const auto w = numCh == 1 ? 0.5f * (wet[0] + wet[1]) : wet[ch];
                buffer.setSample (ch, i, (dry[ch] + (w * amp - dry[ch]) * m) * g);
            }

            ++t;
            ++writeIdx;
        }
    }

private:
    float timeCoef (float ms) const { return (float) std::exp (-1.0 / (0.001 * ms * sr)); }

    /** Lineare Interpolation im Ringpuffer an absoluter (gebrochener) Position. */
    void readBoth (double idx, float* out) const noexcept
    {
        idx = juce::jmin (idx, (double) writeIdx); // nie in die Zukunft lesen
        const auto i0 = (int64_t) std::floor (idx);
        const auto frac = (float) (idx - (double) i0);
        for (size_t ch = 0; ch < 2; ++ch)
        {
            const auto a = ring[ch][(size_t) (i0 & mask)];
            const auto b = ring[ch][(size_t) ((i0 + 1) & mask)];
            out[ch] = a + frac * (b - a);
        }
    }

    /** Hoerbarer Anteil gate eines Stuecks mit kurzen Blenden gegen Knackser. */
    static float gateEnvelope (double pos, double len, float gate, float fade, bool fadeIn) noexcept
    {
        const auto open = len * gate;
        if (pos >= open) return 0.0f;
        const auto f = juce::jmin ((double) fade, open * 0.25);
        auto a = juce::jmin (1.0, (open - pos) / f);
        if (fadeIn) a = juce::jmin (a, pos / f);
        return (float) juce::jmax (0.0, a);
    }

    double sr = 44100.0, freePpq = 0.0, sliceLen = 1000.0, stopLen = 1000.0, tapeRead = 0.0;
    std::array<std::vector<float>, 2> ring;
    std::array<Svf, 2> filters;
    int64_t mask = 0, writeIdx = 0, startIdx = 0, t = 0, lastBar = -1;
    int activeMode = 0;
    bool running = false, autoThisBar = false;
    float ramp = 0.0f, rampCoef = 0.01f;
    juce::Random random { 0x61697463 };
    juce::SmoothedValue<float, juce::ValueSmoothingTypes::Multiplicative> outGain { 1.0f };
};

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new GlitchLab();
}
