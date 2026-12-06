# AudioPlugins 🎛️

Eigene Audio-Plugins als **VST3** und **Audio Unit** – für **Ableton Live, Logic Pro, FL Studio**,
Bitwig, Reaper, Cubase & Co. auf macOS, Windows und Linux.

**Web-App mit allen Plugins & Downloads:** https://bobanes1.github.io/AudioPlugins/

| Plugin | Art | Beschreibung |
|---|---|---|
| **Warm Drive** | Effekt · Distortion | Analoge Sättigung (Tube/Tape/Fuzz), 4x Oversampling |
| **Echo Space** | Effekt · Delay | Stereo-Delay mit Tempo-Sync, Ping-Pong, Tape-Wobble |
| **Nova Synth** | Instrument · Synth | Polyphoner Zwei-Oszillator-Synth mit Filter & ADSR |

## Herunterladen & installieren

Downloads: [Releases → latest](https://github.com/bobanes1/AudioPlugins/releases/tag/latest)

| System | Datei | Ziel-Ordner |
|---|---|---|
| macOS | `<Plugin>-macos.zip` | `.vst3` → `~/Library/Audio/Plug-Ins/VST3`<br>`.component` → `~/Library/Audio/Plug-Ins/Components` (Logic) |
| Windows | `<Plugin>-windows.zip` | `.vst3` → `C:\Program Files\Common Files\VST3` |
| Linux | `<Plugin>-linux.zip` | `.vst3` → `~/.vst3` |

**macOS:** Die Plugins sind nicht notarisiert. Einmalig im Terminal freigeben:

```bash
xattr -dr com.apple.quarantine ~/Library/Audio/Plug-Ins/VST3/*.vst3 ~/Library/Audio/Plug-Ins/Components/*.component
```

Danach in der DAW nach neuen Plugins suchen lassen. Hersteller: **AudioPlugins**.
Ausführliche Anleitungen pro DAW stehen in der Web-App.

## Neues Plugin erstellen

Einfach Claude (Claude Code, mit diesem Repository) beschreiben, was das Plugin tun soll –
oder in der Web-App unter **„Neues Plugin“** den Auftrag zusammenklicken und einfügen.
Claude legt das Plugin an, programmiert und testet es; nach dem Push baut GitHub Actions
automatisch alle Versionen und die Web-App zeigt das neue Plugin an.

Technische Details und den genauen Ablauf: [CLAUDE.md](CLAUDE.md).

## Selbst bauen

Voraussetzungen: CMake ≥ 3.22, C++17-Compiler (Xcode / Visual Studio 2022 / GCC), Git.

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release
```

Optionen: `-DAPB_PLUGINS="WarmDrive;EchoSpace"` (nur bestimmte Plugins),
`-DAPB_COPY_AFTER_BUILD=ON` (direkt in den Plugin-Ordner installieren),
`-DAPB_STANDALONE=ON` (zusätzlich eigenständige Apps), `-DAPB_BUILD_TESTER=ON` (Test-Host).

## Lizenz

Die Plugins basieren auf dem [JUCE-Framework](https://juce.com) (AGPLv3 bzw. JUCE-Lizenz).
