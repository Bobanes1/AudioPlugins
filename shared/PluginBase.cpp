#include "PluginBase.h"
#include "GenericEditor.h"
#include "PluginSpec.h"   // pro Plugin generiert (cmake/PluginSpec.h.in)

namespace apb
{
    const juce::var& getSpec()
    {
        static const juce::var spec = []
        {
            juce::MemoryOutputStream json;
            for (auto* part = generated::pluginSpecParts; *part != nullptr; ++part)
                json << *part;
            return juce::JSON::parse (json.toUTF8());
        }();
        return spec;
    }

    namespace
    {
        bool specIsInstrument()
        {
            return getSpec().getProperty ("type", "effect").toString() == "instrument";
        }

        bool specHasSidechain()
        {
            return (bool) getSpec().getProperty ("sidechain", false) && ! specIsInstrument();
        }

        float peakOf (const juce::AudioBuffer<float>& b, int numChannels)
        {
            float peak = 0.0f;
            for (int ch = 0; ch < juce::jmin (numChannels, b.getNumChannels()); ++ch)
                peak = juce::jmax (peak, b.getMagnitude (ch, 0, b.getNumSamples()));
            return peak;
        }

        void storeMax (std::atomic<float>& a, float v)
        {
            if (v > a.load (std::memory_order_relaxed))
                a.store (v, std::memory_order_relaxed);
        }

        juce::String formatValue (float value, float range, const juce::String& unit)
        {
            const int decimals = range >= 100.0f ? 0 : (range >= 10.0f ? 1 : 2);
            auto text = juce::String (value, decimals);

            if (unit == "Hz" && value >= 1000.0f)
                return juce::String (value / 1000.0f, 2) + " kHz";
            if (unit == "ms" && value >= 1000.0f)
                return juce::String (value / 1000.0f, 2) + " s";

            return unit.isEmpty() ? text : unit.startsWith (":") ? text + unit : text + " " + unit;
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

                        // ganzzahlige Parameter (step >= 1) ohne Nachkommastellen anzeigen
                        const auto span = step >= 1.0f ? 1000.0f : maxV - minV;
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

        auto buses = BusesProperties()
            .withInput  ("Input",  juce::AudioChannelSet::stereo(), true)
            .withOutput ("Output", juce::AudioChannelSet::stereo(), true);

        if (specHasSidechain())
            buses = buses.withInput ("Sidechain", juce::AudioChannelSet::stereo(), false);

        return buses;
    }

