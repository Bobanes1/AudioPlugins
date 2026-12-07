# AudioPlugins – Arbeitsanleitung für Claude

Dieses Repository ist eine "Plugin-Fabrik": Jedes Plugin unter `plugins/<Id>/` wird
automatisch als **VST3** (Windows/macOS/Linux) und **Audio Unit** (macOS, für Logic Pro)
gebaut und über die Desktop-App **AudioPlugins** (`app/`) mit einem Klick installiert. Ausgeliefert wird ein
Setup pro System (Windows-Setup.exe per Inno Setup, macOS-.pkg, Linux-Setup.tar.gz), das App **und** alle
Plugins installiert und `installed-by-setup.json` schreibt (die App erkennt so die mitinstallierten Versionen). Die App lädt `catalog.json`, Screenshots und
Plugin-ZIPs aus dem GitHub-Release `latest`.
Der Nutzer spricht Deutsch – antworte auf Deutsch, Texte in plugin.json auf Deutsch.

## Aufbau

```
plugins/<Id>/plugin.json        Metadaten + Parameter (einzige Quelle der Wahrheit)
plugins/<Id>/Source/<Id>.cpp    DSP-Code: Klasse erbt von apb::PluginBase
shared/PluginBase.*             Parameter aus JSON, State, Busse, Editor-Anbindung
shared/GenericEditor.*          Oberfläche wird automatisch aus den Parametern gebaut
shared/LookAndFeel.*            Einheitliches Design (Akzentfarbe aus plugin.json)
shared/dsp/                     Wiederverwendbare DSP-Bausteine (z.B. FdnReverb.h)
app/Source/                     Desktop-App: Model.* (Katalog, Download, Installation),
                                Platform.cpp (Ordner, UAC unter Windows), MainComponent.* (UI)
cmake/AudioPlugin.cmake         apb_add_plugin(): liest plugin.json, ruft juce_add_plugin
tools/PluginTester/             Headless VST3-Host: lädt Plugins, prüft Audio auf NaN/Stille
scripts/new_plugin.py           Neues Plugin aus Vorlage anlegen
scripts/package.py              Plugin-ZIPs für Downloads bauen
scripts/package_app.py          Setup bauen: App + Plugins (.exe per Inno Setup / .pkg / .tar.gz)
scripts/screenshots.py          Test + Screenshots der Oberflächen (Linux, xvfb) -> screenshots/
scripts/build_catalog.py        catalog.json für die App aus allen plugin.json erzeugen
.github/workflows/build.yml     CI: Build Win/Mac/Linux → Release "latest" (App, Plugins, Katalog, Screenshots)
```

JUCE 8 wird per CMake FetchContent geholt (Tag in `CMakeLists.txt`).

## Ein neues Plugin erstellen (Ablauf)

1. **Anlegen:** `python3 scripts/new_plugin.py "Name" --type effect|instrument --category <Kat> --color "#rrggbb" --description "..."`
   - Name nur ASCII (Umlaute werden automatisch umgeschrieben), ID = Ordnername in CamelCase.
   - Vergibt einen eindeutigen 4-stelligen `code` – **nie** den Code eines bestehenden Plugins ändern
     (DAWs identifizieren Plugins darüber; Änderung = Projekte finden das Plugin nicht mehr).
