#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_audio_utils/juce_audio_utils.h>
#include <juce_dsp/juce_dsp.h>

namespace apb
{
    /** Die geparste plugin.json des aktuellen Plugins. */
    const juce::var& getSpec();

    /** UTF-8-Text (z.B. mit Umlauten) als juce::String. */
    inline juce::String tr (const char* utf8) { return juce::String::fromUTF8 (utf8); }

    /**
        Gemeinsame Basis fuer alle Plugins.

        - Parameter und Werks-Presets werden automatisch aus plugin.json erzeugt.
        - Speichern/Laden des Zustands, Bus-Layout (inkl. optionaler Sidechain),
          Pegelmessung und Editor sind schon fertig.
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
        /** buffer enthaelt nur den Haupt-Bus (Sidechain separat ueber getSidechain()). */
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

        //==============================================================================
        // Host-Infos
        /** Tempo des Hosts in BPM (oder 120, falls unbekannt). */
        double getHostBpm() const;
        /** Song-Position in Vierteln (PPQ), falls der Host sie liefert. */
        std::optional<double> getHostPpq() const;
        /** Laeuft der Transport des Hosts? */
        bool isHostPlaying() const;

        //==============================================================================
        // Sidechain ("sidechain": true in plugin.json)
        bool hasSidechainBus() const noexcept { return sidechainBus; }
        /** Sidechain-Signal des aktuellen Blocks, oder nullptr wenn nicht verbunden. Nur in process() gueltig. */
        const juce::AudioBuffer<float>* getSidechain() const noexcept { return currentSidechain; }

        //==============================================================================
        // Pegel (fuer die Meter im Editor)
        /** Aktuelle Pegelreduktion in dB (positiv = Reduktion), z.B. von Kompressoren. */
        void setGainReduction (float dB) noexcept { gainReductionDb.store (dB, std::memory_order_relaxed); }
        float getGainReduction() const noexcept   { return gainReductionDb.load (std::memory_order_relaxed); }
        /** Spitzenpegel seit dem letzten Aufruf (linear) - vom Editor abgefragt. */
        float takeInputPeak() noexcept  { return inputPeak.exchange (0.0f); }
        float takeOutputPeak() noexcept { return outputPeak.exchange (0.0f); }

        //==============================================================================
        // Presets
        struct Preset { juce::String name; juce::var values; };
        const juce::Array<Preset>& getFactoryPresets() const noexcept { return factoryPresets; }
        /** Setzt alle Parameter (nicht genannte -> Standardwert). Nur vom Message-Thread aufrufen. */
        void applyPresetValues (const juce::var& values);
        /** Aktuelle Parameterwerte als { "id": wert, ... }. */
        juce::var captureValues() const;
        juce::String getCurrentPresetName() const { return currentPresetName; }
        void setCurrentPresetName (const juce::String& n) { currentPresetName = n; }

        static juce::File getUserPresetFolder();
        juce::Array<juce::File> getUserPresets() const;
        juce::Result saveUserPreset (const juce::String& name);
        bool loadUserPreset (const juce::File& file);

        bool isInstrument() const noexcept { return instrument; }

        /** Optionale Statuszeile in der Fusszeile des Editors (z.B. "Kit wird geladen ...").
            Wird vom Message-Thread abgefragt; leer = Standard-Fusszeile. */
        virtual juce::String getStatusText() const { return {}; }

        //==============================================================================
        // Grafik-Anzeige ("display": "eq" in plugin.json)
        /** Frequenzgang in dB bei hz, fuer die Kurvenanzeige (Message-Thread). */
        virtual float getResponseDb (float hz) const { juce::ignoreUnused (hz); return 0.0f; }
        /** Spektrum-Analyse: Editor schaltet die Aufzeichnung des Ausgangs ein/aus. */
        void setAnalyserEnabled (bool on) noexcept { analyserEnabled.store (on, std::memory_order_relaxed); }
        static constexpr int analyserSize = 4096;
        /** Kopiert die letzten n Ausgangs-Samples (Mono) nach dest (n <= analyserSize). */
        void copyAnalyserData (float* dest, int n) const noexcept;
        double getCurrentSampleRate() const noexcept { return currentSampleRate.load(); }

        juce::AudioProcessorValueTreeState apvts;

        /** Bildschirm-Keyboard / Drum-Pads (nur Instrumente) - wird in processBlock eingemischt. */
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

        int getNumPrograms() override;
        int getCurrentProgram() override { return currentProgram; }
        void setCurrentProgram (int index) override;
        const juce::String getProgramName (int index) override;
        void changeProgramName (int, const juce::String&) override {}

        void getStateInformation (juce::MemoryBlock& destData) override;
        void setStateInformation (const void* data, int sizeInBytes) override;

    private:
        static BusesProperties makeBuses();

        const bool instrument;
        const bool sidechainBus;
        std::unordered_map<std::string, std::atomic<float>*> paramCache;
        juce::Array<Preset> factoryPresets;
        int currentProgram = 0;
        juce::String currentPresetName;

        const juce::AudioBuffer<float>* currentSidechain = nullptr;
        std::atomic<float> inputPeak { 0.0f }, outputPeak { 0.0f }, gainReductionDb { 0.0f };

        std::array<float, analyserSize> analyserBuffer {};
        std::atomic<int> analyserWrite { 0 };
        std::atomic<bool> analyserEnabled { false };
        std::atomic<double> currentSampleRate { 44100.0 };

        JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (PluginBase)
    };
}
