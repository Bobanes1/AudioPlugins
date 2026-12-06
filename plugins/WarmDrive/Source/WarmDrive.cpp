#include "PluginBase.h"

/** Warm Drive - Saettigung mit 4x Oversampling. */
class WarmDrive : public apb::PluginBase
{
public:
    void prepare (double sampleRate, int maxBlock) override
    {
        const auto channels = (size_t) juce::jmax (1, getTotalNumOutputChannels());

        oversampling = std::make_unique<juce::dsp::Oversampling<float>> (
            channels, 2, juce::dsp::Oversampling<float>::filterHalfBandPolyphaseIIR, true, true);
        oversampling->initProcessing ((size_t) maxBlock);

        const auto latency = juce::roundToInt (oversampling->getLatencyInSamples());
        setLatencySamples (latency);

        juce::dsp::ProcessSpec spec { sampleRate, (juce::uint32) maxBlock, (juce::uint32) channels };
        mixer.prepare (spec);
        mixer.setMixingRule (juce::dsp::DryWetMixingRule::balanced);
        mixer.setWetLatency ((float) latency);

        toneFilter.prepare (spec);
        toneFilter.setType (juce::dsp::StateVariableTPTFilterType::lowpass);
        toneFilter.setResonance (0.65f);

        dcBlocker.prepare (spec);
        dcBlocker.setType (juce::dsp::FirstOrderTPTFilterType::highpass);
        dcBlocker.setCutoffFrequency (12.0f);

        const auto osRate = sampleRate * 4.0;
        driveGain.reset (osRate, 0.03);
        outputGain.reset (sampleRate, 0.03);
        driveGain.setCurrentAndTargetValue (juce::Decibels::decibelsToGain (get ("drive")));
        outputGain.setCurrentAndTargetValue (juce::Decibels::decibelsToGain (get ("output")));
    }

    void resetState() override
    {
        if (oversampling) oversampling->reset();
        mixer.reset();
        toneFilter.reset();
        dcBlocker.reset();
    }

    void process (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&) override
    {
        const auto character = getChoice ("character");
        driveGain.setTargetValue (juce::Decibels::decibelsToGain (get ("drive")));
        outputGain.setTargetValue (juce::Decibels::decibelsToGain (get ("output")));
        toneFilter.setCutoffFrequency (get ("tone"));
        mixer.setWetMixProportion (get ("mix") / 100.0f);

        juce::dsp::AudioBlock<float> block (buffer);
        mixer.pushDrySamples (block);

        // Saettigung im Oversampling-Bereich
        auto osBlock = oversampling->processSamplesUp (block);
        const auto numCh = osBlock.getNumChannels();
        const auto numSamples = osBlock.getNumSamples();

        for (size_t i = 0; i < numSamples; ++i)
        {
            const auto g = driveGain.getNextValue();
            const auto makeup = 1.0f / std::sqrt (g); // grobe Lautheitskompensation

            for (size_t ch = 0; ch < numCh; ++ch)
            {
                auto* d = osBlock.getChannelPointer (ch);
                d[i] = shape (d[i] * g, character) * juce::jmax (makeup, 0.25f);
            }
        }

        oversampling->processSamplesDown (block);

        juce::dsp::ProcessContextReplacing<float> ctx (block);
        dcBlocker.process (ctx);
        toneFilter.process (ctx);

        mixer.mixWetSamples (block);

        for (int i = 0; i < buffer.getNumSamples(); ++i)
        {
            const auto g = outputGain.getNextValue();
            for (int ch = 0; ch < buffer.getNumChannels(); ++ch)
                buffer.getWritePointer (ch)[i] *= g;
        }
    }

private:
    static float shape (float x, int character)
    {
        switch (character)
        {
            case 0: // Tube: asymmetrisch -> geradzahlige Obertoene
            {
                constexpr float bias = 0.25f;
                return (std::tanh (x + bias) - std::tanh (bias)) * 1.1f;
            }
            case 1: // Tape: weiche, symmetrische Kompression
                return x / std::sqrt (1.0f + x * x);
            default: // Fuzz: hart, fast rechteckig
            {
                const auto y = std::tanh (x * 3.0f);
                return juce::jlimit (-0.85f, 0.85f, y * 1.2f);
            }
        }
    }

    std::unique_ptr<juce::dsp::Oversampling<float>> oversampling;
    juce::dsp::DryWetMixer<float> mixer { 512 };
    juce::dsp::StateVariableTPTFilter<float> toneFilter;
    juce::dsp::FirstOrderTPTFilter<float> dcBlocker;
    juce::SmoothedValue<float, juce::ValueSmoothingTypes::Multiplicative> driveGain { 1.0f }, outputGain { 1.0f };
};

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new WarmDrive();
}
