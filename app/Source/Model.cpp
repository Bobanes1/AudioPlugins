#include "Model.h"

#ifndef APB_REPO
 #define APB_REPO "Bobanes1/AudioPlugins"
#endif

namespace apb::app
{
    namespace
    {
        /** "1.2.10" vs "1.10.0" -> -1/0/1 */
        int compareVersions (const juce::String& a, const juce::String& b)
        {
            auto pa = juce::StringArray::fromTokens (a, ".", {});
            auto pb = juce::StringArray::fromTokens (b, ".", {});
            for (int i = 0; i < juce::jmax (pa.size(), pb.size()); ++i)
            {
                const auto x = pa[i].getIntValue(), y = pb[i].getIntValue();
                if (x != y) return x < y ? -1 : 1;
            }
            return 0;
        }

        /** Fuer Tests ohne Internet: APB_ASSET_DIR=<ordner mit catalog.json, *.png, *.zip> */
        juce::File devAssetDir()
        {
            const auto d = juce::SystemStats::getEnvironmentVariable ("APB_ASSET_DIR", {});
            return d.isNotEmpty() ? juce::File (d) : juce::File();
        }

       #if JUCE_MAC
        bool runAndWait (const juce::StringArray& cmd, int timeoutMs = 120000)
        {
            juce::ChildProcess cp;
            if (! cp.start (cmd, juce::ChildProcess::wantStdErr))
                return false;
            if (! cp.waitForProcessToFinish (timeoutMs))
            {
                cp.kill();
                return false;
            }
            return cp.getExitCode() == 0;
        }
       #endif

       #if JUCE_WINDOWS
        juce::String quoted (const juce::File& f) { return "\"" + f.getFullPathName() + "\""; }
       #endif

        juce::Result extractZip (const juce::File& zip, const juce::File& dest)
        {
            dest.createDirectory();
           #if JUCE_MAC
            // ditto erhaelt Rechte und Code-Signaturen der Bundles
            if (runAndWait ({ "ditto", "-x", "-k", zip.getFullPathName(), dest.getFullPathName() }))
                return juce::Result::ok();
            return juce::Result::fail ("Entpacken fehlgeschlagen");
           #else
            juce::ZipFile z (zip);
            if (z.getNumEntries() == 0)
                return juce::Result::fail (T ("Download ist kein gültiges ZIP"));
            return z.uncompressTo (dest, true);
           #endif
        }

        struct BundleCopy { juce::File source, dest; };

        juce::Result copyBundles (const juce::Array<BundleCopy>& copies, const juce::File& tempDir)
        {
            if (copies.isEmpty())
                return juce::Result::ok();

            bool writable = true;
            for (auto& c : copies)
                writable = writable && Platform::canWrite (c.dest.getParentDirectory());

            if (writable)
            {
                for (auto& c : copies)
                {
                    c.dest.deleteRecursively();
                   #if JUCE_MAC
                    if (! runAndWait ({ "ditto", c.source.getFullPathName(), c.dest.getFullPathName() }))
                        return juce::Result::fail ("Kopieren nach " + c.dest.getFullPathName() + " fehlgeschlagen");
                    runAndWait ({ "xattr", "-dr", "com.apple.quarantine", c.dest.getFullPathName() });
                   #else
                    if (! c.source.copyDirectoryTo (c.dest))
                        return juce::Result::fail ("Kopieren nach " + c.dest.getFullPathName() + " fehlgeschlagen");
                    for (auto& f : c.dest.findChildFiles (juce::File::findFiles, true, "*.so"))
                        f.setExecutePermission (true);
                   #endif
                }
                return juce::Result::ok();
            }

           #if JUCE_WINDOWS
            // Programmordner brauchen Administratorrechte: alles in einem Rutsch mit einer UAC-Abfrage
            juce::String bat = "@echo off\r\n";
            for (auto& c : copies)
            {
                bat << "if not exist " << quoted (c.dest.getParentDirectory()) << " mkdir " << quoted (c.dest.getParentDirectory()) << "\r\n"
                    << "if exist " << quoted (c.dest) << " rmdir /s /q " << quoted (c.dest) << "\r\n"
                    << "xcopy " << quoted (c.source) << " \"" << c.dest.getFullPathName() << "\\\" /E /I /Y /Q >nul\r\n";
            }
            bat << "exit /b 0\r\n";
            const auto script = tempDir.getChildFile ("install.bat");
            script.replaceWithText (bat);
            Platform::runElevated ("cmd.exe", "/c \"" + quoted (script) + "\"");

            for (auto& c : copies)
                if (! c.dest.getChildFile ("Contents").isDirectory())
                    return juce::Result::fail ("Installation nach " + c.dest.getParentDirectory().getFullPathName()
                                               + T (" nicht möglich (Administratorrechte wurden nicht erteilt?)"));
            return juce::Result::ok();
           #else
            juce::ignoreUnused (tempDir);
            return juce::Result::fail (T ("Keine Schreibrechte für ") + copies.getFirst().dest.getParentDirectory().getFullPathName());
           #endif
        }
    }

