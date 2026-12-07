#include "MainComponent.h"

namespace apb::app
{
    namespace
    {
        const juce::Colour green  { 0xff5fd38d };
        const juce::Colour orange { 0xffffb74d };

        juce::Font font (float size, bool bold = false)
        {
            return juce::Font (juce::FontOptions (size, bold ? juce::Font::bold : juce::Font::plain));
        }

        void stylePrimary (juce::TextButton& b, juce::Colour c)
        {
            b.setColour (juce::TextButton::buttonColourId, c);
            b.setColour (juce::TextButton::textColourOffId, apb::Colours::background);
        }

        void styleSecondary (juce::TextButton& b)
        {
            b.setColour (juce::TextButton::buttonColourId, apb::Colours::panelLight);
            b.setColour (juce::TextButton::textColourOffId, apb::Colours::text);
        }

        void drawWaveLogo (juce::Graphics& g, juce::Rectangle<float> r, juce::Colour c)
        {
            juce::Path p;
            const auto x = r.getX(), y = r.getCentreY(), w = r.getWidth(), h = r.getHeight();
            p.startNewSubPath (x, y);
            p.lineTo (x + w * 0.18f, y);
            p.lineTo (x + w * 0.32f, y - h * 0.38f);
            p.lineTo (x + w * 0.55f, y + h * 0.42f);
            p.lineTo (x + w * 0.68f, y);
            p.lineTo (x + w, y);
            g.setColour (c);
            g.strokePath (p, juce::PathStrokeType (3.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        }

        juce::String noteName (int note)
        {
            static const char* names[] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
            return juce::String (names[((note % 12) + 12) % 12]) + juce::String (note / 12 - 1);
        }

        juce::String formatRange (const juce::var& prm)
        {
            const auto type = prm.getProperty ("type", "float").toString();
            if (type == "choice")
            {
                juce::StringArray c;
                if (auto* arr = prm["choices"].getArray())
                    for (auto& x : *arr) c.add (x.toString());
                return c.joinIntoString (" / ");
            }
            if (type == "bool")
                return "An / Aus";
            const auto unit = prm.getProperty ("unit", "").toString();
            return prm["min"].toString() + " - " + prm["max"].toString() + (unit.isEmpty() ? "" : " " + unit);
        }
    }

    //==============================================================================
    /** Rechte Seite: Details zu einem Plugin. */
    class DetailView : public juce::Component
    {
    public:
        explicit DetailView (Model& m) : model (m)
        {
            for (auto* b : { &installButton, &removeButton, &revealButton })
                addAndMakeVisible (b);
            styleSecondary (removeButton);
            styleSecondary (revealButton);

            installButton.onClick = [this] { if (current.isNotEmpty()) model.install ({ current }); };
            removeButton.onClick = [this]
            {
                if (auto* p = model.find (current))
                {
                    const auto id = current;
                    juce::AlertWindow::showOkCancelBox (juce::MessageBoxIconType::QuestionIcon, p->name + " entfernen?",
                        T ("Das Plugin wird aus deinem Plugin-Ordner gelöscht. Projekte, die es verwenden, finden es danach nicht mehr."),
                        "Entfernen", "Abbrechen", nullptr,
                        juce::ModalCallbackFunction::create ([this, id] (int r) { if (r == 1) model.uninstall (id); }));
                }
            };
            revealButton.onClick = [this]
            {
                if (auto* p = model.find (current))
                {
                    auto bundles = model.getInstalledBundles (*p);
                    Platform::reveal (bundles.isEmpty() ? Platform::vst3Dir() : bundles.getFirst());
                }
            };
            addChildComponent (progressBar);
        }

        void show (const juce::String& id)
        {
            current = id;
            refresh();
        }

        void refresh()
        {
            const auto* p = model.find (current);
            setVisible (p != nullptr);
            if (p == nullptr)
                return;

            const auto status = model.getStatus (*p);
            const bool busy = model.isBusy (p->id);
            installButton.setButtonText (busy ? "Bitte warten ..."
                                         : status == Status::notInstalled    ? "Installieren"
                                         : status == Status::updateAvailable
                                             ? (! model.hasSamples (*p) && model.getInstalledVersion (p->id) == p->version
                                                    ? juce::String ("Samples installieren") : "Aktualisieren auf v" + p->version)
                                             : "Neu installieren");
            stylePrimary (installButton, status == Status::installed ? apb::Colours::panelLight.brighter (0.2f) : p->colour);
            if (status == Status::installed)
                installButton.setColour (juce::TextButton::textColourOffId, apb::Colours::text);
            installButton.setEnabled (! busy);
            removeButton.setVisible (status != Status::notInstalled);
            removeButton.setEnabled (! busy);
            revealButton.setButtonText (status == Status::notInstalled ? T ("Plugin-Ordner öffnen") : "Im Ordner zeigen");

            progressValue = model.getProgress (p->id);
            progressBar.setVisible (busy);
            progressBar.setColour (juce::ProgressBar::foregroundColourId, p->colour);
            progressBar.setColour (juce::ProgressBar::backgroundColourId, apb::Colours::panelLight);

            layout (getWidth());
            repaint();
        }

        /** Berechnet die Hoehe fuer eine Breite (fuer den Viewport). */
        void layout (int width)
        {
            const auto* p = model.find (current);
            if (p == nullptr || width <= 0)
                return;

            const int pad = 24;
            const int inner = width - 2 * pad;
            int y = pad;

            auto shot = model.getScreenshot (p->id);
            if (shot.isValid())
            {
                const auto scale = juce::jmin (1.0f, (float) inner / (float) shot.getWidth(), 360.0f / (float) shot.getHeight());
                const auto w = juce::roundToInt ((float) shot.getWidth() * scale), h = juce::roundToInt ((float) shot.getHeight() * scale);
                shotBounds = { pad + (inner - w) / 2, y, w, h };
            }
            else
            {
                shotBounds = { pad, y, inner, 150 };
            }
            y = shotBounds.getBottom() + 20;

            titleY = y;
            y += 62;

            int x = pad;
            installButton.setBounds (x, y, 220, 36);
            x += 230;
            if (removeButton.isVisible())
            {
                removeButton.setBounds (x, y, 110, 36);
                x += 120;
            }
            revealButton.setBounds (x, y, 170, 36);
            y += 44;
            progressBar.setBounds (pad, y, inner, progressBar.isVisible() ? 8 : 0);
            y += progressBar.isVisible() ? 18 : 6;

            juce::AttributedString desc;
            desc.append (p->description, font (15.0f), apb::Colours::text.withAlpha (0.85f));
            descLayout.createLayout (desc, (float) inner);
            descY = y;
            y += (int) descLayout.getHeight() + 14;

            tagsY = y;
            y += p->tags.isEmpty() ? 0 : 34;

            pathY = y;
            y += 46;

            paramsY = y;
            int params = 0;
            if (auto* arr = p->parameters.getArray()) params = arr->size();
            y += 34 + params * 44;

            padsY = y;
            if (auto* arr = p->pads.getArray(); arr != nullptr && ! arr->isEmpty())
                y += 34 + ((arr->size() + 3) / 4) * 26 + 10;

            setSize (width, y + pad);
        }

        void paint (juce::Graphics& g) override
        {
            const auto* p = model.find (current);
            if (p == nullptr)
                return;

            const int pad = 24;
            const int inner = getWidth() - 2 * pad;

            // Screenshot / Platzhalter
            auto shot = model.getScreenshot (p->id);
            if (shot.isValid())
            {
                g.setColour (juce::Colours::black.withAlpha (0.35f));
                g.fillRoundedRectangle (shotBounds.toFloat().translated (0, 6).expanded (2), 10.0f);
                g.setOpacity (1.0f);
                g.drawImage (shot, shotBounds.toFloat(), juce::RectanglePlacement::stretchToFit);
            }
            else
            {
                juce::ColourGradient grad (p->colour.withAlpha (0.35f), shotBounds.toFloat().getTopLeft(),
                                           apb::Colours::panel, shotBounds.toFloat().getBottomRight(), false);
                g.setGradientFill (grad);
                g.fillRoundedRectangle (shotBounds.toFloat(), 12.0f);
                drawWaveLogo (g, shotBounds.toFloat().withSizeKeepingCentre (120, 60), p->colour);
            }

            // Titel
            g.setColour (apb::Colours::text);
            g.setFont (font (28.0f, true));
            g.drawText (p->name, pad, titleY, inner, 34, juce::Justification::centredLeft);

            const auto status = model.getStatus (*p);
            const auto installed = model.getInstalledVersion (p->id);
            juce::String sub = p->typeLabel() + "  |  " + p->category + "  |  Version " + p->version;
            if (p->hasSamplePack() && p->samplePackBytes > 0)
                sub << T ("  |  inkl. Samples (") << juce::String (juce::roundToInt ((double) p->samplePackBytes / 1.0e6)) << " MB)";
            g.setFont (font (14.0f));
            g.setColour (apb::Colours::textDim);
            g.drawText (sub, pad, titleY + 34, inner, 20, juce::Justification::centredLeft);

            juce::String badge = status == Status::installed ? "Installiert"
                               : status == Status::updateAvailable ? (installed.isEmpty() ? T ("Update verfügbar")
                                                                      : ! model.hasSamples (*p) && installed == p->version ? T ("Samples fehlen")
                                                                      : "Update: v" + installed + " -> v" + p->version)
                                                                   : "Nicht installiert";
            const auto badgeCol = status == Status::installed ? green : status == Status::updateAvailable ? orange : apb::Colours::textDim;
            const auto bw = juce::roundToInt (juce::GlyphArrangement::getStringWidth (font (12.0f, true), badge)) + 20;
            juce::Rectangle<float> br ((float) (pad + inner - bw), (float) titleY + 6.0f, (float) bw, 22.0f);
            g.setColour (badgeCol.withAlpha (0.15f));
            g.fillRoundedRectangle (br, 11.0f);
            g.setColour (badgeCol);
            g.setFont (font (12.0f, true));
            g.drawText (badge, br, juce::Justification::centred);

            // Beschreibung
            descLayout.draw (g, juce::Rectangle<float> ((float) pad, (float) descY, (float) inner, descLayout.getHeight()));

            // Tags
            int tx = pad;
            g.setFont (font (12.0f));
            for (auto& t : p->tags)
            {
                const auto w = juce::roundToInt (juce::GlyphArrangement::getStringWidth (font (12.0f), t)) + 18;
                if (tx + w > pad + inner) break;
                g.setColour (apb::Colours::panelLight);
                g.fillRoundedRectangle ((float) tx, (float) tagsY, (float) w, 22.0f, 11.0f);
                g.setColour (apb::Colours::textDim);
                g.drawText (t, tx, tagsY, w, 22, juce::Justification::centred);
                tx += w + 6;
            }

            // Installationsort
            g.setFont (font (12.0f));
            g.setColour (apb::Colours::textDim);
            juce::String where = "VST3: " + Platform::vst3Dir().getFullPathName();
            if (Platform::auDir() != juce::File())
                where << "\nAudio Unit (Logic): " + Platform::auDir().getFullPathName();
            g.drawFittedText (where, pad, pathY, inner, 36, juce::Justification::topLeft, 2);

            // Regler
            int y = paramsY;
            g.setColour (apb::Colours::textDim);
            g.setFont (font (12.0f, true));
            g.drawText ("REGLER", pad, y, inner, 20, juce::Justification::centredLeft);
            y += 30;
            if (auto* arr = p->parameters.getArray())
            {
                for (auto& prm : *arr)
                {
                    g.setColour (apb::Colours::panelLight.withAlpha (0.6f));
                    g.fillRect (pad, y - 4, inner, 1);
                    g.setColour (apb::Colours::text);
                    g.setFont (font (14.0f, true));
                    g.drawText (prm.getProperty ("name", "").toString(), pad, y, 150, 20, juce::Justification::centredLeft);
                    g.setColour (p->colour);
                    g.setFont (font (12.0f));
                    g.drawText (formatRange (prm), pad + 150, y, inner - 150, 20, juce::Justification::centredLeft, true);
                    g.setColour (apb::Colours::textDim);
                    g.drawText (prm.getProperty ("description", "").toString(), pad, y + 18, inner, 18, juce::Justification::centredLeft, true);
                    y += 44;
                }
            }

            // Drum-Pads / MIDI-Belegung
            if (auto* arr = p->pads.getArray(); arr != nullptr && ! arr->isEmpty())
            {
                y = padsY;
                g.setColour (apb::Colours::textDim);
                g.setFont (font (12.0f, true));
                g.drawText ("MIDI-BELEGUNG (General MIDI)", pad, y, inner, 20, juce::Justification::centredLeft);
                y += 30;
                const int colW = inner / 4;
                for (int i = 0; i < arr->size(); ++i)
                {
                    const auto& pd = (*arr)[i];
                    const int cx = pad + (i % 4) * colW, cy = y + (i / 4) * 26;
                    g.setColour (p->colour);
                    g.setFont (font (12.0f, true));
                    g.drawText (noteName ((int) pd["note"]), cx, cy, 44, 20, juce::Justification::centredLeft);
                    g.setColour (apb::Colours::text);
                    g.setFont (font (13.0f));
                    g.drawText (pd["name"].toString(), cx + 44, cy, colW - 48, 20, juce::Justification::centredLeft);
                }
            }
        }

        juce::String current;

    private:
        Model& model;
        juce::TextButton installButton { "Installieren" }, removeButton { "Entfernen" }, revealButton { "Im Ordner zeigen" };
        double progressValue = 0.0;
        juce::ProgressBar progressBar { progressValue };
        juce::TextLayout descLayout;
        juce::Rectangle<int> shotBounds;
        int titleY = 0, descY = 0, tagsY = 0, pathY = 0, paramsY = 0, padsY = 0;
    };

    //==============================================================================
    /** Tab "Plugins": Liste links, Details rechts. */
    class PluginsPage : public juce::Component,
                        private juce::ListBoxModel
    {
    public:
        explicit PluginsPage (Model& m) : model (m), detail (m)
        {
            search.setTextToShowWhenEmpty ("Plugins durchsuchen ...", apb::Colours::textDim);
            search.setFont (font (14.0f));
            search.setIndents (12, 8);
            search.onTextChange = [this] { rebuild(); };
            addAndMakeVisible (search);

            int i = 0;
            for (auto* b : { &allButton, &fxButton, &instButton })
            {
                b->setClickingTogglesState (true);
                b->setRadioGroupId (1);
                b->setColour (juce::TextButton::buttonColourId, apb::Colours::panel);
                b->setColour (juce::TextButton::buttonOnColourId, apb::Colours::panelLight.brighter (0.15f));
                b->setColour (juce::TextButton::textColourOffId, apb::Colours::textDim);
                b->setColour (juce::TextButton::textColourOnId, apb::Colours::text);
                b->setConnectedEdges ((i > 0 ? juce::Button::ConnectedOnLeft : 0) | (i < 2 ? juce::Button::ConnectedOnRight : 0));
                b->onClick = [this] { rebuild(); };
                addAndMakeVisible (b);
                ++i;
            }
            allButton.setToggleState (true, juce::dontSendNotification);

            list.setModel (this);
            list.setRowHeight (74);
            list.setColour (juce::ListBox::backgroundColourId, juce::Colours::transparentBlack);
            list.setOutlineThickness (0);
            addAndMakeVisible (list);

            stylePrimary (installAllButton, juce::Colour (0xff7c9cff));
            installAllButton.onClick = [this]
            {
                juce::StringArray ids;
                for (auto& p : model.getPlugins())
                    if (model.getStatus (p) != Status::installed)
                        ids.add (p.id);
                model.install (ids);
            };
            addAndMakeVisible (installAllButton);

            viewport.setViewedComponent (&detail, false);
            viewport.setScrollBarsShown (true, false);
            viewport.setScrollBarThickness (8);
            addAndMakeVisible (viewport);

            emptyLabel.setJustificationType (juce::Justification::centred);
            emptyLabel.setColour (juce::Label::textColourId, apb::Colours::textDim);
            addAndMakeVisible (emptyLabel);
        }

        void update()
        {
            rebuild();
            detail.refresh();
            detail.layout (viewport.getMaximumVisibleWidth());

            int missing = 0;
            for (auto& p : model.getPlugins())
                if (model.getStatus (p) != Status::installed)
                    ++missing;
            installAllButton.setEnabled (missing > 0 && ! model.isAnyBusy());
            installAllButton.setButtonText (missing > 0 ? "Alle installieren / aktualisieren (" + juce::String (missing) + ")"
                                                        : "Alles installiert");
        }

        void paint (juce::Graphics& g) override
        {
            g.setColour (apb::Colours::panel);
            g.fillRect (getLocalBounds().removeFromLeft (sideW));
            g.setColour (apb::Colours::panelLight);
            g.fillRect (sideW, 0, 1, getHeight());
        }

        void resized() override
        {
            auto r = getLocalBounds();
            auto side = r.removeFromLeft (sideW).reduced (14);
            search.setBounds (side.removeFromTop (38));
            side.removeFromTop (10);
            auto filters = side.removeFromTop (32);
            const int fw = filters.getWidth() / 3;
            allButton.setBounds (filters.removeFromLeft (fw));
            fxButton.setBounds (filters.removeFromLeft (fw));
            instButton.setBounds (filters);
            side.removeFromTop (10);
            installAllButton.setBounds (side.removeFromBottom (40));
            side.removeFromBottom (10);
            list.setBounds (side);

            r.removeFromLeft (1);
            viewport.setBounds (r);
            emptyLabel.setBounds (r);
            detail.layout (viewport.getMaximumVisibleWidth());
        }

    private:
        void rebuild()
        {
            const auto selectedId = visible.isEmpty() || list.getSelectedRow() < 0 ? detail.current
                                                                                    : visible[list.getSelectedRow()];
            visible.clear();
            const auto q = search.getText().trim().toLowerCase();
            for (auto& p : model.getPlugins())
            {
                if (fxButton.getToggleState() && p.isInstrument()) continue;
                if (instButton.getToggleState() && ! p.isInstrument()) continue;
                const auto hay = (p.name + " " + p.category + " " + p.description + " " + p.tags.joinIntoString (" ")).toLowerCase();
                bool ok = true;
                for (auto& w : juce::StringArray::fromTokens (q, " ", {}))
                    ok = ok && hay.contains (w);
                if (ok) visible.add (p.id);
            }
            list.updateContent();
            list.repaint();

            auto row = visible.indexOf (selectedId);
            if (row < 0 && ! visible.isEmpty()) row = 0;
            if (row >= 0)
            {
                list.selectRow (row, false, true);
                if (detail.current != visible[row])
                    detail.show (visible[row]);
            }

            viewport.setVisible (row >= 0);
            emptyLabel.setVisible (row < 0);
            emptyLabel.setText (model.isLoading() ? "Lade Plugins ..."
                                : model.getPlugins().isEmpty() ? "Keine Plugins geladen.\n" + model.getMessage()
                                                               : "Keine Treffer.", juce::dontSendNotification);
        }

        int getNumRows() override { return visible.size(); }

        void paintListBoxItem (int row, juce::Graphics& g, int w, int h, bool selected) override
        {
            const auto* p = model.find (visible[row]);
            if (p == nullptr)
                return;

            auto r = juce::Rectangle<int> (w, h).reduced (0, 4).toFloat();
            g.setColour (selected ? apb::Colours::panelLight : apb::Colours::panel.brighter (0.03f));
            g.fillRoundedRectangle (r, 10.0f);
            if (selected)
            {
                g.setColour (p->colour.withAlpha (0.6f));
                g.drawRoundedRectangle (r.reduced (0.5f), 10.0f, 1.0f);
            }
            g.setColour (p->colour);
            g.fillRoundedRectangle (r.getX() + 10.0f, r.getY() + 14.0f, 4.0f, r.getHeight() - 28.0f, 2.0f);

            g.setColour (apb::Colours::text);
            g.setFont (font (16.0f, true));
            g.drawText (p->name, 26, 13, w - 130, 22, juce::Justification::centredLeft, true);
            g.setColour (apb::Colours::textDim);
            g.setFont (font (12.5f));
            g.drawText (p->typeLabel() + "  |  " + p->category, 26, 36, w - 130, 20, juce::Justification::centredLeft, true);

            juce::String text;
            juce::Colour col;
            if (model.isBusy (p->id))
            {
                text = juce::String (juce::roundToInt (model.getProgress (p->id) * 100.0)) + " %";
                col = p->colour;
            }
            else switch (model.getStatus (*p))
            {
                case Status::installed:       text = "Installiert"; col = green; break;
                case Status::updateAvailable: text = "Update";      col = orange; break;
                case Status::notInstalled:    text = "v" + p->version; col = apb::Colours::textDim; break;
            }
            const auto bw = juce::roundToInt (juce::GlyphArrangement::getStringWidth (font (11.5f, true), text)) + 18;
            juce::Rectangle<float> br ((float) (w - bw - 12), (float) h * 0.5f - 11.0f, (float) bw, 22.0f);
            g.setColour (col.withAlpha (0.14f));
            g.fillRoundedRectangle (br, 11.0f);
            g.setColour (col);
            g.setFont (font (11.5f, true));
            g.drawText (text, br, juce::Justification::centred);
        }

        void selectedRowsChanged (int row) override
        {
            if (row >= 0 && row < visible.size())
            {
                detail.show (visible[row]);
                viewport.setViewPosition (0, 0);
            }
        }

        static constexpr int sideW = 340;
        Model& model;
        juce::TextEditor search;
        juce::TextButton allButton { "Alle" }, fxButton { "Effekte" }, instButton { "Instrumente" };
        juce::ListBox list;
        juce::TextButton installAllButton { "Alle installieren" };
        juce::Viewport viewport;
        DetailView detail;
        juce::Label emptyLabel;
        juce::StringArray visible;
    };

    //==============================================================================
    /** Tab "Neues Plugin": Idee beschreiben -> fertiger Auftrag fuer Claude. */
    class IdeaPage : public juce::Component
    {
    public:
        IdeaPage()
        {
            intro.setText (T ("Beschreibe dein Plugin. Daraus entsteht ein Auftrag, den du Claude (Claude Code mit diesem "
                           "Repository) gibst. Claude programmiert und testet das Plugin, GitHub baut es automatisch für "
                           "Windows, macOS und Linux - danach erscheint es hier in der App zum Installieren."),
                           juce::dontSendNotification);
            intro.setColour (juce::Label::textColourId, apb::Colours::textDim);
            intro.setFont (font (14.0f));
            intro.setJustificationType (juce::Justification::topLeft);
            addAndMakeVisible (intro);

            auto addField = [this] (juce::Label& label, const juce::String& text, juce::Component& editor)
            {
                label.setText (text, juce::dontSendNotification);
                label.setFont (font (13.0f, true));
                label.setColour (juce::Label::textColourId, apb::Colours::text);
                addAndMakeVisible (label);
                addAndMakeVisible (editor);
            };

            for (auto* e : { &nameEdit, &descEdit, &controlsEdit, &refEdit })
            {
                e->setFont (font (14.0f));
                e->setIndents (10, 8);
                e->onTextChange = [this] { updatePrompt(); };
            }
            nameEdit.setTextToShowWhenEmpty ("z.B. Velvet Verb", apb::Colours::textDim);
            descEdit.setMultiLine (true, true);
            descEdit.setReturnKeyStartsNewLine (true);
            descEdit.setTextToShowWhenEmpty ("Was soll das Plugin tun, wie soll es klingen?", apb::Colours::textDim);
            controlsEdit.setTextToShowWhenEmpty ("z.B. Size, Decay, Shimmer, Mix", apb::Colours::textDim);
            refEdit.setTextToShowWhenEmpty ("z.B. Klang wie ein Federhall aus den 60ern", apb::Colours::textDim);

            typeBox.addItemList ({ "Effekt", "Instrument" }, 1);
            typeBox.setSelectedId (1, juce::dontSendNotification);
            categoryBox.addItemList ({ "Reverb", "Delay", "Distortion", "Kompressor", "EQ / Filter", "Modulation",
                                       "Synthesizer", "Drums", "Sampler", "Utility", "Sonstiges" }, 1);
            categoryBox.setSelectedId (1, juce::dontSendNotification);
            categoryBox.setEditableText (true);
            typeBox.onChange = categoryBox.onChange = [this] { updatePrompt(); };

            addField (nameLabel, "Name", nameEdit);
            addField (typeLabel, "Art", typeBox);
            addField (categoryLabel, "Kategorie", categoryBox);
            addField (descLabel, "Beschreibung", descEdit);
            addField (controlsLabel, T ("Gewünschte Regler (optional)"), controlsEdit);
            addField (refLabel, "Inspiration (optional)", refEdit);

            prompt.setMultiLine (true, true);
            prompt.setReadOnly (true);
            prompt.setFont (juce::Font (juce::FontOptions (juce::Font::getDefaultMonospacedFontName(), 13.0f, juce::Font::plain)));
            prompt.setColour (juce::TextEditor::backgroundColourId, apb::Colours::background);
            prompt.setIndents (14, 12);
            addAndMakeVisible (prompt);

            stylePrimary (copyButton, juce::Colour (0xff7c9cff));
            copyButton.onClick = [this]
            {
                juce::SystemClipboard::copyTextToClipboard (prompt.getText());
                copyButton.setButtonText ("Kopiert!");
                juce::Timer::callAfterDelay (1500, [sp = juce::Component::SafePointer<juce::TextButton> (&copyButton)]
                                                   { if (sp) sp->setButtonText ("Auftrag kopieren"); });
            };
            addAndMakeVisible (copyButton);

            styleSecondary (issueButton);
            issueButton.onClick = [this]
            {
                juce::URL ("https://github.com/" + Model::repo() + "/issues/new")
                    .withParameter ("title", "Neues Plugin: " + pluginName())
                    .withParameter ("body", prompt.getText())
                    .launchInDefaultBrowser();
            };
            addAndMakeVisible (issueButton);

            updatePrompt();
        }

        void resized() override
        {
            auto r = getLocalBounds().reduced (28, 22);
            intro.setBounds (r.removeFromTop (44));
            r.removeFromTop (12);

            auto left = r.removeFromLeft (r.getWidth() / 2 - 12);
            r.removeFromLeft (24);

            auto field = [&left] (juce::Label& l, juce::Component& c, int h)
            {
                l.setBounds (left.removeFromTop (22));
                c.setBounds (left.removeFromTop (h));
                left.removeFromTop (12);
            };
            field (nameLabel, nameEdit, 36);
            auto row = left.removeFromTop (22);
            typeLabel.setBounds (row.removeFromLeft (row.getWidth() / 2));
            categoryLabel.setBounds (row);
            row = left.removeFromTop (34);
            typeBox.setBounds (row.removeFromLeft (row.getWidth() / 2 - 6));
            row.removeFromLeft (12);
            categoryBox.setBounds (row);
            left.removeFromTop (12);
            const int fixedBelow = 2 * (22 + 36 + 12);
            field (descLabel, descEdit, juce::jmax (80, left.getHeight() - 22 - 12 - fixedBelow));
            field (controlsLabel, controlsEdit, 36);
            field (refLabel, refEdit, 36);

            auto buttons = r.removeFromBottom (40);
            copyButton.setBounds (buttons.removeFromLeft (180));
            buttons.removeFromLeft (10);
            issueButton.setBounds (buttons.removeFromLeft (200));
            r.removeFromBottom (12);
            prompt.setBounds (r);
        }

    private:
        juce::String pluginName() const
        {
            const auto n = nameEdit.getText().trim();
            return n.isEmpty() ? "Mein Plugin" : n;
        }

        void updatePrompt()
        {
            juce::String s;
            s << T ("Erstelle ein neues Audio-Plugin für dieses Repository:\n\n")
              << "Name: " << pluginName() << "\n"
              << "Art: " << (typeBox.getSelectedId() == 2 ? "Instrument (spielbar per MIDI)" : "Effekt") << "\n"
              << "Kategorie: " << categoryBox.getText() << "\n\n"
              << "Beschreibung:\n" << (descEdit.getText().trim().isEmpty() ? "(bitte beschreiben)" : descEdit.getText().trim()) << "\n";
            if (controlsEdit.getText().trim().isNotEmpty())
                s << "\nGewuenschte Regler: " << controlsEdit.getText().trim() << "\n";
            if (refEdit.getText().trim().isNotEmpty())
                s << "\nInspiration: " << refEdit.getText().trim() << "\n";
            s << T ("\nBitte halte dich an CLAUDE.md: Plugin mit scripts/new_plugin.py anlegen, Parameter in plugin.json "
                 "definieren, DSP-Code implementieren, lokal bauen und mit dem PluginTester prüfen, dann pushen - "
                 "der automatische Build veröffentlicht es für die AudioPlugins-App.");
            prompt.setText (s, false);
        }

        juce::Label intro, nameLabel, typeLabel, categoryLabel, descLabel, controlsLabel, refLabel;
        juce::TextEditor nameEdit, descEdit, controlsEdit, refEdit, prompt;
        juce::ComboBox typeBox, categoryBox;
        juce::TextButton copyButton { "Auftrag kopieren" }, issueButton { T ("Als GitHub-Issue öffnen") };
    };

    //==============================================================================
    /** Tab "Hilfe": Plugins in der DAW finden. */
    class HelpPage : public juce::Component
    {
    public:
        HelpPage()
        {
            text.setMultiLine (true, true);
            text.setReadOnly (true);
            text.setCaretVisible (false);
            text.setFont (font (15.0f));
            text.setIndents (28, 22);
            text.setColour (juce::TextEditor::backgroundColourId, apb::Colours::background);
            text.setText (buildText(), false);
            addAndMakeVisible (text);
        }

        void resized() override { text.setBounds (getLocalBounds()); }

    private:
        static juce::String buildText()
        {
            juce::String s;
            s << "SO FUNKTIONIERT'S\n"
              << T ("1. Im Tab \"Plugins\" ein Plugin auswählen und auf \"Installieren\" klicken.\n")
              << "2. Die App kopiert das Plugin automatisch in den richtigen Ordner:\n"
              << "      VST3: " << Platform::vst3Dir().getFullPathName() << "\n";
            if (Platform::auDir() != juce::File())
                s << T ("      Audio Unit (für Logic Pro / GarageBand): ") << Platform::auDir().getFullPathName() << "\n";
           #if JUCE_WINDOWS
            s << "   Windows fragt dabei einmal nach Administratorrechten (der VST3-Ordner liegt unter \"Programme\").\n";
           #endif
            s << "3. In der DAW nach neuen Plugins suchen lassen (siehe unten). Hersteller: \"AudioPlugins\".\n"
              << "4. Updates: Erscheint \"Update\" neben einem Plugin, einfach erneut installieren.\n\n";

           #if JUCE_MAC
            s << "LOGIC PRO\n"
              << T ("- Logic Pro neu starten - neue Audio Units werden beim Start automatisch geprüft.\n")
              << T ("- Falls ein Plugin fehlt: Logic Pro > Einstellungen > Plug-in-Manager > Plugin auswählen > \"Auswahl erneut prüfen\".\n")
              << "- Effekte: Kanalzug > Audio FX > Audio Units > AudioPlugins.\n"
              << "- Instrumente: Instrument-Slot > AU-Instrumente > AudioPlugins.\n\n";
           #endif
           #if ! JUCE_LINUX
            s << "ABLETON LIVE\n"
              << "- Einstellungen > Plug-Ins > \"VST3 Plug-In System-Ordner verwenden\" einschalten"
           #if JUCE_MAC
              << " (auf dem Mac auch \"Audio Units verwenden\")"
           #endif
              << ".\n"
              << "- \"Neu scannen\" klicken. Die Plugins erscheinen im Browser unter Plug-Ins > AudioPlugins.\n\n"
              << "FL STUDIO\n"
              << "- Options > Manage plugins > \"Find installed plugins\" klicken.\n"
              << T ("- Effekte im Mixer in einen freien Slot laden, Instrumente über Channel Rack > \"+\" hinzufügen.\n")
              << T ("- Tipp: Groove Kit spielt im FL-Piano-Roll auf den Noten C3-D#4 (Kick = C3 in FL-Zählung).\n\n");
           #endif
            s << "ANDERE DAWS (Bitwig, Reaper, Cubase, Studio One, Ardour ...)\n"
              << "- In den Plugin-Einstellungen nach neuen Plugins suchen lassen bzw. den VST3-Ordner neu scannen.\n\n"
              << "DRUMS (Groove Kit)\n"
              << "- Belegung nach General MIDI: Kick C1/C2 (Note 36), Snare D (38), Rimshot C# (37), Clap D# (39),\n"
              << "  Hi-Hat zu F# (42), Pedal G# (44), offen A# (46), Toms F/G/A/B/C/D (41-50), Crash C# (49), Ride D# (51).\n"
              << "- Damit passen MIDI-Grooves und Drum-Racks aus anderen Drum-Plugins direkt.\n\n"
              << "PRESETS\n"
              << T ("- Oben rechts im Plugin: Preset wählen, mit < > durchblättern, \"Speichern\" legt ein eigenes Preset an.\n")
              << T ("- Eigene Presets liegen im Benutzerordner unter AudioPlugins/Presets und stehen in allen Projekten zur Verfügung.\n\n")
              << "SIDECHAIN (Punch Comp, Pump)\n"
              << T ("- Ableton: im Plugin-Gerät \"Sidechain\" aufklappen bzw. die Quelle im Audio-From-Menü des Plugins wählen.\n")
              << T ("- Logic Pro: oben rechts im Plugin-Fenster unter \"Side Chain\" die Spur auswählen.\n")
              << T ("- FL Studio: Mixer-Spur der Quelle per Rechtsklick auf den Pfeil \"Sidechain to this track\" routen, im Plugin\n")
              << T ("  unter Wrapper > Processing den Eingang 2 dem Sidechain zuordnen.\n")
              << T ("- Punch Comp: \"Ext. Sidechain\" einschalten. Pump: Trigger auf \"Sidechain\" stellen.\n\n")
              << "PROBLEME?\n"
           #if JUCE_MAC
              << T ("- \"Plugin ist beschädigt\" / wird blockiert: Terminal öffnen und ausführen:\n")
              << "      xattr -dr com.apple.quarantine ~/Library/Audio/Plug-Ins/VST3 ~/Library/Audio/Plug-Ins/Components\n"
           #endif
              << "- Plugin taucht nicht auf: DAW komplett neu starten und Plugins neu scannen.\n"
              << T ("- Projekte merken sich die Plugins über Name und Hersteller - Updates bleiben kompatibel.\n");
            return s;
        }

        juce::TextEditor text;
    };

    //==============================================================================
    MainComponent::MainComponent()
    {
        setLookAndFeel (&lnf);
        lnf.setColour (juce::TextEditor::backgroundColourId, apb::Colours::panelLight);
        lnf.setColour (juce::TextEditor::outlineColourId, juce::Colours::transparentBlack);
        lnf.setColour (juce::TextEditor::focusedOutlineColourId, juce::Colour (0xff7c9cff));
        lnf.setColour (juce::ScrollBar::thumbColourId, apb::Colours::panelLight.brighter (0.2f));
        lnf.setColour (juce::TabbedComponent::backgroundColourId, apb::Colours::background);
        lnf.setColour (juce::TabbedComponent::outlineColourId, juce::Colours::transparentBlack);
        lnf.setColour (juce::TabbedButtonBar::tabOutlineColourId, juce::Colours::transparentBlack);
        lnf.setColour (juce::TabbedButtonBar::frontOutlineColourId, juce::Colours::transparentBlack);
        lnf.setColour (juce::TextButton::buttonColourId, apb::Colours::panelLight);
        lnf.setColour (juce::TabbedButtonBar::tabTextColourId, apb::Colours::textDim);
        lnf.setColour (juce::TabbedButtonBar::frontTextColourId, apb::Colours::text);
        lnf.setColour (juce::AlertWindow::backgroundColourId, apb::Colours::panel);
        lnf.setColour (juce::AlertWindow::textColourId, apb::Colours::text);

        styleSecondary (refreshButton);
        refreshButton.onClick = [this] { model.refresh(); };
        addAndMakeVisible (refreshButton);

        statusLabel.setJustificationType (juce::Justification::centredRight);
        statusLabel.setColour (juce::Label::textColourId, apb::Colours::textDim);
        statusLabel.setFont (font (13.0f));
        addAndMakeVisible (statusLabel);

        pluginsPage = new PluginsPage (model);
        tabs.setTabBarDepth (40);
        tabs.setOutline (0);
        tabs.addTab ("Plugins", apb::Colours::panel, pluginsPage, true);
        tabs.addTab ("Neues Plugin", apb::Colours::panel, new IdeaPage(), true);
        tabs.addTab ("Hilfe", apb::Colours::panel, new HelpPage(), true);
        addAndMakeVisible (tabs);

        model.addChangeListener (this);
        setSize (1120, 760);
        model.refresh();
    }

    MainComponent::~MainComponent()
    {
        model.removeChangeListener (this);
        tabs.clearTabs();
        setLookAndFeel (nullptr);
    }

    void MainComponent::changeListenerCallback (juce::ChangeBroadcaster*)
    {
        statusLabel.setText (model.getMessage(), juce::dontSendNotification);
        refreshButton.setEnabled (! model.isLoading());
        pluginsPage->update();
    }

    void MainComponent::paint (juce::Graphics& g)
    {
        g.fillAll (apb::Colours::background);

        auto header = getLocalBounds().removeFromTop (headerHeight()).toFloat();
        juce::ColourGradient grad (juce::Colour (0xff7c9cff).withAlpha (0.16f), 0.0f, 0.0f,
                                   apb::Colours::background, header.getWidth() * 0.6f, header.getBottom(), false);
        g.setGradientFill (grad);
        g.fillRect (header);

        drawWaveLogo (g, { 24.0f, 18.0f, 40.0f, 32.0f }, juce::Colour (0xff7c9cff));
        g.setColour (apb::Colours::text);
        g.setFont (font (22.0f, true));
        g.drawText ("AudioPlugins", 76, 14, 300, 26, juce::Justification::centredLeft);
        g.setColour (apb::Colours::textDim);
        g.setFont (font (13.0f));
        g.drawText ("Plugin-Manager  |  VST3 & Audio Unit  |  " + Platform::osLabel()
                        + "  |  v" + juce::JUCEApplication::getInstance()->getApplicationVersion(),
                    76, 40, 420, 18, juce::Justification::centredLeft);
    }

    void MainComponent::resized()
    {
        auto r = getLocalBounds();
        auto header = r.removeFromTop (headerHeight()).reduced (20, 18);
        refreshButton.setBounds (header.removeFromRight (130));
        header.removeFromRight (12);
        statusLabel.setBounds (header.removeFromRight (juce::jmin (460, header.getWidth() - 420)));
        tabs.setBounds (r);
    }
}
