#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_audio_utils/juce_audio_utils.h>
#include <juce_dsp/juce_dsp.h>

namespace apb
{
    /** Die geparste plugin.json des aktuellen Plugins. */
    const juce::var& getSpec();

    /**
        Gemeinsame Basis fuer alle Plugins.

        - Parameter werden automatisch aus plugin.json erzeugt.
        - Speichern/Laden des Zustands, Bus-Layout und Editor sind schon fertig.
        - Ein Plugin muss nur prepare() und process() implementieren.
    */
    class PluginBase : public juce::AudioProcessor
    {
    public:
        PluginBase();
        ~PluginBase() override = default;

        //==============================================================================
        // Das implementiert jedes Plugin:
        virtual void prepare (double sampleRate, int maximumBlockSize) = 0;
        virtual void process (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi) = 0;
        virtual void resetState() {}

        //==============================================================================
        // Parameter-Zugriff (echtzeitsicher)
        /** Aktueller Wert eines Parameters in seiner echten Einheit (dB, Hz, % ...). */
        float get (const juce::String& id) const;
        /** Fuer Choice-Parameter: ausgewaehlter Index. */
        int getChoice (const juce::String& id) const   { return juce::roundToInt (get (id)); }
        /** Fuer Bool-Parameter. */
        bool getBool (const juce::String& id) const    { return get (id) >= 0.5f; }
        /** Direkter Zeiger auf den atomaren Wert (am schnellsten, z.B. in Voices). */
        std::atomic<float>* raw (const juce::String& id) const;

        /** Tempo des Hosts in BPM (oder 120, falls unbekannt). */
        double getHostBpm() const;

        bool isInstrument() const noexcept { return instrument; }

        juce::AudioProcessorValueTreeState apvts;

        /** Bildschirm-Keyboard (nur Instrumente) - wird in processBlock eingemischt. */
        juce::MidiKeyboardState keyboardState;

        //==============================================================================
        const juce::String getName() const override;
        void prepareToPlay (double sampleRate, int samplesPerBlock) override;
        void releaseResources() override {}
        void reset() override { resetState(); }
        bool isBusesLayoutSupported (const BusesLayout& layouts) const override;
        void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
        using juce::AudioProcessor::processBlock;

        juce::AudioProcessorEditor* createEditor() override;
        bool hasEditor() const override { return true; }

        bool acceptsMidi() const override  { return instrument; }
        bool producesMidi() const override { return false; }
        bool isMidiEffect() const override { return false; }
        double getTailLengthSeconds() const override;

        int getNumPrograms() override                              { return 1; }
        int getCurrentProgram() override                           { return 0; }
        void setCurrentProgram (int) override                      {}
        const juce::String getProgramName (int) override           { return {}; }
        void changeProgramName (int, const juce::String&) override {}

        void getStateInformation (juce::MemoryBlock& destData) override;
        void setStateInformation (const void* data, int sizeInBytes) override;

    private:
        static BusesProperties makeBuses();

        const bool instrument;
        std::unordered_map<std::string, std::atomic<float>*> paramCache;

        JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (PluginBase)
    };
}
