#include "GenericEditor.h"

namespace apb
{
    //==============================================================================
    class GenericEditor::ParamControl : public juce::Component
    {
    public:
        ParamControl (PluginBase& p, const juce::var& spec, juce::LookAndFeel& lf)
        {
            setLookAndFeel (&lf); // vor dem Erzeugen der Kinder, damit diese den Look erben
            id = spec["id"].toString();
            const auto type = spec.getProperty ("type", "float").toString();

            label.setText (spec.getProperty ("name", id).toString(), juce::dontSendNotification);
            label.setJustificationType (juce::Justification::centred);
            label.setFont (juce::Font (juce::FontOptions (13.0f, juce::Font::bold)));
            label.setColour (juce::Label::textColourId, Colours::textDim);
            addAndMakeVisible (label);

            if (type == "choice")
            {
                if (auto* arr = spec["choices"].getArray())
                    for (int i = 0; i < arr->size(); ++i)
                        combo.addItem ((*arr)[i].toString(), i + 1);
                combo.setJustificationType (juce::Justification::centred);
                addAndMakeVisible (combo);
                comboAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment> (p.apvts, id, combo);
                kind = Kind::choice;
            }
            else if (type == "bool")
            {
                addAndMakeVisible (toggle);
                toggleAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (p.apvts, id, toggle);
                toggle.onStateChange = [this] { stateLabel.setText (toggle.getToggleState() ? "An" : "Aus", juce::dontSendNotification); };
                stateLabel.setJustificationType (juce::Justification::centred);
                stateLabel.setFont (juce::Font (juce::FontOptions (13.0f)));
                stateLabel.setText (toggle.getToggleState() ? "An" : "Aus", juce::dontSendNotification);
                addAndMakeVisible (stateLabel);
                kind = Kind::toggle;
            }
            else
            {
                slider.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
                slider.setTextBoxStyle (juce::Slider::TextBoxBelow, false, 100, 20);
                slider.setRotaryParameters (juce::MathConstants<float>::pi * 1.25f,
                                            juce::MathConstants<float>::pi * 2.75f, true);
                addAndMakeVisible (slider);
                sliderAttachment = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (p.apvts, id, slider);
                if (auto* param = p.apvts.getParameter (id))
                    slider.setDoubleClickReturnValue (true, param->convertFrom0to1 (param->getDefaultValue()));
                kind = Kind::knob;
            }

            const auto tip = spec.getProperty ("description", "").toString();
            if (tip.isNotEmpty())
            {
                slider.setTooltip (tip);
                combo.setTooltip (tip);
                toggle.setTooltip (tip);
            }

            sendLookAndFeelChange(); // Kinder (z.B. Slider-Textbox) mit dem eigenen Look neu aufbauen
        }

        ~ParamControl() override { setLookAndFeel (nullptr); }

        void resized() override
        {
            auto r = getLocalBounds().reduced (4);
            label.setBounds (r.removeFromTop (20));

            switch (kind)
            {
                case Kind::knob:
                    slider.setBounds (r);
                    break;
                case Kind::choice:
                    combo.setBounds (r.withSizeKeepingCentre (r.getWidth() - 4, 28).translated (0, -10));
                    break;
                case Kind::toggle:
                {
                    auto area = r.withSizeKeepingCentre (r.getWidth(), 56).translated (0, -10);
                    toggle.setBounds (area.removeFromTop (30));
                    stateLabel.setBounds (area);
                    break;
                }
            }
        }

        juce::String id;

    private:
        enum class Kind { knob, choice, toggle } kind = Kind::knob;
        juce::Label label, stateLabel;
        juce::Slider slider;
        juce::ComboBox combo;
        juce::ToggleButton toggle;
        std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> sliderAttachment;
        std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> comboAttachment;
        std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> toggleAttachment;
    };

