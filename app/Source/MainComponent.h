#pragma once

#include "Model.h"
#include "LookAndFeel.h"

namespace apb::app
{
    class PluginsPage;
    class IdeaPage;
    class HelpPage;

    /** Hauptfenster-Inhalt: Kopfzeile + Tabs (Plugins / Neues Plugin / Hilfe). */
    class MainComponent : public juce::Component,
                          private juce::ChangeListener
    {
    public:
        MainComponent();
        ~MainComponent() override;

        void paint (juce::Graphics&) override;
        void resized() override;

    private:
        void changeListenerCallback (juce::ChangeBroadcaster*) override;
        static int headerHeight() { return 72; }

        apb::LookAndFeel lnf { juce::Colour (0xff7c9cff) };
        Model model;
        juce::TextButton refreshButton { "Aktualisieren" };
        juce::Label statusLabel;
        juce::TabbedComponent tabs { juce::TabbedButtonBar::TabsAtTop };
        PluginsPage* pluginsPage = nullptr;

        JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MainComponent)
    };
}
