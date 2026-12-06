#include "PluginBase.h"

/** Echo Space - Stereo-Delay mit Sync, Ping-Pong, Filter und Modulation. */
class EchoSpace : public apb::PluginBase
{
public:
    void prepare (double newSampleRate, int maxBlock) override
    {
        sampleRate = newSampleRate;
        const auto maxSamples = (int) std::ceil (sampleRate * 4.1) + 4; // bis 4 s (1/2 bei 30 BPM)
        delayBuffer.setSize (2, maxSamples);
        delayBuffer.clear();
        writePos = 0;

        for (auto& f : toneFilters)
        {
            f.prepare ({ sampleRate, (juce::uint32) maxBlock, 1 });
            f.setType (juce::dsp::FirstOrderTPTFilterType::lowpass);
        }
        for (auto& f : lowCut)
        {
            f.prepare ({ sampleRate, (juce::uint32) maxBlock, 1 });
            f.setType (juce::dsp::FirstOrderTPTFilterType::highpass);
            f.setCutoffFrequency (80.0f);
        }

        delaySamples.reset (sampleRate, 0.25);
        delaySamples.setCurrentAndTargetValue (targetDelaySamples());
        feedback.reset (sampleRate, 0.05);
        mix.reset (sampleRate, 0.05);
        lfoPhase = 0.0;
    }

    void resetState() override
    {
        delayBuffer.clear();
        for (auto& f : toneFilters) f.reset();
        for (auto& f : lowCut) f.reset();
    }

    void process (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&) override
    {
        delaySamples.setTargetValue (targetDelaySamples());
        feedback.setTargetValue (get ("feedback") / 100.0f);
        mix.setTargetValue (get ("mix") / 100.0f);
        for (auto& f : toneFilters)
            f.setCutoffFrequency (get ("tone"));

        const bool pingPong = getBool ("pingpong");
        const auto modDepth = get ("modulation") / 100.0f * 0.004f * (float) sampleRate; // bis ca. 4 ms
        const auto lfoInc = juce::MathConstants<double>::twoPi * 0.6 / sampleRate;

        const int numCh = buffer.getNumChannels();
        const int size = delayBuffer.getNumSamples();
        auto* left  = buffer.getWritePointer (0);
        auto* right = numCh > 1 ? buffer.getWritePointer (1) : nullptr;
        auto* dl = delayBuffer.getWritePointer (0);
        auto* dr = delayBuffer.getWritePointer (1);

        for (int i = 0; i < buffer.getNumSamples(); ++i)
        {
            const auto inL = left[i];
            const auto inR = right != nullptr ? right[i] : inL;

            lfoPhase += lfoInc;
            if (lfoPhase > juce::MathConstants<double>::twoPi)
                lfoPhase -= juce::MathConstants<double>::twoPi;

            const auto d   = delaySamples.getNextValue();
            const auto mod = (float) std::sin (lfoPhase) * modDepth;

            auto wetL = read (dl, size, d + mod);
            auto wetR = read (dr, size, d - mod);

            const auto fb = feedback.getNextValue();
            wetL = lowCut[0].processSample (0, toneFilters[0].processSample (0, wetL));
            wetR = lowCut[1].processSample (0, toneFilters[1].processSample (0, wetR));

            float writeL, writeR;
            if (pingPong)
            {
                // Mono-Eingang in den linken Kanal, Feedback ueberkreuz
                writeL = 0.5f * (inL + inR) + wetR * fb;
                writeR = wetL * fb;
            }
            else
            {
                writeL = inL + wetL * fb;
                writeR = inR + wetR * fb;
            }

            // sanftes Begrenzen, damit hohes Feedback nicht explodiert
            dl[writePos] = std::tanh (writeL);
            dr[writePos] = std::tanh (writeR);
            writePos = (writePos + 1) % size;

            const auto m = mix.getNextValue();
            const auto dryGain = std::cos (m * juce::MathConstants<float>::halfPi);
            const auto wetGain = std::sin (m * juce::MathConstants<float>::halfPi);

            if (right != nullptr)
            {
                left[i]  = inL * dryGain + wetL * wetGain;
                right[i] = inR * dryGain + wetR * wetGain;
            }
            else
            {
                left[i] = inL * dryGain + 0.5f * (wetL + wetR) * wetGain;
            }
        }
    }

private:
    float targetDelaySamples() const
    {
        double ms = get ("time");

        if (getBool ("sync"))
        {
            static constexpr double beats[] = { 2.0, 1.0, 1.5, 2.0 / 3.0, 0.5, 0.75, 1.0 / 3.0, 0.25 };
            const auto idx = juce::jlimit (0, 7, getChoice ("division"));
            ms = 60000.0 / getHostBpm() * beats[idx];
        }

        const auto maxDelay = (double) delayBuffer.getNumSamples() - 4.0;
        return (float) juce::jlimit (1.0, juce::jmax (1.0, maxDelay), ms * 0.001 * sampleRate);
    }

    float read (const float* data, int size, float delay) const
    {
        auto pos = (float) writePos - juce::jmax (1.0f, delay);
        while (pos < 0.0f) pos += (float) size;
        const auto i0 = (int) pos;
        const auto frac = pos - (float) i0;
        const auto a = data[i0 % size];
        const auto b = data[(i0 + 1) % size];
        return a + frac * (b - a);
    }

    double sampleRate = 44100.0;
    juce::AudioBuffer<float> delayBuffer;
    int writePos = 0;
    double lfoPhase = 0.0;
    juce::SmoothedValue<float> delaySamples, feedback, mix;
    std::array<juce::dsp::FirstOrderTPTFilter<float>, 2> toneFilters, lowCut;
};

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new EchoSpace();
}
