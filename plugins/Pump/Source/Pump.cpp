#include "PluginBase.h"
#include "dsp/Dynamics.h"

using namespace apb::dsp;

/**
    Pump - Volume-Shaper. Eine Lautstaerkekurve (0 = Zyklusbeginn, tiefste Stelle) laeuft
    entweder synchron zur Song-Position des Hosts oder wird von Schlaegen am Sidechain gestartet.
*/
class Pump : public apb::PluginBase
{
public:
    void prepare (double sampleRate, int) override
    {
        sr = sampleRate;
        mixValue.reset (sampleRate, 0.05);
        follower.set (0.5f, 60.0f, sampleRate);
        smoothCoeff = timeCoeff (1.5f, sampleRate); // gegen Klicks beim Absenken
        resetState();
    }

    void resetState() override
    {
        freePpq = 0.0;
        samplesSinceTrigger = 1 << 30;
        armed = true;
        follower.reset();
        smoothedGain = 1.0f;
    }

    void process (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&) override
    {
        static constexpr double beatsPerRate[] = { 4.0, 2.0, 1.0, 0.5, 0.25 };
        const auto periodBeats = beatsPerRate[juce::jlimit (0, 4, getChoice ("rate"))];
        const auto bpm = getHostBpm();
        const auto beatsPerSample = bpm / 60.0 / sr;
        const auto periodSamples = periodBeats / beatsPerSample;

        const int shape = getChoice ("shape");
        const auto depth = get ("depth") / 100.0f;
        const auto length = get ("length") / 100.0f;
        const auto phase = (double) get ("phase") / 100.0;
        const bool sidechainMode = getChoice ("trigger") == 1;
        const auto thresh = get ("scthresh");
        mixValue.setTargetValue (get ("mix") / 100.0f);

        // Song-Position: vom Host, sonst frei laufend (z.B. im Stillstand)
        double ppq = freePpq;
        if (auto hostPpq = getHostPpq(); hostPpq.has_value() && isHostPlaying())
            ppq = *hostPpq;
        freePpq = ppq + beatsPerSample * buffer.getNumSamples();

        const auto* sc = getSidechain();
        const auto& det = (sc != nullptr && sc->getNumChannels() > 0) ? *sc : buffer;
        const int numDet = juce::jmin (2, det.getNumChannels());
        const int numCh = buffer.getNumChannels();
        float minGain = 1.0f;

        for (int i = 0; i < buffer.getNumSamples(); ++i)
        {
            double pos; // 0..1 im Zyklus
            if (sidechainMode)
            {
                float level = 0.0f;
                for (int ch = 0; ch < numDet; ++ch)
                    level = juce::jmax (level, std::abs (det.getSample (ch, i)));
                const auto envDb = gainToDb (follower.process (level));

                if (armed && envDb > thresh)      { samplesSinceTrigger = 0; armed = false; }
                else if (envDb < thresh - 6.0f)   { armed = true; }

                pos = juce::jmin (1.0, (double) samplesSinceTrigger / periodSamples);
                if (samplesSinceTrigger < (1 << 30)) ++samplesSinceTrigger;
            }
            else
            {
                const auto p = (ppq + beatsPerSample * i) / periodBeats - phase;
                pos = p - std::floor (p);
            }

            const auto x = (float) pos / length;
            const auto target = x >= 1.0f ? 1.0f : 1.0f - depth * (1.0f - curve (x, shape));
            smoothedGain = target + smoothCoeff * (smoothedGain - target);
            minGain = juce::jmin (minGain, smoothedGain);

            const auto mix = mixValue.getNextValue();
            const auto g = 1.0f + mix * (smoothedGain - 1.0f);
            for (int ch = 0; ch < numCh; ++ch)
                buffer.getWritePointer (ch)[i] *= g;
        }

        setGainReduction (-gainToDb (minGain));
    }

private:
    /** Erholungskurve: 0 bei x=0 (ganz leise), 1 bei x=1 (volle Lautstaerke). */
    static float curve (float x, int shape) noexcept
    {
        switch (shape)
        {
            case 1:  { const auto r = 1.0f - x; return 1.0f - r * r * r; }        // Punchy: schnell zurueck
            case 2:  return x < 0.7f ? 0.0f : (x - 0.7f) / 0.3f;                  // Hard: lange unten
            case 3:  return 0.5f - 0.5f * std::cos (juce::MathConstants<float>::pi * x); // Sine
            default: return x * x * (3.0f - 2.0f * x);                             // Smooth
        }
    }

    double sr = 44100.0, freePpq = 0.0;
    int samplesSinceTrigger = 1 << 30;
    bool armed = true;
    EnvelopeFollower follower;
    float smoothCoeff = 0.0f, smoothedGain = 1.0f;
    juce::SmoothedValue<float> mixValue { 1.0f };
};

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new Pump();
}
