# AudioPlugins 🎛️

Eigene Audio-Plugins als **VST3** und **Audio Unit** – für **Ableton Live, Logic Pro, FL Studio**,
Bitwig, Reaper, Cubase & Co. – plus die Desktop-App **AudioPlugins**, die sie mit einem Klick installiert.

## Setup herunterladen

**[Releases → latest](https://github.com/Bobanes1/AudioPlugins/releases/tag/latest)**

Das Setup installiert die App **und gleich alle Plugins** – danach nur noch die DAW starten.

| System | Datei | So geht's |
|---|---|---|
| **Windows** | `AudioPlugins-Windows-Setup.exe` | Starten und dem Assistenten folgen. Installiert die App (Startmenü, optional Desktop) und die Plugins nach `C:\Program Files\Common Files\VST3`. Einzelne Plugins lassen sich abwählen. Bei der SmartScreen-Warnung „Weitere Informationen“ → „Trotzdem ausführen“. Deinstallieren über *Einstellungen → Apps*. |
| **macOS** | `AudioPlugins-macOS-Setup.pkg` | Doppelklick → Installer. Installiert die App nach „Programme“ und die Plugins als VST3 **und Audio Unit** (Logic Pro). Das Paket ist nicht notarisiert: bei der Warnung *Systemeinstellungen → Datenschutz & Sicherheit → „Dennoch öffnen“* (oder Rechtsklick → „Öffnen“). |
| **Linux** | `AudioPlugins-Linux-Setup.tar.gz` | Entpacken, `./AudioPlugins-Setup/install.sh` ausführen (App + Plugins nach `~/.vst3`; `--app-only` nur die App). |

Danach in der DAW nach neuen Plugins suchen lassen – Hersteller: **AudioPlugins**. Neue Plugins und
Updates installiert die App mit einem Klick (Plugins auswählen → **Installieren**), sie kann Plugins
auch wieder entfernen.

## Plugins

| Plugin | Art | Beschreibung |
|---|---|---|
| **Aurora Verb** | Effekt · Reverb | Üppiger algorithmischer Hall (8-faches FDN), Modi Room / Hall / Plate / Nebula, Modulation |
| **Echo Space** | Effekt · Delay | Stereo-Delay mit Tempo-Sync, Ping-Pong, Tape-Wobble |
| **Warm Drive** | Effekt · Distortion | Analoge Sättigung (Tube/Tape/Fuzz), 4x Oversampling |
| **Punch Comp** | Effekt · Dynamics | Kompressor mit Clean/Opto/Vintage, Soft-Knee, Sidechain, Auto-Makeup, GR-Anzeige |
| **Pump** | Effekt · Modulation | Volume-Shaper für Sidechain-Pumpen im Songtempo oder per Sidechain-Kick |
| **Triple Squash** | Effekt · Dynamics | Drei-Band-Kompressor mit Aufwärts- und Abwärtskompression |
| **Clear EQ** | Effekt · EQ | 7-Band-EQ (Low/High Cut bis 48 dB/Okt, Shelves, 3 Bells) mit Kurve und Live-Spektrum |
| **Vox Chain** | Effekt · Vocals | Vocal-Kette: Gate, Low Cut, EQ, Kompressor, De-Esser, Sättigung, Delay- und Plate-Send |
| **Glitch Lab** | Effekt · Kreativ | Taktgenaue Stutter, Reverse, Tape Stop und Trance-Gate – per Schalter oder Zufall |
| **Dust Box** | Effekt · Lo-Fi | Bitcrusher, Downsampling, Wow & Flutter, Vinyl-Knistern, Telefon/Radio-Filter |
| **Groove Kit** | Instrument · Drums | Akustische Multisample-Drums (Studio, Vintage, Jazz) + Electronic-Kit, Velocity-Ebenen & Round-Robin, Mixer pro Trommel, Glue, Room |
| **Nova Synth** | Instrument · Synth | Polyphoner Zwei-Oszillator-Synth mit Filter & ADSR |
| **Hyper Saw** | Instrument · Synth | Supersaw mit bis zu 7 Sägezähnen pro Stimme, Stereo-Spread, Sub, Filter |
| **Sub Boom** | Instrument · Bass | Monophoner 808-Bass mit Glide, Pitch-Hüllkurve, Drive und Click |
| **Prism FM** | Instrument · Synth | 4-Operator-FM-Synth mit 8 Algorithmen: E-Piano, Glocken, Bässe, Brass |
| **Halo Pad** | Instrument · Synth | Flächen-Synth mit morphenden Wavetables, Unison, Filterbewegung, Chorus und Hall |
| **String Pluck** | Instrument · Physical Modeling | Gezupfte Saiten (Gitarre, Harfe, Koto) – ganz ohne Samples |

Alle Plugins haben **Werks-Presets** (eigene Presets lassen sich speichern) und **Pegelanzeigen**. Punch Comp und Pump besitzen einen **Sidechain-Eingang** – in der DAW einfach
eine Spur (z.B. die Kick) auf den Sidechain des Plugins routen.

Ohne App: Die einzelnen Plugin-ZIPs (`<Plugin>-windows.zip`, `-macos.zip`, `-linux.zip`) liegen ebenfalls
im Release, jeweils mit Installationsanleitung.

## Neues Plugin erstellen

Claude (Claude Code mit diesem Repository) einfach beschreiben, was das Plugin tun soll – oder in der
App im Tab **„Neues Plugin“** den Auftrag zusammenstellen und kopieren. Claude programmiert und testet
das Plugin; nach dem Push baut GitHub Actions alles für Windows, macOS und Linux und die App zeigt
das neue Plugin an (Button „Aktualisieren“).

Technische Details und der genaue Ablauf: [CLAUDE.md](CLAUDE.md).

## Selbst bauen

Voraussetzungen: CMake ≥ 3.22, C++17-Compiler (Xcode / Visual Studio 2022 / GCC), Git.
Linux zusätzlich: `libasound2-dev libcurl4-openssl-dev libfreetype-dev libfontconfig1-dev libx11-dev libxrandr-dev libxinerama-dev libxcursor-dev libxcomposite-dev`.

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release
```

Optionen: `-DAPB_PLUGINS="AuroraVerb;GrooveKit"` (nur bestimmte Plugins), `-DAPB_BUILD_APP=OFF`
(ohne Desktop-App), `-DAPB_COPY_AFTER_BUILD=ON` (direkt in den Plugin-Ordner installieren),
`-DAPB_STANDALONE=ON` (Plugins zusätzlich als eigenständige Apps), `-DAPB_BUILD_TESTER=ON` (Test-Host).

## Lizenz

Die Plugins und die App basieren auf dem [JUCE-Framework](https://juce.com) (AGPLv3 bzw. JUCE-Lizenz).

### Drum-Samples (Groove Kit)

Groove Kit nutzt frei lizenzierte Community-Drumkits. Für das Plugin wurden sie zu Stereo gemischt,
ausgewählt, gekürzt und nach 16 Bit gewandelt (`tools/drumsamples/build_samplepack.py`):

- **Studio:** DRSKit von [DrumGizmo](https://drumgizmo.org) (Lars Muldjord, Bent Bisballe Nyeng) und Jes Eiler / DRSDrums,
  SFZ-Port von kinwie – [CC-BY 4.0](https://creativecommons.org/licenses/by/4.0/)
- **Vintage:** MuldjordKit von DrumGizmo (Lars Muldjord, Bent Bisballe Nyeng), SFZ-Port von kinwie – [CC-BY 4.0](https://creativecommons.org/licenses/by/4.0/)
- **Jazz:** Big Rusty Drums von Karoryfer Samples – CC0 (gemeinfrei)

Das Sample-Paket liegt im Release `samples-v1` und wird von Setup und App automatisch mitinstalliert.
