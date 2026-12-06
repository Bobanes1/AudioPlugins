#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

namespace apb
{
    namespace Colours
    {
        const juce::Colour background   { 0xff15171c };
        const juce::Colour panel        { 0xff1e2128 };
        const juce::Colour panelLight   { 0xff2a2e37 };
        const juce::Colour text         { 0xffe8eaf0 };
        const juce::Colour textDim      { 0xff8b91a0 };
    }

    /** Einheitlicher, dunkler Look fuer alle Plugins. Akzentfarbe kommt aus plugin.json. */
    class LookAndFeel : public juce::LookAndFeel_V4
    {
    public:
        explicit LookAndFeel (juce::Colour accent);

        juce::Colour accent;

        void drawRotarySlider (juce::Graphics&, int x, int y, int width, int height,
                               float sliderPosProportional, float rotaryStartAngle,
                               float rotaryEndAngle, juce::Slider&) override;

        void drawToggleButton (juce::Graphics&, juce::ToggleButton&,
                               bool shouldDrawButtonAsHighlighted, bool shouldDrawButtonAsDown) override;

        void drawComboBox (juce::Graphics&, int width, int height, bool isButtonDown,
                           int buttonX, int buttonY, int buttonW, int buttonH, juce::ComboBox&) override;

        juce::Font getComboBoxFont (juce::ComboBox&) override;
        juce::Font getLabelFont (juce::Label&) override;
        juce::Label* createSliderTextBox (juce::Slider&) override;
    };
}