    //==============================================================================
    PluginInfo PluginInfo::fromVar (const juce::var& v)
    {
        PluginInfo p;
        p.id          = v["id"].toString();
        p.name        = v.getProperty ("name", p.id).toString();
        p.type        = v.getProperty ("type", "effect").toString();
        p.category    = v.getProperty ("category", "").toString();
        p.description = v.getProperty ("description", "").toString();
        p.version     = v.getProperty ("version", "1.0.0").toString();
        p.colour      = juce::Colour::fromString ("ff" + v.getProperty ("color", "#7c9cff").toString().trimCharactersAtStart ("#"));
        if (auto* tags = v["tags"].getArray())
            for (auto& t : *tags)
                p.tags.add (t.toString());
        p.parameters = v["parameters"];
        p.pads = v["pads"];
        if (auto pack = v["samplePack"]; pack.isObject())
        {
            p.samplePackFile    = pack["file"].toString();
            p.samplePackFolder  = pack.getProperty ("folder", p.id).toString();
            p.samplePackVersion = pack.getProperty ("version", "1").toString();
            p.samplePackBytes   = (juce::int64) pack.getProperty ("size", 0);
        }
        return p;
    }

    //==============================================================================
    juce::String Model::repo()        { return APB_REPO; }
    juce::String Model::releaseBase() { return "https://github.com/" + repo() + "/releases/download/latest/"; }

    /** Sample-Pakete liegen in einem eigenen, dauerhaften Release (aendern sich selten, sind gross). */
    static juce::String samplePackUrl (const PluginInfo& p)
    {
        return "https://github.com/" + Model::repo() + "/releases/download/samples-v" + p.samplePackVersion + "/" + p.samplePackFile;
    }

    Model::Model()
    {
        Platform::appDataDir().createDirectory();
    }

    Model::~Model()
    {
        *alive = false;
        pool.removeAllJobs (true, 15000);
    }

    void Model::post (std::function<void()> fn)
    {
        juce::MessageManager::callAsync ([flag = alive, fn = std::move (fn)]
        {
            if (*flag)
                fn();
        });
    }

    const PluginInfo* Model::find (const juce::String& id) const
    {
        for (auto& p : plugins)
            if (p.id == id)
                return &p;
        return nullptr;
    }

    juce::Image Model::getScreenshot (const juce::String& id) const
    {
        auto it = screenshots.find (id);
        return it != screenshots.end() ? it->second : juce::Image();
    }

    double Model::getProgress (const juce::String& id) const
    {
        auto it = progress.find (id);
        return it != progress.end() ? it->second : 0.0;
    }

    //==============================================================================
    juce::String Model::fetchText (const juce::String& assetName, juce::String& error)
    {
        if (auto dev = devAssetDir(); dev != juce::File())
        {
            const auto f = dev.getChildFile (assetName);
            if (! f.existsAsFile()) error = assetName + " nicht gefunden";
            return f.loadFileAsString();
        }

        int status = 0;
        auto stream = juce::URL (releaseBase() + assetName).createInputStream (
            juce::URL::InputStreamOptions (juce::URL::ParameterHandling::inAddress)
                .withConnectionTimeoutMs (15000)
                .withNumRedirectsToFollow (10)
                .withStatusCode (&status)
                .withExtraHeaders ("User-Agent: AudioPlugins-App"));

        if (stream == nullptr)
        {
            error = "Keine Verbindung zu GitHub";
            return {};
        }
        if (status >= 400)
        {
            error = "Server-Fehler " + juce::String (status);
            return {};
        }
        return stream->readEntireStreamAsString();
    }