    //==============================================================================
    GenericEditor::GenericEditor (PluginBase& p)
        : juce::AudioProcessorEditor (p),
          proc (p),
          lnf (juce::Colour::fromString ("ff" + getSpec().getProperty ("color", "#4f8cff").toString().trimCharactersAtStart ("#")))
    {
        setLookAndFeel (&lnf);

        const auto& spec = getSpec();
        title    = spec.getProperty ("name", "Plugin").toString();
        subtitle = spec.getProperty ("category", proc.isInstrument() ? "Instrument" : "Effekt").toString();
        version  = "v" + spec.getProperty ("version", "1.0.0").toString();

        if (auto* params = spec["parameters"].getArray())
            for (auto& ps : *params)
                addAndMakeVisible (controls.add (new ParamControl (proc, ps, lnf)));

        auto findControl = [this] (const juce::String& id) -> ParamControl*
        {
            for (auto* c : controls)
                if (c->id == id)
                    return c;
            return nullptr;
        };

        // Reihen: entweder aus "layout" oder automatisch (max. 5 pro Reihe)
        if (auto* layout = spec["layout"].getArray())
        {
            for (auto& row : *layout)
            {
                std::vector<ParamControl*> r;
                if (auto* ids = row.getArray())
                    for (auto& rid : *ids)
                        if (auto* c = findControl (rid.toString()))
                            r.push_back (c);
                if (! r.empty())
                    rows.push_back (r);
            }
        }
        else
        {
            const int n = controls.size();
            const int numRows = juce::jmax (1, (n + 4) / 5);
            const int perRow = juce::jmax (1, (n + numRows - 1) / numRows);
            for (int i = 0; i < n; i += perRow)
                rows.emplace_back (controls.begin() + i, controls.begin() + juce::jmin (n, i + perRow));
        }

        size_t maxCols = 3;
        for (auto& r : rows)
            maxCols = juce::jmax (maxCols, r.size());

        int width  = juce::jmax (380, (int) maxCols * cellW + 2 * margin);
        int height = headerH + (int) juce::jmax ((size_t) 1, rows.size()) * cellH + footerH + 10;

        if (proc.isInstrument())
        {
            keyboard = std::make_unique<juce::MidiKeyboardComponent> (proc.keyboardState, juce::MidiKeyboardComponent::horizontalKeyboard);
            keyboard->setAvailableRange (36, 96);
            keyboard->setOctaveForMiddleC (4);
            keyboard->setColour (juce::MidiKeyboardComponent::keyDownOverlayColourId, lnf.accent.withAlpha (0.7f));
            keyboard->setColour (juce::MidiKeyboardComponent::mouseOverKeyOverlayColourId, lnf.accent.withAlpha (0.25f));
            addAndMakeVisible (*keyboard);
            height += keyboardH + 10;
            width = juce::jmax (width, 560);
        }

        setSize (width, height);
    }

    GenericEditor::~GenericEditor()
    {
        controls.clear();
        setLookAndFeel (nullptr);
    }

    void GenericEditor::paint (juce::Graphics& g)
    {
        g.fillAll (Colours::background);

        // Kopfzeile
        auto header = getLocalBounds().removeFromTop (headerH).toFloat();
        juce::ColourGradient grad (lnf.accent.withAlpha (0.22f), 0.0f, 0.0f,
                                   Colours::background, 0.0f, header.getBottom(), false);
        g.setGradientFill (grad);
        g.fillRect (header);

        g.setColour (lnf.accent);
        g.fillRoundedRectangle ((float) margin, 22.0f, 5.0f, 36.0f, 2.5f);

        g.setColour (Colours::text);
        g.setFont (juce::Font (juce::FontOptions (26.0f, juce::Font::bold)));
        g.drawText (title, margin + 16, 16, getWidth() - 2 * margin - 100, 30, juce::Justification::centredLeft);

        g.setColour (Colours::textDim);
        g.setFont (juce::Font (juce::FontOptions (13.0f)));
        g.drawText (subtitle.toUpperCase(), margin + 17, 44, getWidth() - 2 * margin - 100, 18, juce::Justification::centredLeft);
        g.drawText (version, getWidth() - margin - 90, 16, 90, 30, juce::Justification::centredRight);

        // Panel hinter den Reglern
        auto panel = getLocalBounds().withTrimmedTop (headerH).withTrimmedBottom (footerH)
                         .reduced (margin - 8, 0).toFloat();
        if (keyboard != nullptr)
            panel = panel.withTrimmedBottom ((float) keyboardH + 10.0f);
        g.setColour (Colours::panel);
        g.fillRoundedRectangle (panel, 12.0f);

        // Fusszeile
        g.setColour (Colours::textDim.withAlpha (0.6f));
        g.setFont (juce::Font (juce::FontOptions (11.0f)));
        g.drawText ("AudioPlugins  |  Doppelklick = Standardwert", getLocalBounds().removeFromBottom (footerH),
                    juce::Justification::centred);
    }

    void GenericEditor::resized()
    {
        auto area = getLocalBounds().withTrimmedTop (headerH).withTrimmedBottom (footerH).reduced (margin, 0);

        if (keyboard != nullptr)
        {
            keyboard->setBounds (area.removeFromBottom (keyboardH));
            area.removeFromBottom (10);
        }

        const int rowH = rows.empty() ? cellH : area.getHeight() / (int) rows.size();
        for (auto& row : rows)
        {
            auto rowArea = area.removeFromTop (rowH);
            const int totalW = (int) row.size() * cellW;
            auto x = rowArea.getX() + (rowArea.getWidth() - totalW) / 2;
            for (auto* c : row)
            {
                c->setBounds (x, rowArea.getY() + 6, cellW, rowH - 12);
                x += cellW;
            }
        }
    }
}
