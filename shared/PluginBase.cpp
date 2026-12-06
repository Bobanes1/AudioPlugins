#include "PluginBase.h"
#include "GenericEditor.h"
#include "PluginSpec.h"   // pro Plugin generiert (cmake/PluginSpec.h.in)

namespace apb
{
    const juce::var& getSpec()
    {
        static const juce::var spec = juce::JSON::parse (juce::String::fromUTF8 (generated::pluginSpecJson));
        return spec;
    }

    namespace
    {
        bool specIsInstrument()
        {
            return getSpec().getProperty ("type", "effect").toString() == "instrument";
        }

        juce::String formatValue (float value, float range, const juce::String& unit)
        {
            const int decimals = range >= 100.0f ? 0 : (range >= 10.0f ? 1 : 2);
            auto text = juce::String (value, decimals);

            if (unit == "Hz" && value >= 1000.0f)
                return juce::String (value / 1000.0f, 2) + " kHz";
            if (unit == "ms" && value >= 1000.0f)
                return juce::String (value / 1000.0f, 2) + " s";

            return unit.isEmpty() ? text : text + " " + unit;
        }

        juce::AudioProcessorValueTreeState::ParameterLayout createLayout()
        {
            juce::AudioProcessorValueTreeState::ParameterLayout layout;

            if (auto* params = getSpec()["parameters"].getArray())
            {
                for (auto& p : *params)
                {
                    const auto id   = p["id"].toString();
                    const auto name = p.getProperty ("name", id).toString();
                    const auto type = p.getProperty ("type", "float").toString();
                    const auto pid  = juce::ParameterID { id, 1 };

                    if (type == "choice")
                    {
                        juce::StringArray choices;
                        if (auto* arr = p["choices"].getArray())
                            for (auto& c : *arr)
                                choices.add (c.toString());

                        layout.add (std::make_unique<juce::AudioParameterChoice> (
                            pid, name, choices, (int) p.getProperty ("default", 0)));
                    }
                    else if (type == "bool")
                    {
                        layout.add (std::make_unique<juce::AudioParameterBool> (
                            pid, name, (bool) p.getProperty ("default", false)));
                    }
                    else
                    {
                        const auto minV = (float) p.getProperty ("min", 0.0);
                        const auto maxV = (float) p.getProperty ("max", 1.0);
                        const auto step = (float) p.getProperty ("step", 0.0);
                        const auto unit = p.getProperty ("unit", "").toString();

                        juce::NormalisableRange<float> range (minV, maxV, step);
                        if (p.hasProperty ("centre"))
                            range.setSkewForCentre ((float) p["centre"]);
                        else if (p.hasProperty ("skew"))
                            range.skew = (float) p["skew"];

                        const auto span = maxV - minV;
                        auto attributes = juce::AudioParameterFloatAttributes()
                            .withLabel (unit)
                            .withStringFromValueFunction ([span, unit] (float v, int) { return formatValue (v, span, unit); });

                        layout.add (std::make_unique<juce::AudioParameterFloat> (
                            pid, name, range, (float) p.getProperty ("default", minV), attributes));
                    }
                }
            }

            return layout;
        }
    }

    //==============================================================================
    juce::AudioProcessor::BusesProperties PluginBase::makeBuses()
    {
        if (specIsInstrument())
            return BusesProperties().withOutput ("Output", juce::AudioChannelSet::stereo(), true);

        return BusesProperties()
            .withInput  ("Input",  juce::AudioChannelSet::stereo(), true)
            .withOutput ("Output", juce::AudioChannelSet::stereo(), true);
    }

    PluginBase::PluginBase()
        : juce::AudioProcessor (makeBuses()),
          apvts (*this, nullptr, "PARAMETERS", createLayout()),
          instrument (specIsInstrument())
    {
        for (auto* p : getParameters())
            if (auto* withId = dynamic_cast<juce::AudioProcessorParameterWithID*> (p))
                paramCache[withId->paramID.toStdString()] = apvts.getRawParameterValue (withId->paramID);
    }

    std::atomic<float>* PluginBase::raw (const juce::String& id) const
    {
        auto it = paramCache.find (id.toStdString());
        jassert (it != paramCache.end()); // Parameter-ID existiert nicht in plugin.json!
        return it != paramCache.end() ? it->second : nullptr;
    }

    float PluginBase::get (const juce::String& id) const
    {
        if (auto* r = raw (id))
            return r->load (std::memory_order_relaxed);
        return 0.0f;
    }

    double PluginBase::getHostBpm() const
    {
        if (auto* ph = getPlayHead())
            if (auto pos = ph->getPosition())
                if (auto bpm = pos->getBpm())
                    if (*bpm > 0.0)
                        return *bpm;
        return 120.0;
    }

    const juce::String PluginBase::getName() const
    {
        return getSpec().getProperty ("name", JucePlugin_Name).toString();
    }

    double PluginBase::getTailLengthSeconds() const
    {
        return (double) getSpec().getProperty ("tailSeconds", 0.0);
    }

    void PluginBase::prepareToPlay (double sampleRate, int samplesPerBlock)
    {
        prepare (sampleRate, samplesPerBlock);
    }

    bool PluginBase::isBusesLayoutSupported (const BusesLayout& layouts) const
    {
        const auto out = layouts.getMainOutputChannelSet();
        if (out != juce::AudioChannelSet::mono() && out != juce::AudioChannelSet::stereo())
            return false;

        if (! instrument && layouts.getMainInputChannelSet() != out)
            return false;

        return true;
    }

    void PluginBase::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
    {
        juce::ScopedNoDenormals noDenormals;

        for (auto ch = getTotalNumInputChannels(); ch < getTotalNumOutputChannels(); ++ch)
            buffer.clear (ch, 0, buffer.getNumSamples());

        if (instrument)
        {
            buffer.clear();
            keyboardState.processNextMidiBuffer (midi, 0, buffer.getNumSamples(), true);
        }

        process (buffer, midi);
    }

    juce::AudioProcessorEditor* PluginBase::createEditor()
    {
        return new GenericEditor (*this);
    }

    void PluginBase::getStateInformation (juce::MemoryBlock& destData)
    {
        auto state = apvts.copyState();
        if (auto xml = state.createXml())
            copyXmlToBinary (*xml, destData);
    }

    void PluginBase::setStateInformation (const void* data, int sizeInBytes)
    {
        if (auto xml = getXmlFromBinary (data, sizeInBytes))
            if (xml->hasTagName (apvts.state.getType()))
                apvts.replaceState (juce::ValueTree::fromXml (*xml));
    }
}