2. **plugin.json** ausfüllen: Beschreibung, `tags`, `vst3Categories`, `tailSeconds` (Hall/Delay),
   optional `layout` (Reihen von Parameter-IDs für die Oberfläche, max. ~6 pro Reihe).
   - `presets`: **4–6 Werks-Presets** pro Plugin: `[{"name":"Vocal Plate","values":{"mode":2,"decay":2.2}}]`
     (Choice = Index, Bool = true/false, nicht genannte Parameter = Standardwert). Erscheinen in der
     Preset-Leiste und als Programme in der DAW; Nutzer können eigene Presets speichern.
   - `meters`: Pegelanzeigen, Standard `["in","out"]` (Effekte) bzw. `["out"]` (Instrumente);
     `"gr"` ergänzt eine Gain-Reduction-Anzeige (im DSP `setGainReduction(dB)` aufrufen).
   - `"display": "eq"`: Frequenzgangkurve + Live-Spektrum über den Reglern; im DSP
     `getResponseDb(hz)` überschreiben (siehe `ClearEQ`).
   - `"sidechain": true` (nur Effekte): optionaler Sidechain-Eingang, im DSP `getSidechain()`
     (nullptr, wenn in der DAW nicht verbunden – dann auf das eigene Signal zurückfallen).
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
   - `getHostBpm()` für Tempo-Sync, `getHostPpq()`/`isHostPlaying()` für taktgenaue Modulation. Bei Latenz `setLatencySamples()` in `prepare` setzen.
   - Echtzeit-Regeln: keine Allokation/Locks/Logs in `process`; Parameter mit
     `juce::SmoothedValue` glätten; Feedback-Pfade begrenzen (z.B. `std::tanh`);
     für Verzerrung `juce::dsp::Oversampling`. Mono und Stereo müssen funktionieren.
   - Bausteine in `shared/dsp/`: `Svf.h` (TPT-Filter, OnePole), `Oscillators.h` (PolyBLEP, Rauschen),
     `Dynamics.h` (Envelope-Follower, Kompressor-Kennlinie, dB-Helfer), `FdnReverb.h` (Hall, DelayLine),
     `Biquad.h` (RBJ-EQ-Bänder, Butterworth-Cuts 12/24/48 dB, `magnitudeDb` für Kurven),
     `Wavetable.h` (bandbegrenzte, morphende Wavetables Saw/Square/Formant/Glas).
   - Instrumente: `juce::Synthesiser` + eigene Voice (siehe `plugins/NovaSynth`), `buffer` ist bereits leer,
     das Bildschirm-Keyboard ist automatisch dabei. Drum-Instrumente: `"pads": [{"note":36,"name":"Kick"}, ...]`
     in plugin.json ersetzt das Keyboard durch Pads; GM-Drum-Belegung verwenden (siehe `GrooveKit`).
   - Gute Vorbilder: `WarmDrive` (Oversampling, Dry/Wet), `EchoSpace` (Delay, Sync), `AuroraVerb` (Hall,
     `shared/dsp/FdnReverb.h`), `NovaSynth` (Synth), `GrooveKit` (Drums, sample-genaues MIDI, Sample-Kits mit Hintergrund-Lader, Mixer),
     `PunchComp` (Kompressor, Sidechain, GR-Meter), `Pump` (Song-Position), `TripleSquash` (Multiband),
     `DustBox` (Lo-Fi, Modulation), `SubBoom` (monophon mit eigenem Notenstapel, Glide),
     `HyperSaw` (Unison), `StringPluck` (Physical Modeling, exakte Stimmung),
     `ClearEQ` (EQ mit Kurve/Spektrum), `VoxChain` (Kette aus mehreren Stufen, De-Esser, Sends),
     `GlitchLab` (Ringpuffer, taktgenaue Ereignisse), `PrismFM` (FM, Operator-Matrix), `HaloPad` (Wavetables, Chorus).
5. **Lokal bauen & testen** (Linux-Container):
   ```bash
   cmake -S . -B build -DCMAKE_BUILD_TYPE=Release -DAPB_BUILD_TESTER=ON -DAPB_STANDALONE=ON -DAPB_PLUGINS="<Id>"
   cmake --build build --config Release -j4
   xvfb-run -a build/PluginTester_artefacts/Release/PluginTester build/<Id>_artefacts/Release/VST3/*.vst3
   ```
   - Der Tester muss `OK` melden (lädt, erzeugt Ton, keine NaN/Inf, Peak < 8, State speichern/laden,
     **jedes Preset** klingt). Er spielt Noten 60/64 und einen GM-Drum-Groove, Effekte bekommen Sinus+Rauschen
     und am Sidechain einen Kick-Puls (120 BPM). Mit `APB_RENDER_DIR=<ordner>` schreibt er WAVs zum Nachmessen,
     bei Effekten auch das Eingangssignal als `<Name>-in.wav` (Frequenzgang = Aus/Ein).
     `APB_NO_DRUMS=1` lässt den Drum-Groove weg (z.B. für Tonhöhenmessungen),
     `APB_PARAMS="Name=Wert;Name2=Wert"` setzt Parameter vor dem Test (Name/Wert wie in der DAW angezeigt).
   - Oberfläche prüfen: `xvfb-run -a -s "-screen 0 1400x1000x24" python3 scripts/screenshots.py --build-dir build`
     und das PNG in `screenshots/<Id>.png` ansehen (Layout, abgeschnittene Texte?).
   - Abhängigkeiten, falls frisch: `apt-get install -y libasound2-dev libxrandr-dev libxinerama-dev libxcursor-dev libxcomposite-dev libfontconfig1-dev xvfb imagemagick`.
   - Optional schneller: `-DFETCHCONTENT_SOURCE_DIR_JUCE=<lokaler JUCE-Clone>`.
