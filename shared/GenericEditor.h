#pragma once

#include "PluginBase.h"
#include "LookAndFeel.h"

namespace apb
{
    /**
        Erzeugt die Plugin-Oberflaeche automatisch aus plugin.json:
        - float -> Drehregler, choice -> Auswahlliste, bool -> Schalter
        - optional "layout": [["a","b"],["c"]] legt die Reihen fest
        - Preset-Leiste (Werks-Presets aus "presets" + eigene Presets)
        - Pegelanzeigen ("meters": ["in","out","gr"], Standard: Effekt in/out, Instrument out)
        - "display": "eq" zeigt Frequenzgang (getResponseDb) und Live-Spektrum ueber den Reglern
        - Instrumente: Bildschirm-Keyboard oder Drum-Pads ("pads": [{"note":36,"name":"Kick"}, ...])
    */
    class GenericEditor : public juce::AudioProcessorEditor,
                          private juce::Timer
    {
    public:
        explicit GenericEditor (PluginBase&);
        ~GenericEditor() override;

        void paint (juce::Graphics&) override;
        void resized() override;

    private:
        class ParamControl;
        class PadButton;
        class Meter;
        class ResponseDisplay;

        void timerCallback() override;
        void rebuildPresetMenu();
        void presetChosen();
        void stepPreset (int delta);
        void savePresetDialog();
        juce::Rectangle<int> controlsArea() const;

        PluginBase& proc;
        LookAndFeel lnf;
        juce::OwnedArray<ParamControl> controls;
        std::vector<std::vector<ParamControl*>> rows;
        std::unique_ptr<juce::MidiKeyboardComponent> keyboard;
        juce::OwnedArray<PadButton> pads;
        juce::OwnedArray<Meter> meters;
        std::unique_ptr<ResponseDisplay> display;
        juce::String statusText;
        int padsPerRow = 6;

        juce::ComboBox presetBox;
        juce::TextButton prevButton { "<" }, nextButton { ">" }, saveButton;
        juce::Array<juce::File> userPresetFiles;

        juce::String title, subtitle;

        static constexpr int cellW = 112, cellH = 136, headerH = 82, footerH = 26, margin = 20,
                             keyboardH = 70, padH = 54, meterW = 18, presetBarW = 330,
                             displayH = 190;

        JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (GenericEditor)
    };
}