    juce::Result Model::downloadAsset (const juce::String& name, const juce::File& target, std::function<void (double)> onProgress,
                                       const juce::String& url)
    {
        target.deleteFile();

        if (auto dev = devAssetDir(); dev != juce::File())
        {
            onProgress (1.0);
            return dev.getChildFile (name).copyFileTo (target) ? juce::Result::ok()
                                                               : juce::Result::fail (name + " nicht gefunden");
        }

        int status = 0;
        auto stream = juce::URL (url.isNotEmpty() ? url : releaseBase() + name).createInputStream (
            juce::URL::InputStreamOptions (juce::URL::ParameterHandling::inAddress)
                .withConnectionTimeoutMs (20000)
                .withNumRedirectsToFollow (10)
                .withStatusCode (&status)
                .withExtraHeaders ("User-Agent: AudioPlugins-App"));

        if (stream == nullptr)
            return juce::Result::fail ("Keine Verbindung zu GitHub");
        if (status >= 400)
            return juce::Result::fail (name + ": Server-Fehler " + juce::String (status));

        juce::FileOutputStream out (target);
        if (out.failedToOpen())
            return juce::Result::fail ("Kann " + target.getFullPathName() + " nicht schreiben");

        const auto total = stream->getTotalLength();
        juce::int64 done = 0;
        juce::HeapBlock<char> buffer (1 << 16);

        while (! stream->isExhausted())
        {
            const auto n = stream->read (buffer, 1 << 16);
            if (n <= 0)
                break;
            out.write (buffer, (size_t) n);
            done += n;
            if (total > 0)
                onProgress ((double) done / (double) total);
        }
        out.flush();

        if (done == 0 || (total > 0 && done < total))
            return juce::Result::fail ("Download von " + name + T (" unvollständig"));
        return juce::Result::ok();
    }

    //==============================================================================
    void Model::refresh()
    {
        if (loading)
            return;

        loading = true;
        message = "Lade Plugin-Katalog ...";
        sendChangeMessage();

        pool.addJob ([this]
        {
            juce::String error;
            auto text = fetchText ("catalog.json", error);
            const auto cache = Platform::appDataDir().getChildFile ("catalog.json");

            bool fromCache = false;
            if (error.isNotEmpty() && cache.existsAsFile())
            {
                text = cache.loadFileAsString();
                fromCache = true;
            }

            juce::Array<PluginInfo> list;
            const auto parsed = juce::JSON::parse (text);
            if (auto* arr = parsed["plugins"].getArray())
                for (auto& v : *arr)
                    list.add (PluginInfo::fromVar (v));
            else if (error.isEmpty())
                error = T ("Katalog ist ungültig");

            if (error.isEmpty())
                cache.replaceWithText (text);

            post ([this, list, error, fromCache]
            {
                loading = false;
                if (! list.isEmpty())
                    plugins = list;

                if (error.isEmpty())
                    message = juce::String (plugins.size()) + T (" Plugins verfügbar");
                else if (fromCache)
                    message = "Offline (" + error + ") - zeige zuletzt geladenen Katalog";
                else
                    message = "Fehler: " + error;

                sendChangeMessage();

                // Screenshots im Hintergrund laden (mit Cache)
                for (auto& p : plugins)
                {
                    pool.addJob ([this, id = p.id, version = p.version]
                    {
                        const auto file = Platform::appDataDir().getChildFile ("cache").getChildFile (id + "-" + version + ".png");
                        if (! file.existsAsFile())
                        {
                            file.getParentDirectory().createDirectory();
                            const auto tmp = file.getSiblingFile (file.getFileName() + ".part");
                            if (downloadAsset (id + ".png", tmp, [] (double) {}).wasOk())
                                tmp.moveFileTo (file);
                            tmp.deleteFile();
                        }

                        auto img = juce::ImageFileFormat::loadFrom (file);
                        if (img.isValid())
                            post ([this, id, img] { screenshots[id] = img; sendChangeMessage(); });
                    });
                }
            });
        });
    }

    //==============================================================================
    juce::var Model::loadState() const
    {
        const juce::ScopedLock sl (stateLock);
        auto v = juce::JSON::parse (Platform::appDataDir().getChildFile ("installed.json"));
        return v.isObject() ? v : juce::var (new juce::DynamicObject());
    }

    void Model::saveState (const juce::var& v) const
    {
        const juce::ScopedLock sl (stateLock);
        Platform::appDataDir().createDirectory();
        Platform::appDataDir().getChildFile ("installed.json").replaceWithText (juce::JSON::toString (v));
    }