6. **Committen & pushen.** CI baut alle Systeme. Auf dem Default-Branch wird das Release `latest`
   ersetzt – danach zeigt die App das neue Plugin (Button "Aktualisieren").

## Desktop-App testen (Linux-Container)

```bash
cmake --build build --config Release --target AudioPluginsApp -j4
python3 scripts/package.py --build-dir build --out /tmp/assets --os linux
python3 scripts/build_catalog.py --out /tmp/assets/catalog.json && cp screenshots/*.png /tmp/assets/
HOME=/tmp/apphome APB_ASSET_DIR=/tmp/assets xvfb-run -a build/AudioPluginsApp_artefacts/Release/AudioPlugins
```
`APB_ASSET_DIR` ersetzt den Download aus dem Release durch einen lokalen Ordner. Bedienen per `xdotool`,
Bildschirmfoto per `import -window root`. UI-Texte mit Umlauten immer über `T("…")` (App) bzw.
`apb::tr("…")` (Plugins) – ein `juce::String` direkt aus `const char*` ist nur ASCII.

## Konventionen

- Code-Kommentare und UI-Texte auf Deutsch, Bezeichner auf Englisch.
- Keine Warnungen einführen (CI nutzt `juce_recommended_warning_flags`).
- Version in plugin.json erhöhen, wenn sich ein veröffentlichtes Plugin hörbar ändert.
- Hersteller ist "AudioPlugins" (Manufacturer-Code `Apls`) – nicht ändern.
- Keine Namen, Logos oder Samples fremder Produkte verwenden. Wünscht der Nutzer "ein X-Plugin"
  (z.B. eines bekannten Herstellers), ein eigenständiges Plugin derselben Gattung mit eigenem Namen bauen.
- Erlaubt sind frei lizenzierte Community-Samples (CC0 / CC-BY) – Lizenz vorher prüfen, Urheber in
  `CREDITS.txt`, README und Plugin-Beschreibung nennen. Samples kommerzieller Produkte bleiben verboten.

## Sample-Pakete (Groove Kit)

- Große Samples kommen **nicht ins Git**: `tools/drumsamples/build_samplepack.py --out <ordner>` baut sie aus den
  Quell-Kits (partieller Git-Klon, nur benötigte Dateien) → `<Kit>/*.flac` + `kit.json`, `CREDITS.txt`, `version.txt`.
- Die CI (Job „Sample-Paket“) baut das ZIP (`GrooveKit-Samples.zip`, Inhalt direkt im Wurzelordner) bzw. holt es aus
  dem Cache und legt das dauerhafte Release `samples-v1` an, falls es fehlt. `"samplePack": {"file", "folder", "version"}`
  in plugin.json verweist darauf. Neue Samples → neue Version N (plugin.json, PACK_VERSION, Release-Name in build.yml).
- Die App lädt das Paket beim Installieren nach `<Benutzer-Daten>/AudioPlugins/Samples/<folder>`, die Setups
  bringen es mit (CI lädt es per `gh release download`). Das Plugin sucht zuerst in `APB_SAMPLE_DIR` (Tests).
- Lokal testen: `APB_SAMPLE_DIR=<pack>/ APB_PARAMS="Kit=Jazz" xvfb-run -a build/PluginTester_artefacts/Release/PluginTester …`
  (der Tester rendert offline – Groove Kit lädt Kits dann synchron).
