#pragma once

#include <juce_gui_extra/juce_gui_extra.h>

/** UI-Text mit Umlauten: Quelltexte sind UTF-8, juce::String aus "const char*" waere nur ASCII. */
inline juce::String T (const char* utf8) { return juce::String::fromUTF8 (utf8); }

namespace apb::app
{
    /** Ein Plugin aus dem Katalog (= Inhalt seiner plugin.json). */
    struct PluginInfo
    {
        juce::String id, name, type, category, description, version;
        juce::Colour colour;
        juce::StringArray tags;
        juce::var parameters, pads;
        /** Optionales Sample-Paket (z.B. Groove Kit): Datei im Release "samples-v<version>". */
        juce::String samplePackFile, samplePackFolder, samplePackVersion;
        juce::int64 samplePackBytes = 0;
        bool hasSamplePack() const { return samplePackFile.isNotEmpty(); }

        bool isInstrument() const { return type == "instrument"; }
        juce::String typeLabel() const { return isInstrument() ? "Instrument" : "Effekt"; }
        static PluginInfo fromVar (const juce::var&);
    };

    enum class Status { notInstalled, installed, updateAvailable };

    /** Wo und fuer welches System installiert wird. */
    namespace Platform
    {
        juce::String osKey();          // "windows" | "macos" | "linux"
        juce::String osLabel();
        juce::File vst3Dir();
        juce::File auDir();            // nur macOS, sonst File()
        juce::File appDataDir();
        /** Versionslisten, die das Setup beim Installieren der Plugins schreibt (installed-by-setup.json). */
        juce::Array<juce::File> setupManifests();
        /** Sample-Ordner: zuerst der des Benutzers (dorthin installiert die App), dann der des Setups. */
        juce::File userSampleDir();
        juce::Array<juce::File> sampleDirs();
        bool canWrite (const juce::File& dir);
        /** Windows: Befehl mit Administratorrechten ausfuehren (UAC-Abfrage). Wartet auf das Ende. */
        bool runElevated (const juce::String& exe, const juce::String& params);
        /** Zeigt eine Datei/einen Ordner im Explorer/Finder. */
        void reveal (const juce::File&);
    }

    /**
        Zentrales Daten-Modell der App: Katalog laden, Screenshots laden,
        Plugins installieren/entfernen. Arbeitet in Hintergrund-Threads und
        meldet Aenderungen (immer auf dem Message-Thread) per ChangeBroadcaster.
    */
    class Model : public juce::ChangeBroadcaster
    {
    public:
        Model();
        ~Model() override;

        // --- Katalog --------------------------------------------------------------
        void refresh();
        const juce::Array<PluginInfo>& getPlugins() const { return plugins; }
        const PluginInfo* find (const juce::String& id) const;
        bool isLoading() const { return loading; }
        juce::String getMessage() const { return message; }
        juce::Image getScreenshot (const juce::String& id) const;

        // --- Installation ---------------------------------------------------------
        Status getStatus (const PluginInfo&) const;
        juce::String getInstalledVersion (const juce::String& id) const;
        juce::Array<juce::File> getInstalledBundles (const PluginInfo&) const;
        /** true, wenn das Plugin kein Sample-Paket braucht oder es in der passenden Version installiert ist. */
        bool hasSamples (const PluginInfo&) const;
        void install (const juce::StringArray& ids);
        void uninstall (const juce::String& id);
        bool isBusy (const juce::String& id) const { return busy.contains (id); }
        bool isAnyBusy() const { return ! busy.isEmpty(); }
        double getProgress (const juce::String& id) const;

        static juce::String repo();
        static juce::String releaseBase();

    private:
        void post (std::function<void()> fn);
        /** Laedt ein Release-Asset (oder eine volle URL); mit APB_ASSET_DIR aus einem lokalen Ordner. */
        juce::Result downloadAsset (const juce::String& name, const juce::File& target, std::function<void (double)> progress,
                                    const juce::String& url = {});
        juce::Result installSamples (const PluginInfo& p, const juce::File& temp, std::function<void (double)> progress);
        juce::String fetchText (const juce::String& assetName, juce::String& error);
        juce::var loadState() const;
        void saveState (const juce::var&) const;

        juce::Array<PluginInfo> plugins;
        std::map<juce::String, juce::Image> screenshots;
        std::map<juce::String, double> progress;
        juce::StringArray busy;
        juce::String message;
        bool loading = false;

        juce::ThreadPool pool { 3 };
        mutable juce::CriticalSection stateLock;
        std::shared_ptr<std::atomic<bool>> alive = std::make_shared<std::atomic<bool>> (true);
    };
}
