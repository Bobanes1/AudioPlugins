# AudioPlugins – Arbeitsanleitung für Claude

Dieses Repository ist eine "Plugin-Fabrik": Jedes Plugin unter `plugins/<Id>/` wird
automatisch als **VST3** (Windows/macOS/Linux) und **Audio Unit** (macOS, für Logic Pro)
gebaut und in der Web-App (`web/`, GitHub Pages) zum Download angeboten.
Der Nutzer spricht Deutsch – antworte auf Deutsch, Texte in plugin.json auf Deutsch.

## Aufbau

```
plugins/<Id>/plugin.json        Metadaten + Parameter (einzige Quelle der Wahrheit)
plugins/<Id>/Source/<Id>.cpp    DSP-Code: Klasse erbt von apb::PluginBase
shared/PluginBase.*             Parameter aus JSON, State, Busse, Editor-Anbindung
shared/GenericEditor.*          Oberfläche wird automatisch aus den Parametern gebaut
shared/LookAndFeel.*            Einheitliches Design (Akzentfarbe aus plugin.json)
cmake/AudioPlugin.cmake         apb_add_plugin(): liest plugin.json, ruft juce_add_plugin
tools/PluginTester/             Headless VST3-Host: lädt Plugins, prüft Audio auf NaN/Stille
scripts/new_plugin.py           Neues Plugin aus Vorlage anlegen
scripts/package.py              ZIPs für Downloads bauen
scripts/screenshots.py          Test + Screenshots der Oberflächen (Linux, xvfb)
scripts/build_catalog.py        web/plugins.js aus allen plugin.json erzeugen
web/                            Web-App (statisch, GitHub Pages)
.github/workflows/build.yml     CI: Build Win/Mac/Linux → Release "latest" → Pages
```

JUCE 8 wird per CMake FetchContent geholt (Tag in `CMakeLists.txt`).

## Ein neues Plugin erstellen (Ablauf)

1. **Anlegen:** `python3 scripts/new_plugin.py "Name" --type effect|instrument --category <Kat> --color "#rrggbb" --description "..."`
   - Name nur ASCII (Umlaute werden automatisch umgeschrieben), ID = Ordnername in CamelCase.
   - Vergibt einen eindeutigen 4-stelligen `code` – **nie** den Code eines bestehenden Plugins ändern
     (DAWs identifizieren Plugins darüber; Änderung = Projekte finden das Plugin nicht mehr).
2. **plugin.json** ausfüllen: Beschreibung, `tags`, `vst3Categories`, `tailSeconds` (Hall/Delay),
   optional `layout` (Reihen von Parameter-IDs für die Oberfläche, max. ~6 pro Reihe).
3. **Parameter** in `parameters` definieren:
   - `{"id","name","type":"float","min","max","default","unit","centre"|"skew","step","description"}`
   - `{"id","name","type":"choice","choices":[...],"default":<index>}`
   - `{"id","name","type":"bool","default":true|false}`
   - Einheiten: `dB`, `Hz` (Anzeige als kHz ab 1000), `ms` (Anzeige als s ab 1000), `%`, `ct`, `st` …
   - Frequenzen/Zeiten immer mit `centre` (logarithmisches Gefühl). Parameter-IDs nach Veröffentlichung
     nicht mehr umbenennen (gespeicherte Projekte).
4. **DSP** in `Source/<Id>.cpp` implementieren:
   - `prepare(sampleRate, maxBlock)`, `process(buffer, midi)`, optional `resetState()`.
   - Werte lesen: `get("id")` (echte Einheit), `getChoice("id")`, `getBool("id")`,
     in Synth-Voices `raw("id")->load()` (Zeiger im Konstruktor holen).
   - `getHostBpm()` für Tempo-Sync. Bei Latenz `setLatencySamples()` in `prepare` setzen.
   - Echtzeit-Regeln: keine Allokation/Locks/Logs in `process`; Parameter mit
     `juce::SmoothedValue` glätten; Feedback-Pfade begrenzen (z.B. `std::tanh`);
     für Verzerrung `juce::dsp::Oversampling`. Mono und Stereo müssen funktionieren.
   - Instrumente: `juce::Synthesiser` + eigene Voice (siehe `plugins/NovaSynth`), `buffer` ist bereits leer,
     das Bildschirm-Keyboard ist automatisch dabei.
   - Gute Vorbilder: `WarmDrive` (Oversampling, Dry/Wet), `EchoSpace` (Delay, Sync), `NovaSynth` (Synth).
5. **Lokal bauen & testen** (Linux-Container):
   ```bash
   cmake -S . -B build -DCMAKE_BUILD_TYPE=Release -DAPB_BUILD_TESTER=ON -DAPB_STANDALONE=ON -DAPB_PLUGINS="<Id>"
   cmake --build build --config Release -j4
   xvfb-run -a build/PluginTester_artefacts/Release/PluginTester build/<Id>_artefacts/Release/VST3/*.vst3
   ```
   - Der Tester muss `OK` melden (lädt, erzeugt Ton, keine NaN/Inf, Peak < 8, State speichern/laden).
   - Oberfläche prüfen: `xvfb-run -a -s "-screen 0 1400x1000x24" python3 scripts/screenshots.py --build-dir build --out web/img`
     und das PNG in `web/img/<Id>.png` ansehen (Layout, abgeschnittene Texte?).
   - Abhängigkeiten, falls frisch: `apt-get install -y libasound2-dev libxrandr-dev libxinerama-dev libxcursor-dev libxcomposite-dev libfontconfig1-dev xvfb imagemagick`.
   - Optional schneller: `-DFETCHCONTENT_SOURCE_DIR_JUCE=<lokaler JUCE-Clone>`.
6. `python3 scripts/build_catalog.py` ausführen (aktualisiert `web/plugins.js`), Screenshot committen.
7. **Committen & pushen.** CI baut alle Systeme. Auf dem Default-Branch wird das Release `latest`
   ersetzt und die Web-App neu veröffentlicht – dann ist das Plugin herunterladbar.

## Konventionen

- Code-Kommentare und UI-Texte auf Deutsch, Bezeichner auf Englisch.
- Keine Warnungen einführen (CI nutzt `juce_recommended_warning_flags`).
- Version in plugin.json erhöhen, wenn sich ein veröffentlichtes Plugin hörbar ändert.
- Hersteller ist "AudioPlugins" (Manufacturer-Code `Apls`) – nicht ändern.
