#pragma once

#include "PluginBase.h"
#include "LookAndFeel.h"

namespace apb
{
    /**
        Erzeugt die Plugin-Oberflaeche automatisch aus den Parametern in plugin.json:
        float -> Drehregler, choice -> Auswahlliste, bool -> Schalter.
        Optional legt "layout": [["a","b"],["c"]] in plugin.json die Reihen fest.
        Instrumente bekommen zusaetzlich ein Bildschirm-Keyboard.
    */
    class GenericEditor : public juce::AudioProcessorEditor
    {
    public:
        explicit GenericEditor (PluginBase&);
        ~GenericEditor() override;

        void paint (juce::Graphics&) override;
        void resized() override;

    private:
        class ParamControl;

        PluginBase& proc;
        LookAndFeel lnf;
        juce::OwnedArray<ParamControl> controls;
        std::vector<std::vector<ParamControl*>> rows;
        std::unique_ptr<juce::MidiKeyboardComponent> keyboard;
        juce::String title, subtitle, version;

        static constexpr int cellW = 112, cellH = 136, headerH = 78, footerH = 26, margin = 20, keyboardH = 70;

        JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (GenericEditor)
    };
}