    PluginBase::PluginBase()
        : juce::AudioProcessor (makeBuses()),
          apvts (*this, nullptr, "PARAMETERS", createLayout()),
          instrument (specIsInstrument()),
          sidechainBus (specHasSidechain())
    {
        for (auto* p : getParameters())
            if (auto* withId = dynamic_cast<juce::AudioProcessorParameterWithID*> (p))
                paramCache[withId->paramID.toStdString()] = apvts.getRawParameterValue (withId->paramID);

        if (auto* presets = getSpec()["presets"].getArray())
            for (auto& pr : *presets)
                factoryPresets.add ({ pr.getProperty ("name", "Preset").toString(), pr["values"] });

        // Frisch geladen gelten die Standardwerte, noch kein Preset
        currentPresetName = tr ("Standard");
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

    std::optional<double> PluginBase::getHostPpq() const
    {
        if (auto* ph = getPlayHead())
            if (auto pos = ph->getPosition())
                if (auto ppq = pos->getPpqPosition())
                    return *ppq;
        return std::nullopt;
    }

    bool PluginBase::isHostPlaying() const
    {
        if (auto* ph = getPlayHead())
            if (auto pos = ph->getPosition())
                return pos->getIsPlaying();
        return false;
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
        currentSampleRate.store (sampleRate);
        prepare (sampleRate, samplesPerBlock);
    }

    bool PluginBase::isBusesLayoutSupported (const BusesLayout& layouts) const
    {
        const auto out = layouts.getMainOutputChannelSet();
        if (out != juce::AudioChannelSet::mono() && out != juce::AudioChannelSet::stereo())
            return false;

        if (! instrument && layouts.getMainInputChannelSet() != out)
            return false;

        if (sidechainBus && layouts.inputBuses.size() > 1)
        {
            const auto sc = layouts.getChannelSet (true, 1);
            if (! sc.isDisabled() && sc != juce::AudioChannelSet::mono() && sc != juce::AudioChannelSet::stereo())
                return false;
        }

        return true;
    }

    void PluginBase::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
    {
        juce::ScopedNoDenormals noDenormals;

        auto main = getBusBuffer (buffer, false, 0);

        // Sidechain (zweiter Eingangsbus), falls aktiv
        juce::AudioBuffer<float> sidechain;
        currentSidechain = nullptr;
        if (sidechainBus && getBusCount (true) > 1)
            if (auto* bus = getBus (true, 1); bus != nullptr && bus->isEnabled() && bus->getNumberOfChannels() > 0)
            {
                sidechain = getBusBuffer (buffer, true, 1);
                currentSidechain = &sidechain;
            }

        if (instrument)
        {
            main.clear();
            keyboardState.processNextMidiBuffer (midi, 0, main.getNumSamples(), true);
        }
        else
        {
            const auto mainIn = getBus (true, 0) != nullptr ? getBus (true, 0)->getNumberOfChannels() : 0;
            for (auto ch = mainIn; ch < main.getNumChannels(); ++ch)
                main.clear (ch, 0, main.getNumSamples());
            storeMax (inputPeak, peakOf (main, mainIn));
        }

        process (main, midi);

        storeMax (outputPeak, peakOf (main, main.getNumChannels()));
        currentSidechain = nullptr;

        // Spektrum-Analyse (nur wenn ein Editor mit Anzeige offen ist)
        if (analyserEnabled.load (std::memory_order_relaxed) && main.getNumChannels() > 0)
        {
            const int numCh = main.getNumChannels();
            const auto gain = 1.0f / (float) numCh;
            int w = analyserWrite.load (std::memory_order_relaxed);
            for (int i = 0; i < main.getNumSamples(); ++i)
            {
                float m = 0.0f;
                for (int ch = 0; ch < numCh; ++ch)
                    m += main.getSample (ch, i);
                analyserBuffer[(size_t) w] = m * gain;
                w = (w + 1) & (analyserSize - 1);
            }
            analyserWrite.store (w, std::memory_order_release);
        }
    }

    void PluginBase::copyAnalyserData (float* dest, int n) const noexcept
    {
        n = juce::jlimit (0, analyserSize, n);
        const int w = analyserWrite.load (std::memory_order_acquire);
        for (int i = 0; i < n; ++i)
            dest[i] = analyserBuffer[(size_t) ((w - n + i) & (analyserSize - 1))];
    }

    juce::AudioProcessorEditor* PluginBase::createEditor()
    {
        return new GenericEditor (*this);
    }

    //==============================================================================
    void PluginBase::applyPresetValues (const juce::var& values)
    {
        for (auto* p : getParameters())
        {
            auto* withId = dynamic_cast<juce::RangedAudioParameter*> (p);
            if (withId == nullptr)
                continue;

            const auto id = withId->paramID;
            if (values.hasProperty (id))
            {
                const auto v = values[juce::Identifier (id)];
                const auto real = v.isBool() ? ((bool) v ? 1.0f : 0.0f) : (float) (double) v;
                withId->setValueNotifyingHost (withId->convertTo0to1 (real));
            }
            else
            {
                withId->setValueNotifyingHost (withId->getDefaultValue());
            }
        }
    }

    juce::var PluginBase::captureValues() const
    {
        auto* obj = new juce::DynamicObject();
        for (auto* p : getParameters())
            if (auto* r = dynamic_cast<juce::RangedAudioParameter*> (p))
                obj->setProperty (r->paramID, r->convertFrom0to1 (r->getValue()));
        return juce::var (obj);
    }

    int PluginBase::getNumPrograms()
    {
        return juce::jmax (1, factoryPresets.size());
    }

    const juce::String PluginBase::getProgramName (int index)
    {
        return juce::isPositiveAndBelow (index, factoryPresets.size()) ? factoryPresets[index].name : tr ("Standard");
    }

    void PluginBase::setCurrentProgram (int index)
    {
        if (! juce::isPositiveAndBelow (index, factoryPresets.size()))
            return;
        currentProgram = index;
        currentPresetName = factoryPresets[index].name;
        applyPresetValues (factoryPresets[index].values);
    }

    juce::File PluginBase::getUserPresetFolder()
    {
       #if JUCE_MAC
        auto base = juce::File ("~/Library/Application Support/AudioPlugins");
       #else
        auto base = juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory).getChildFile ("AudioPlugins");
       #endif
        return base.getChildFile ("Presets").getChildFile (getSpec()["id"].toString());
    }

    juce::Array<juce::File> PluginBase::getUserPresets() const
    {
        auto files = getUserPresetFolder().findChildFiles (juce::File::findFiles, false, "*.json");
        files.sort();
        return files;
    }

    juce::Result PluginBase::saveUserPreset (const juce::String& name)
    {
        const auto clean = juce::File::createLegalFileName (name.trim());
        if (clean.isEmpty())
            return juce::Result::fail (tr ("Bitte einen Namen eingeben"));

        auto folder = getUserPresetFolder();
        if (! folder.createDirectory())
            return juce::Result::fail (tr ("Ordner konnte nicht angelegt werden: ") + folder.getFullPathName());

        auto* obj = new juce::DynamicObject();
        obj->setProperty ("name", name.trim());
        obj->setProperty ("plugin", getSpec()["id"]);
        obj->setProperty ("values", captureValues());

        if (! folder.getChildFile (clean + ".json").replaceWithText (juce::JSON::toString (juce::var (obj))))
            return juce::Result::fail (tr ("Preset konnte nicht gespeichert werden"));

        currentPresetName = name.trim();
        return juce::Result::ok();
    }

    bool PluginBase::loadUserPreset (const juce::File& file)
    {
        const auto v = juce::JSON::parse (file);
        if (! v["values"].isObject())
            return false;
        applyPresetValues (v["values"]);
        currentPresetName = v.getProperty ("name", file.getFileNameWithoutExtension()).toString();
        return true;
    }

    //==============================================================================
    void PluginBase::getStateInformation (juce::MemoryBlock& destData)
    {
        auto state = apvts.copyState();
        state.setProperty ("presetName", currentPresetName, nullptr);
        if (auto xml = state.createXml())
            copyXmlToBinary (*xml, destData);
    }

    void PluginBase::setStateInformation (const void* data, int sizeInBytes)
    {
        if (auto xml = getXmlFromBinary (data, sizeInBytes))
            if (xml->hasTagName (apvts.state.getType()))
            {
                auto tree = juce::ValueTree::fromXml (*xml);
                currentPresetName = tree.getProperty ("presetName", currentPresetName).toString();
                apvts.replaceState (tree);
            }
    }
}
