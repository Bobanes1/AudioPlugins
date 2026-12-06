#include "LookAndFeel.h"

namespace apb
{
    LookAndFeel::LookAndFeel (juce::Colour accentColour) : accent (accentColour)
    {
        setColour (juce::ResizableWindow::backgroundColourId, Colours::background);
        setColour (juce::Label::textColourId, Colours::text);
        setColour (juce::Slider::textBoxTextColourId, Colours::text);
        setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
        setColour (juce::Slider::textBoxBackgroundColourId, juce::Colours::transparentBlack);
        setColour (juce::Slider::rotarySliderFillColourId, accent);
        setColour (juce::ComboBox::backgroundColourId, Colours::panelLight);
        setColour (juce::ComboBox::textColourId, Colours::text);
        setColour (juce::ComboBox::outlineColourId, juce::Colours::transparentBlack);
        setColour (juce::ComboBox::arrowColourId, accent);
        setColour (juce::PopupMenu::backgroundColourId, Colours::panel);
        setColour (juce::PopupMenu::textColourId, Colours::text);
        setColour (juce::PopupMenu::highlightedBackgroundColourId, accent.withAlpha (0.35f));
        setColour (juce::PopupMenu::highlightedTextColourId, Colours::text);
        setColour (juce::ToggleButton::textColourId, Colours::text);
        setColour (juce::TextEditor::backgroundColourId, Colours::panelLight);
        setColour (juce::TextEditor::textColourId, Colours::text);
        setColour (juce::TextEditor::highlightColourId, accent.withAlpha (0.4f));
        setColour (juce::CaretComponent::caretColourId, accent);
    }

    void LookAndFeel::drawRotarySlider (juce::Graphics& g, int x, int y, int width, int height,
                                        float pos, float startAngle, float endAngle, juce::Slider& slider)
    {
        const auto bounds = juce::Rectangle<int> (x, y, width, height).toFloat().reduced (6.0f);
        const auto radius = juce::jmin (bounds.getWidth(), bounds.getHeight()) * 0.5f;
        const auto centre = bounds.getCentre();
        const auto lineW  = juce::jmax (3.0f, radius * 0.14f);
        const auto arcR   = radius - lineW * 0.5f;
        const auto angle  = startAngle + pos * (endAngle - startAngle);
        const auto enabled = slider.isEnabled();
        const auto col = enabled ? accent : Colours::textDim;

        // Hintergrund-Spur
        juce::Path track;
        track.addCentredArc (centre.x, centre.y, arcR, arcR, 0.0f, startAngle, endAngle, true);
        g.setColour (Colours::panelLight);
        g.strokePath (track, juce::PathStrokeType (lineW, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

        // Wert-Bogen (bei bipolaren Bereichen von der Mitte aus)
        const bool bipolar = slider.getMinimum() < 0.0 && slider.getMaximum() > 0.0;
        const auto fromAngle = bipolar ? startAngle + (float) slider.valueToProportionOfLength (0.0) * (endAngle - startAngle)
                                       : startAngle;
        juce::Path value;
        value.addCentredArc (centre.x, centre.y, arcR, arcR, 0.0f,
                             juce::jmin (fromAngle, angle), juce::jmax (fromAngle, angle), true);
        g.setColour (col);
        g.strokePath (value, juce::PathStrokeType (lineW, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

        // Knopf
        const auto knobR = arcR - lineW * 1.4f;
        juce::ColourGradient grad (Colours::panelLight.brighter (0.15f), centre.x, centre.y - knobR,
                                   Colours::panel, centre.x, centre.y + knobR, false);
        g.setGradientFill (grad);
        g.fillEllipse (centre.x - knobR, centre.y - knobR, knobR * 2.0f, knobR * 2.0f);
        g.setColour (juce::Colours::black.withAlpha (0.35f));
        g.drawEllipse (centre.x - knobR, centre.y - knobR, knobR * 2.0f, knobR * 2.0f, 1.0f);

        // Zeiger
        const auto inner = knobR * 0.35f, outer = knobR * 0.85f;
        const auto dx = std::sin (angle), dy = -std::cos (angle);
        g.setColour (enabled ? Colours::text : Colours::textDim);
        g.drawLine (centre.x + dx * inner, centre.y + dy * inner,
                    centre.x + dx * outer, centre.y + dy * outer, juce::jmax (2.0f, lineW * 0.6f));
    }

    void LookAndFeel::drawToggleButton (juce::Graphics& g, juce::ToggleButton& button, bool highlighted, bool)
    {
        const auto bounds = button.getLocalBounds().toFloat();
        const auto h = juce::jmin (22.0f, bounds.getHeight());
        const auto w = h * 1.9f;
        const auto pill = juce::Rectangle<float> (w, h).withCentre (bounds.getCentre());
        const auto on = button.getToggleState();

        g.setColour (on ? accent : Colours::panelLight.brighter (highlighted ? 0.1f : 0.0f));
        g.fillRoundedRectangle (pill, h * 0.5f);

        const auto thumb = pill.reduced (3.0f).withWidth (h - 6.0f)
                               .withX (on ? pill.getRight() - h + 3.0f : pill.getX() + 3.0f);
        g.setColour (Colours::text);
        g.fillEllipse (thumb);
    }

    void LookAndFeel::drawComboBox (juce::Graphics& g, int width, int height, bool,
                                    int, int, int, int, juce::ComboBox& box)
    {
        const auto r = juce::Rectangle<int> (width, height).toFloat().reduced (0.5f);
        g.setColour (box.findColour (juce::ComboBox::backgroundColourId));
        g.fillRoundedRectangle (r, 6.0f);
        g.setColour (accent.withAlpha (box.hasKeyboardFocus (true) ? 0.9f : 0.35f));
        g.drawRoundedRectangle (r, 6.0f, 1.0f);

        juce::Path arrow;
        const auto ax = (float) width - 14.0f, ay = (float) height * 0.5f;
        arrow.startNewSubPath (ax - 4.0f, ay - 2.0f);
        arrow.lineTo (ax, ay + 2.5f);
        arrow.lineTo (ax + 4.0f, ay - 2.0f);
        g.setColour (accent);
        g.strokePath (arrow, juce::PathStrokeType (1.8f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }

    juce::Font LookAndFeel::getComboBoxFont (juce::ComboBox&)
    {
        return juce::Font (juce::FontOptions (14.0f));
    }

    juce::Font LookAndFeel::getLabelFont (juce::Label& label)
    {
        return juce::Font (juce::FontOptions (label.getFont().getHeight()));
    }

    juce::Label* LookAndFeel::createSliderTextBox (juce::Slider& slider)
    {
        auto* l = juce::LookAndFeel_V4::createSliderTextBox (slider);
        l->setFont (juce::Font (juce::FontOptions (13.0f)));
        l->setColour (juce::Label::textColourId, Colours::text);
        l->setColour (juce::Label::backgroundColourId, juce::Colours::transparentBlack);
        l->setColour (juce::Label::outlineColourId, juce::Colours::transparentBlack);
        return l;
    }
}