    juce::String Model::getInstalledVersion (const juce::String& id) const
    {
        // eigene Installationen der App und die des Setups - die neuere Version zaehlt
        auto version = loadState().getProperty (id, {}).toString();
        for (auto& f : Platform::setupManifests())
        {
            const auto v = juce::JSON::parse (f).getProperty (id, {}).toString();
            if (v.isNotEmpty() && (version.isEmpty() || compareVersions (v, version) > 0))
                version = v;
        }
        return version;
    }

    juce::Array<juce::File> Model::getInstalledBundles (const PluginInfo& p) const
    {
        juce::Array<juce::File> result;
        const auto vst3 = Platform::vst3Dir().getChildFile (p.name + ".vst3");
        if (vst3.exists()) result.add (vst3);
        if (Platform::auDir() != juce::File())
        {
            const auto au = Platform::auDir().getChildFile (p.name + ".component");
            if (au.exists()) result.add (au);
        }
        return result;
    }

    Status Model::getStatus (const PluginInfo& p) const
    {
        if (getInstalledBundles (p).isEmpty())
            return Status::notInstalled;
        const auto v = getInstalledVersion (p.id);
        // fehlende Samples werden ueber "Aktualisieren" nachgeladen
        return (v.isEmpty() || compareVersions (v, p.version) < 0 || ! hasSamples (p)) ? Status::updateAvailable : Status::installed;
    }

    bool Model::hasSamples (const PluginInfo& p) const
    {
        if (! p.hasSamplePack())
            return true;
        for (auto& d : Platform::sampleDirs())
            if (d.getChildFile (p.samplePackFolder).getChildFile ("version.txt").loadFileAsString().trim() == p.samplePackVersion)
                return true;
        return false;
    }

    juce::Result Model::installSamples (const PluginInfo& p, const juce::File& temp, std::function<void (double)> onProgress)
    {
        const auto zip = temp.getChildFile (p.samplePackFile);
        auto r = downloadAsset (p.samplePackFile, zip, onProgress, samplePackUrl (p));
        if (r.failed())
            return juce::Result::fail (T ("Sample-Paket: ") + r.getErrorMessage());

        // erst entpacken, dann den alten Ordner ersetzen (kein halbes Paket bei Fehlern)
        const auto unpacked = temp.getChildFile (p.id + "-samples");
        r = extractZip (zip, unpacked);
        zip.deleteFile();
        if (r.failed())
            return juce::Result::fail (T ("Sample-Paket: ") + r.getErrorMessage());

        auto source = unpacked;
        if (! source.getChildFile ("version.txt").existsAsFile())          // ZIP mit Unterordner
            for (auto& d : unpacked.findChildFiles (juce::File::findDirectories, false))
                if (d.getChildFile ("version.txt").existsAsFile())
                    source = d;

        const auto dest = Platform::userSampleDir().getChildFile (p.samplePackFolder);
        dest.getParentDirectory().createDirectory();
        dest.deleteRecursively();
        if (! source.moveFileTo (dest) && ! source.copyDirectoryTo (dest))
            return juce::Result::fail (T ("Samples konnten nicht nach ") + dest.getFullPathName() + T (" kopiert werden"));
        return juce::Result::ok();
    }

