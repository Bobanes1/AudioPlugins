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
    /** Drum-Pad: spielt beim Klicken eine MIDI-Note ueber das Bildschirm-Keyboard. */
    class GenericEditor::PadButton : public juce::Component
    {
    public:
        PadButton (juce::MidiKeyboardState& s, int noteNumber, juce::String padName, juce::Colour accentColour)
            : state (s), note (noteNumber), name (std::move (padName)), accent (accentColour)
        {
            setMouseCursor (juce::MouseCursor::PointingHandCursor);
        }

        void paint (juce::Graphics& g) override
        {
            auto r = getLocalBounds().toFloat().reduced (3.0f);
            g.setColour (down ? accent : Colours::panelLight);
            g.fillRoundedRectangle (r, 8.0f);
            g.setColour (accent.withAlpha (down ? 1.0f : (isMouseOver() ? 0.8f : 0.35f)));
            g.drawRoundedRectangle (r, 8.0f, 1.5f);
            g.setColour (down ? Colours::background : Colours::text);
            g.setFont (juce::Font (juce::FontOptions (13.0f, juce::Font::bold)));
            g.drawText (name, r.reduced (4.0f, 2.0f).withTrimmedBottom (12.0f), juce::Justification::centred);
            g.setColour (down ? Colours::background.withAlpha (0.7f) : Colours::textDim);
            g.setFont (juce::Font (juce::FontOptions (10.0f)));
            g.drawText (juce::MidiMessage::getMidiNoteName (note, true, true, 4), r.reduced (4.0f, 4.0f),
                        juce::Justification::centredBottom);
        }

        void mouseDown (const juce::MouseEvent& e) override
        {
            // weiter unten geklickt = staerker angeschlagen
            const auto velocity = juce::jlimit (0.3f, 1.0f, 0.45f + 0.55f * (float) e.y / (float) juce::jmax (1, getHeight()));
            state.noteOn (1, note, velocity);
            down = true;
            repaint();
        }

        void mouseUp (const juce::MouseEvent&) override
        {
            state.noteOff (1, note, 0.0f);
            down = false;
            repaint();
        }

        void mouseEnter (const juce::MouseEvent&) override { repaint(); }
        void mouseExit (const juce::MouseEvent&) override  { repaint(); }

    private:
        juce::MidiKeyboardState& state;
        int note;
        juce::String name;
        juce::Colour accent;
        bool down = false;
    };

    //==============================================================================
    /** Senkrechte Pegelanzeige (IN / OUT in dBFS) oder Pegelreduktion (GR). */
    class GenericEditor::Meter : public juce::Component
    {
    public:
        enum class Kind { input, output, reduction };

        Meter (Kind k, juce::Colour accentColour) : kind (k), accent (accentColour) {}

        void setValue (float v)
        {
            if (kind == Kind::reduction)
            {
                value = v > value ? v : value + (v - value) * 0.25f;
            }
            else
            {
                const auto db = juce::Decibels::gainToDecibels (v, -70.0f);
                value = db > value ? db : juce::jmax (db, value - 1.5f);   // schnell hoch, langsam runter
                if (value > hold || --holdFrames <= 0) { hold = value; holdFrames = 45; }
            }
            repaint();
        }

        void paint (juce::Graphics& g) override
        {
            auto all = getLocalBounds().toFloat();
            auto label = all.removeFromBottom (16.0f);
            auto bar = all.reduced (3.0f, 2.0f);

            g.setColour (Colours::background);
            g.fillRoundedRectangle (bar, 3.0f);

            if (kind == Kind::reduction)
            {
                const auto prop = juce::jlimit (0.0f, 1.0f, value / 24.0f);
                g.setColour (juce::Colour (0xffffb74d));
                g.fillRoundedRectangle (bar.withHeight (bar.getHeight() * prop), 3.0f);
            }
            else
            {
                const auto toY = [&bar] (float db) { return bar.getBottom() - bar.getHeight() * juce::jlimit (0.0f, 1.0f, (db + 60.0f) / 66.0f); };
                juce::ColourGradient grad (juce::Colour (0xffff5252), bar.getX(), toY (3.0f),
                                           juce::Colour (0xff5fd38d), bar.getX(), toY (-30.0f), false);
                grad.addColour (0.45, juce::Colour (0xffffd54f));
                g.setGradientFill (grad);
                g.fillRoundedRectangle (bar.withTop (toY (value)), 3.0f);

                g.setColour (hold > 0.0f ? juce::Colour (0xffff5252) : Colours::text.withAlpha (0.7f));
                g.fillRect (bar.getX(), toY (hold) - 1.0f, bar.getWidth(), 2.0f);

                g.setColour (Colours::textDim.withAlpha (0.35f));
                for (auto db : { 0.0f, -12.0f, -24.0f, -48.0f })
                    g.fillRect (bar.getX(), toY (db), 3.0f, 1.0f);
            }

            g.setColour (Colours::textDim);
            g.setFont (juce::Font (juce::FontOptions (9.5f, juce::Font::bold)));
            g.drawText (kind == Kind::input ? "IN" : kind == Kind::output ? "OUT" : "GR", label, juce::Justification::centred);
        }

        const Kind kind;

    private:
        juce::Colour accent;
        float value = kind == Kind::reduction ? 0.0f : -70.0f, hold = -70.0f;
        int holdFrames = 0;
    };


    //==============================================================================
    /** Frequenzgang-Kurve + Live-Spektrum (fuer EQs). */
    class GenericEditor::ResponseDisplay : public juce::Component
    {
    public:
        ResponseDisplay (PluginBase& p, juce::Colour c) : proc (p), accent (c)
        {
            proc.setAnalyserEnabled (true);
            smoothed.fill (-120.0f);
        }
        ~ResponseDisplay() override { proc.setAnalyserEnabled (false); }

        void update()
        {
            // FFT der letzten Ausgangs-Samples, mit Hann-Fenster, langsam abfallend geglaettet
            proc.copyAnalyserData (fftData.data(), fftSize);
            window.multiplyWithWindowingTable (fftData.data(), (size_t) fftSize);
            std::fill (fftData.begin() + fftSize, fftData.end(), 0.0f);
            fft.performFrequencyOnlyForwardTransform (fftData.data());
            const auto norm = 4.0f / (float) fftSize;
            for (int i = 0; i < fftSize / 2; ++i)
            {
                const auto db = juce::Decibels::gainToDecibels (fftData[(size_t) i] * norm, -120.0f);
                auto& sm = smoothed[(size_t) i];
                sm = db > sm ? db : sm + 0.25f * (db - sm);
            }
            repaint();
        }

        void paint (juce::Graphics& g) override
        {
            auto r = getLocalBounds().toFloat();
            g.setColour (Colours::panel);
            g.fillRoundedRectangle (r, 12.0f);
            r = r.reduced (10.0f, 8.0f);

            const auto xFor = [r] (float hz) { return r.getX() + r.getWidth() * std::log (hz / 20.0f) / std::log (1000.0f); };
            const auto yForDb = [r] (float db) { return r.getCentreY() - db / 36.0f * r.getHeight(); };       // +-18 dB
            const auto yForSpec = [r] (float db) { return r.getBottom() - (db + 90.0f) / 90.0f * r.getHeight(); }; // -90..0 dBFS

            // Raster
            g.setFont (juce::Font (juce::FontOptions (10.0f)));
            for (float hz : { 50.0f, 100.0f, 200.0f, 500.0f, 1000.0f, 2000.0f, 5000.0f, 10000.0f })
            {
                const auto x = xFor (hz);
                g.setColour (Colours::panelLight.withAlpha (0.6f));
                g.drawVerticalLine ((int) x, r.getY(), r.getBottom());
                g.setColour (Colours::textDim.withAlpha (0.7f));
                g.drawText (hz >= 1000.0f ? juce::String ((int) (hz / 1000.0f)) + "k" : juce::String ((int) hz),
                            (int) x + 3, (int) r.getBottom() - 14, 40, 12, juce::Justification::left);
            }
            for (float db : { -12.0f, -6.0f, 0.0f, 6.0f, 12.0f })
            {
                const auto y = yForDb (db);
                g.setColour (Colours::panelLight.withAlpha (std::abs (db) < 0.5f ? 1.0f : 0.5f));
                g.drawHorizontalLine ((int) y, r.getX(), r.getRight());
                g.setColour (Colours::textDim.withAlpha (0.7f));
                g.drawText ((db > 0 ? "+" : "") + juce::String ((int) db), (int) r.getRight() - 30, (int) y - 12, 28, 12,
                            juce::Justification::right);
            }

            // Spektrum
            const auto sr = (float) proc.getCurrentSampleRate();
            juce::Path spec;
            spec.startNewSubPath (r.getX(), r.getBottom());
            for (int px = 0; px <= (int) r.getWidth(); px += 2)
            {
                const auto hz = 20.0f * std::pow (1000.0f, (float) px / r.getWidth());
                const auto bin = juce::jlimit (1, fftSize / 2 - 1, (int) (hz / sr * (float) fftSize));
                spec.lineTo (r.getX() + (float) px, juce::jlimit (r.getY(), r.getBottom(), yForSpec (smoothed[(size_t) bin])));
            }
            spec.lineTo (r.getRight(), r.getBottom());
            spec.closeSubPath();
            g.setColour (accent.withAlpha (0.16f));
            g.fillPath (spec);

            // Frequenzgang
            juce::Path curve;
            for (int px = 0; px <= (int) r.getWidth(); px += 2)
            {
                const auto hz = 20.0f * std::pow (1000.0f, (float) px / r.getWidth());
                const auto y = juce::jlimit (r.getY(), r.getBottom(), yForDb (proc.getResponseDb (hz)));
                if (px == 0) curve.startNewSubPath (r.getX(), y);
                else         curve.lineTo (r.getX() + (float) px, y);
            }
            g.setColour (accent);
            g.strokePath (curve, juce::PathStrokeType (2.2f, juce::PathStrokeType::curved));
        }

    private:
        static constexpr int fftOrder = 12, fftSize = 1 << fftOrder;
        PluginBase& proc;
        juce::Colour accent;
        juce::dsp::FFT fft { fftOrder };
        juce::dsp::WindowingFunction<float> window { (size_t) fftSize, juce::dsp::WindowingFunction<float>::hann };
        std::array<float, 2 * fftSize> fftData {};
        std::array<float, fftSize / 2> smoothed {};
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
        subtitle = spec.getProperty ("category", proc.isInstrument() ? "Instrument" : "Effekt").toString().toUpperCase()
                   + "   |   v" + spec.getProperty ("version", "1.0.0").toString();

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

        // Pegelanzeigen
        juce::StringArray meterKinds;
        if (auto* m = spec["meters"].getArray())
            for (auto& k : *m) meterKinds.add (k.toString());
        else if (proc.isInstrument())
            meterKinds.add ("out");
        else
            meterKinds.addArray ({ "in", "out" });

        for (auto& k : meterKinds)
        {
            const auto kind = k == "in" ? Meter::Kind::input : k == "gr" ? Meter::Kind::reduction : Meter::Kind::output;
            if (proc.isInstrument() && kind == Meter::Kind::input)
                continue;
            addAndMakeVisible (meters.add (new Meter (kind, lnf.accent)));
        }

        // Preset-Leiste
        presetBox.setJustificationType (juce::Justification::centred);
        presetBox.setTextWhenNothingSelected (proc.getCurrentPresetName());
        presetBox.onChange = [this] { presetChosen(); };
        prevButton.onClick = [this] { stepPreset (-1); };
        nextButton.onClick = [this] { stepPreset (1); };
        saveButton.setButtonText (tr ("Speichern"));
        saveButton.onClick = [this] { savePresetDialog(); };
        for (auto* b : { &prevButton, &nextButton, &saveButton })
        {
            b->setColour (juce::TextButton::buttonColourId, Colours::panelLight);
            b->setColour (juce::TextButton::textColourOffId, Colours::text);
            addAndMakeVisible (b);
        }
        addAndMakeVisible (presetBox);
        rebuildPresetMenu();

        if (spec.getProperty ("display", "").toString() == "eq")
        {
            display = std::make_unique<ResponseDisplay> (proc, lnf.accent);
            addAndMakeVisible (*display);
        }

        size_t maxCols = 3;
        for (auto& r : rows)
            maxCols = juce::jmax (maxCols, r.size());

        const int metersTotal = meters.isEmpty() ? 0 : meters.size() * meterW + 16;
        int width  = juce::jmax (560, (int) maxCols * cellW + 2 * margin + metersTotal);
        int height = headerH + (int) juce::jmax ((size_t) 1, rows.size()) * cellH + footerH + 10;
        if (display != nullptr)
            height += displayH + 10;

        if (auto* padSpecs = spec["pads"].getArray(); proc.isInstrument() && padSpecs != nullptr && ! padSpecs->isEmpty())
        {
            for (auto& ps : *padSpecs)
                addAndMakeVisible (pads.add (new PadButton (proc.keyboardState, (int) ps["note"], ps["name"].toString(), lnf.accent)));

            padsPerRow = juce::jmax ((int) maxCols, (pads.size() + 1) / 2);
            const int padRows = (pads.size() + padsPerRow - 1) / padsPerRow;
            height += padRows * padH + 10;
        }
        else if (proc.isInstrument())
        {
            keyboard = std::make_unique<juce::MidiKeyboardComponent> (proc.keyboardState, juce::MidiKeyboardComponent::horizontalKeyboard);
            keyboard->setAvailableRange (24, 96);
            keyboard->setOctaveForMiddleC (4);
            keyboard->setColour (juce::MidiKeyboardComponent::keyDownOverlayColourId, lnf.accent.withAlpha (0.7f));
            keyboard->setColour (juce::MidiKeyboardComponent::mouseOverKeyOverlayColourId, lnf.accent.withAlpha (0.25f));
            addAndMakeVisible (*keyboard);
            height += keyboardH + 10;
            width = juce::jmax (width, 600);
        }

        setSize (width, height);
        startTimerHz (30);
    }

    GenericEditor::~GenericEditor()
    {
        stopTimer();
        display.reset();
        controls.clear();
        setLookAndFeel (nullptr);
    }

    //==============================================================================
    void GenericEditor::timerCallback()
    {
        const auto in = proc.takeInputPeak(), out = proc.takeOutputPeak(), gr = proc.getGainReduction();
        for (auto* m : meters)
            m->setValue (m->kind == Meter::Kind::input ? in : m->kind == Meter::Kind::output ? out : gr);
        if (display != nullptr)
            display->update();

        if (auto status = proc.getStatusText(); status != statusText)
        {
            statusText = status;
            repaint (getLocalBounds().removeFromBottom (footerH));
        }

        // Preset-Anzeige nachfuehren (z.B. wenn der Host das Programm wechselt)
        if (presetBox.getText() != proc.getCurrentPresetName() && ! presetBox.isPopupActive())
            presetBox.setText (proc.getCurrentPresetName(), juce::dontSendNotification);
    }

    void GenericEditor::rebuildPresetMenu()
    {
        presetBox.clear (juce::dontSendNotification);
        const auto& factory = proc.getFactoryPresets();

        if (! factory.isEmpty())
            presetBox.addSectionHeading (tr ("Werks-Presets"));
        for (int i = 0; i < factory.size(); ++i)
            presetBox.addItem (factory[i].name, i + 1);

        userPresetFiles = proc.getUserPresets();
        if (! userPresetFiles.isEmpty())
        {
            presetBox.addSeparator();
            presetBox.addSectionHeading (tr ("Eigene Presets"));
            for (int i = 0; i < userPresetFiles.size(); ++i)
                presetBox.addItem (userPresetFiles[i].getFileNameWithoutExtension(), 1000 + i);
        }

        presetBox.setText (proc.getCurrentPresetName(), juce::dontSendNotification);
        prevButton.setEnabled (factory.size() + userPresetFiles.size() > 1);
        nextButton.setEnabled (factory.size() + userPresetFiles.size() > 1);
    }

    void GenericEditor::presetChosen()
    {
        const auto id = presetBox.getSelectedId();
        if (id <= 0)
            return;

        if (id >= 1000)
        {
            const auto idx = id - 1000;
            if (juce::isPositiveAndBelow (idx, userPresetFiles.size()))
                proc.loadUserPreset (userPresetFiles[idx]);
        }
        else
        {
            proc.setCurrentProgram (id - 1);
            proc.updateHostDisplay (juce::AudioProcessor::ChangeDetails().withProgramChanged (true));
        }
        presetBox.setText (proc.getCurrentPresetName(), juce::dontSendNotification);
    }

    void GenericEditor::stepPreset (int delta)
    {
        juce::Array<int> ids;
        for (int i = 0; i < proc.getFactoryPresets().size(); ++i) ids.add (i + 1);
        for (int i = 0; i < userPresetFiles.size(); ++i)          ids.add (1000 + i);
        if (ids.isEmpty())
            return;

        // Position des aktuellen Presets ueber den Namen finden
        int pos = -1;
        for (int i = 0; i < ids.size(); ++i)
            if (presetBox.getItemText (presetBox.indexOfItemId (ids[i])) == proc.getCurrentPresetName())
                pos = i;

        if (pos < 0) // noch kein Preset gewaehlt: > startet beim ersten, < beim letzten
            pos = delta > 0 ? 0 : ids.size() - 1;
        else
            pos = (pos + delta + ids.size()) % ids.size();
        presetBox.setSelectedId (ids[pos], juce::sendNotificationSync);
    }

    void GenericEditor::savePresetDialog()
    {
        auto* w = new juce::AlertWindow (tr ("Preset speichern"), tr ("Name für das Preset:"), juce::MessageBoxIconType::NoIcon, this);
        w->addTextEditor ("name", proc.getCurrentPresetName());
        w->addButton (tr ("Speichern"), 1, juce::KeyPress (juce::KeyPress::returnKey));
        w->addButton (tr ("Abbrechen"), 0, juce::KeyPress (juce::KeyPress::escapeKey));

        juce::Component::SafePointer<GenericEditor> safe (this);
        w->enterModalState (true, juce::ModalCallbackFunction::create ([safe, w] (int result)
        {
            if (result != 1 || safe == nullptr)
                return;

            const auto name = w->getTextEditorContents ("name");
            const auto res = safe->proc.saveUserPreset (name);
            if (res.failed())
                juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, tr ("Preset speichern"), res.getErrorMessage());
            safe->rebuildPresetMenu();
        }), true);
    }

    //==============================================================================
    juce::Rectangle<int> GenericEditor::controlsArea() const
    {
        auto area = getLocalBounds().withTrimmedTop (headerH).withTrimmedBottom (footerH).reduced (margin, 0);
        if (keyboard != nullptr)
            area.removeFromBottom (keyboardH + 10);
        if (! pads.isEmpty())
            area.removeFromBottom (((pads.size() + padsPerRow - 1) / padsPerRow) * padH + 10);
        if (display != nullptr)
            area.removeFromTop (displayH + 10);
        return area;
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
        g.fillRoundedRectangle ((float) margin, 22.0f, 5.0f, 38.0f, 2.5f);

        const int titleW = getWidth() - 2 * margin - presetBarW - 30;
        g.setColour (Colours::text);
        g.setFont (juce::Font (juce::FontOptions (26.0f, juce::Font::bold)));
        g.drawFittedText (title, margin + 16, 16, titleW, 30, juce::Justification::centredLeft, 1, 0.8f);

        g.setColour (Colours::textDim);
        g.setFont (juce::Font (juce::FontOptions (12.0f)));
        g.drawText (subtitle, margin + 17, 46, titleW, 18, juce::Justification::centredLeft);

        // Panel hinter den Reglern
        g.setColour (Colours::panel);
        g.fillRoundedRectangle (controlsArea().expanded (8, 0).toFloat(), 12.0f);

        // Fusszeile
        g.setColour (Colours::textDim.withAlpha (0.6f));
        g.setFont (juce::Font (juce::FontOptions (11.0f)));
        juce::String footer = "AudioPlugins  |  Doppelklick = Standardwert";
        if (statusText.isNotEmpty())
            footer = statusText;
        else if (proc.hasSidechainBus())
            footer << tr ("  |  Sidechain-Eingang verfügbar");
        g.drawText (footer, getLocalBounds().removeFromBottom (footerH), juce::Justification::centred);
    }

    void GenericEditor::resized()
    {
        // Preset-Leiste oben rechts
        auto bar = juce::Rectangle<int> (getWidth() - margin - presetBarW, 26, presetBarW, 28);
        saveButton.setBounds (bar.removeFromRight (88));
        bar.removeFromRight (8);
        nextButton.setBounds (bar.removeFromRight (28));
        bar.removeFromRight (4);
        prevButton.setBounds (bar.removeFromLeft (28));
        bar.removeFromLeft (4);
        presetBox.setBounds (bar);

        auto full = getLocalBounds().withTrimmedTop (headerH).withTrimmedBottom (footerH).reduced (margin, 0);
        if (keyboard != nullptr)
        {
            keyboard->setBounds (full.removeFromBottom (keyboardH));
            full.removeFromBottom (10);
        }

        if (! pads.isEmpty())
        {
            const int padRows = (pads.size() + padsPerRow - 1) / padsPerRow;
            auto padArea = full.removeFromBottom (padRows * padH);
            full.removeFromBottom (10);
            const int padW = padArea.getWidth() / padsPerRow;
            for (int i = 0; i < pads.size(); ++i)
                pads[i]->setBounds (padArea.getX() + (i % padsPerRow) * padW, padArea.getY() + (i / padsPerRow) * padH, padW, padH);
        }

        if (display != nullptr)
        {
            display->setBounds (full.removeFromTop (displayH).expanded (8, 0));
            full.removeFromTop (10);
        }

        auto area = full;
        if (! meters.isEmpty())
        {
            auto meterArea = area.removeFromRight (meters.size() * meterW).reduced (0, 12);
            area.removeFromRight (16);
            for (auto* m : meters)
                m->setBounds (meterArea.removeFromLeft (meterW));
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