    void Model::install (const juce::StringArray& ids)
    {
        juce::Array<PluginInfo> todo;
        for (auto& id : ids)
            if (auto* p = find (id); p != nullptr && ! busy.contains (id))
            {
                todo.add (*p);
                busy.add (id);
                progress[id] = 0.0;
            }

        if (todo.isEmpty())
            return;

        message = todo.size() == 1 ? todo[0].name + " wird installiert ..." : juce::String (todo.size()) + " Plugins werden installiert ...";
        sendChangeMessage();

        pool.addJob ([this, todo]
        {
            const auto temp = juce::File::getSpecialLocation (juce::File::tempDirectory)
                                  .getChildFile ("AudioPlugins-" + juce::String::toHexString (juce::Random::getSystemRandom().nextInt64()));
            temp.createDirectory();

            juce::Array<BundleCopy> copies;
            juce::StringArray errors, okIds, okVersions;

            for (auto& p : todo)
            {
                const bool needSamples = ! hasSamples (p);
                const auto pluginShare = needSamples ? 0.15 : 0.85;   // Fortschrittsanteil des Plugin-Downloads
                const auto zip = temp.getChildFile (p.id + ".zip");
                auto r = downloadAsset (p.id + "-" + Platform::osKey() + ".zip", zip, [this, id = p.id, pluginShare] (double x)
                {
                    post ([this, id, x, pluginShare] { progress[id] = pluginShare * x; sendChangeMessage(); });
                });

                const auto dir = temp.getChildFile (p.id);
                if (r.wasOk())
                    r = extractZip (zip, dir);

                if (r.failed())
                {
                    errors.add (p.name + ": " + r.getErrorMessage());
                    continue;
                }

                int found = 0;
                for (auto& b : dir.findChildFiles (juce::File::findDirectories, false, "*.vst3"))
                {
                    copies.add ({ b, Platform::vst3Dir().getChildFile (b.getFileName()) });
                    ++found;
                }
                if (Platform::auDir() != juce::File())
                    for (auto& b : dir.findChildFiles (juce::File::findDirectories, false, "*.component"))
                    {
                        copies.add ({ b, Platform::auDir().getChildFile (b.getFileName()) });
                        ++found;
                    }

                if (found > 0 && needSamples)
                {
                    post ([this, name = p.name] { message = name + T (": Samples werden geladen ..."); sendChangeMessage(); });
                    const auto sr = installSamples (p, temp, [this, id = p.id] (double x)
                    {
                        post ([this, id, x] { progress[id] = 0.15 + 0.8 * x; sendChangeMessage(); });
                    });
                    if (sr.failed())
                    {
                        errors.add (p.name + ": " + sr.getErrorMessage());
                        continue;
                    }
                }

                if (found == 0)
                    errors.add (p.name + T (": Paket enthält kein Plugin"));
                else
                {
                    okIds.add (p.id);
                    okVersions.add (p.version);
                }
            }

            const auto copyResult = copyBundles (copies, temp);
            if (copyResult.failed())
            {
                errors.add (copyResult.getErrorMessage());
                okIds.clear();
            }
            else if (! okIds.isEmpty())
            {
                auto state = loadState();
                for (int i = 0; i < okIds.size(); ++i)
                    state.getDynamicObject()->setProperty (okIds[i], okVersions[i]);
                saveState (state);
            }

            temp.deleteRecursively();

            post ([this, todo, errors, okIds]
            {
                for (auto& p : todo)
                {
                    busy.removeString (p.id);
                    progress.erase (p.id);
                }

                if (errors.isEmpty())
                    message = okIds.size() == 1 ? (todo[0].name + " ist installiert - jetzt in der DAW neu scannen")
                                                : (juce::String (okIds.size()) + " Plugins installiert - jetzt in der DAW neu scannen");
                else
                {
                    message = "Installation fehlgeschlagen";
                    juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon,
                                                            "Installation fehlgeschlagen", errors.joinIntoString ("\n"));
                }
                sendChangeMessage();
            });
        });
    }

    void Model::uninstall (const juce::String& id)
    {
        const auto* info = find (id);
        if (info == nullptr || busy.contains (id))
            return;

        const auto bundles = getInstalledBundles (*info);
        busy.add (id);
        const auto name = info->name;
        const auto samples = info->hasSamplePack() ? Platform::userSampleDir().getChildFile (info->samplePackFolder) : juce::File();
        sendChangeMessage();

        pool.addJob ([this, id, name, bundles, samples]
        {
            bool writable = true;
            for (auto& b : bundles)
                writable = writable && Platform::canWrite (b.getParentDirectory());

            if (writable)
            {
                for (auto& b : bundles)
                    b.deleteRecursively();
            }
            else
            {
               #if JUCE_WINDOWS
                juce::String args = "/c";
                for (auto& b : bundles)
                    args << (args == "/c" ? " " : " & ") << "rmdir /s /q " << quoted (b);
                Platform::runElevated ("cmd.exe", args);
               #endif
            }

            bool removed = true;
            for (auto& b : bundles)
                removed = removed && ! b.exists();

            if (removed && samples != juce::File())
                samples.deleteRecursively();   // nur die vom Benutzer (per App) installierten Samples

            if (removed)
            {
                auto state = loadState();
                state.getDynamicObject()->removeProperty (id);
                saveState (state);
            }

            post ([this, id, name, removed]
            {
                busy.removeString (id);
                message = removed ? name + " wurde entfernt" : name + " konnte nicht entfernt werden";
                sendChangeMessage();
            });
        });
    }
}
