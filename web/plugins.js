// Automatisch generiert von scripts/build_catalog.py - nicht bearbeiten.
window.PLUGIN_CATALOG = {
  "repo": "Bobanes1/AudioPlugins",
  "generatedAt": "2026-12-06T13:03:28+00:00",
  "bundles": {
    "windows": "https://github.com/Bobanes1/AudioPlugins/releases/download/latest/AllPlugins-windows.zip",
    "macos": "https://github.com/Bobanes1/AudioPlugins/releases/download/latest/AllPlugins-macos.zip",
    "linux": "https://github.com/Bobanes1/AudioPlugins/releases/download/latest/AllPlugins-linux.zip"
  },
  "plugins": [
    {
      "id": "EchoSpace",
      "name": "Echo Space",
      "code": "Echs",
      "type": "effect",
      "category": "Delay",
      "vst3Categories": [
        "Fx",
        "Delay"
      ],
      "version": "1.0.0",
      "color": "#4fc3f7",
      "tailSeconds": 8,
      "description": "Stereo-Delay mit Tempo-Sync, Ping-Pong, warmer Filterung im Feedback-Pfad und sanfter Modulation für analogen Tape-Charakter.",
      "tags": [
        "Delay",
        "Echo",
        "Ping-Pong",
        "Tempo-Sync"
      ],
      "layout": [
        [
          "time",
          "sync",
          "division",
          "feedback"
        ],
        [
          "tone",
          "modulation",
          "pingpong",
          "mix"
        ]
      ],
      "parameters": [
        {
          "id": "time",
          "name": "Time",
          "type": "float",
          "min": 10,
          "max": 2000,
          "default": 375,
          "unit": "ms",
          "centre": 400,
          "description": "Delay-Zeit (wenn Sync aus ist)"
        },
        {
          "id": "sync",
          "name": "Sync",
          "type": "bool",
          "default": true,
          "description": "Delay-Zeit an das Song-Tempo koppeln"
        },
        {
          "id": "division",
          "name": "Division",
          "type": "choice",
          "choices": [
            "1/2",
            "1/4",
            "1/4 .",
            "1/4 T",
            "1/8",
            "1/8 .",
            "1/8 T",
            "1/16"
          ],
          "default": 5,
          "description": "Notenwert bei aktivem Sync"
        },
        {
          "id": "feedback",
          "name": "Feedback",
          "type": "float",
          "min": 0,
          "max": 95,
          "default": 45,
          "unit": "%",
          "description": "Anzahl der Wiederholungen"
        },
        {
          "id": "tone",
          "name": "Tone",
          "type": "float",
          "min": 500,
          "max": 20000,
          "default": 6000,
          "unit": "Hz",
          "centre": 4000,
          "description": "Jede Wiederholung wird dunkler"
        },
        {
          "id": "modulation",
          "name": "Wobble",
          "type": "float",
          "min": 0,
          "max": 100,
          "default": 15,
          "unit": "%",
          "description": "Tape-artige Tonhöhenschwankung"
        },
        {
          "id": "pingpong",
          "name": "Ping-Pong",
          "type": "bool",
          "default": true,
          "description": "Echos springen zwischen links und rechts"
        },
        {
          "id": "mix",
          "name": "Mix",
          "type": "float",
          "min": 0,
          "max": 100,
          "default": 30,
          "unit": "%",
          "description": "Anteil des Echos"
        }
      ],
      "downloads": {
        "windows": "https://github.com/Bobanes1/AudioPlugins/releases/download/latest/EchoSpace-windows.zip",
        "macos": "https://github.com/Bobanes1/AudioPlugins/releases/download/latest/EchoSpace-macos.zip",
        "linux": "https://github.com/Bobanes1/AudioPlugins/releases/download/latest/EchoSpace-linux.zip"
      },
      "source": "https://github.com/Bobanes1/AudioPlugins/tree/HEAD/plugins/EchoSpace"
    },
    {
      "id": "NovaSynth",
      "name": "Nova Synth",
      "code": "Nvsy",
      "type": "instrument",
      "category": "Synthesizer",
      "vst3Categories": [
        "Instrument",
        "Synth"
      ],
      "version": "1.0.0",
      "color": "#b388ff",
      "tailSeconds": 3,
      "description": "Polyphoner Zwei-Oszillator-Synthesizer (8 Stimmen) mit Resonanzfilter, Filter-Hüllkurve und Amp-ADSR. Ideal für Pads, Bässe und Leads.",
      "tags": [
        "Synth",
        "Polyphon",
        "Subtraktiv",
        "Pads",
        "Bass"
      ],
      "layout": [
        [
          "wave",
          "detune",
          "sub",
          "cutoff",
          "resonance",
          "envamount"
        ],
        [
          "attack",
          "decay",
          "sustain",
          "release",
          "velocity",
          "volume"
        ]
      ],
      "parameters": [
        {
          "id": "wave",
          "name": "Wave",
          "type": "choice",
          "choices": [
            "Saw",
            "Square",
            "Triangle",
            "Sine"
          ],
          "default": 0,
          "description": "Wellenform der Oszillatoren"
        },
        {
          "id": "detune",
          "name": "Detune",
          "type": "float",
          "min": 0,
          "max": 50,
          "default": 12,
          "unit": "ct",
          "description": "Verstimmung des zweiten Oszillators - macht den Klang breiter"
        },
        {
          "id": "sub",
          "name": "Sub",
          "type": "float",
          "min": 0,
          "max": 100,
          "default": 25,
          "unit": "%",
          "description": "Sinus eine Oktave tiefer"
        },
        {
          "id": "cutoff",
          "name": "Cutoff",
          "type": "float",
          "min": 40,
          "max": 18000,
          "default": 2500,
          "unit": "Hz",
          "centre": 1500,
          "description": "Filterfrequenz"
        },
        {
          "id": "resonance",
          "name": "Resonance",
          "type": "float",
          "min": 0,
          "max": 100,
          "default": 20,
          "unit": "%",
          "description": "Betonung an der Filterfrequenz"
        },
        {
          "id": "envamount",
          "name": "Env Amt",
          "type": "float",
          "min": -100,
          "max": 100,
          "default": 35,
          "unit": "%",
          "description": "Wie stark die Hüllkurve das Filter öffnet"
        },
        {
          "id": "attack",
          "name": "Attack",
          "type": "float",
          "min": 1,
          "max": 5000,
          "default": 5,
          "unit": "ms",
          "centre": 300,
          "description": "Einschwingzeit"
        },
        {
          "id": "decay",
          "name": "Decay",
          "type": "float",
          "min": 1,
          "max": 5000,
          "default": 400,
          "unit": "ms",
          "centre": 400,
          "description": "Abklingzeit"
        },
        {
          "id": "sustain",
          "name": "Sustain",
          "type": "float",
          "min": 0,
          "max": 100,
          "default": 70,
          "unit": "%",
          "description": "Haltepegel"
        },
        {
          "id": "release",
          "name": "Release",
          "type": "float",
          "min": 1,
          "max": 8000,
          "default": 350,
          "unit": "ms",
          "centre": 500,
          "description": "Ausklingzeit nach dem Loslassen"
        },
        {
          "id": "velocity",
          "name": "Velocity",
          "type": "float",
          "min": 0,
          "max": 100,
          "default": 60,
          "unit": "%",
          "description": "Wie stark die Anschlagstärke die Lautstärke beeinflusst"
        },
        {
          "id": "volume",
          "name": "Volume",
          "type": "float",
          "min": -36,
          "max": 6,
          "default": -6,
          "unit": "dB",
          "description": "Gesamtlautstärke"
        }
      ],
      "downloads": {
        "windows": "https://github.com/Bobanes1/AudioPlugins/releases/download/latest/NovaSynth-windows.zip",
        "macos": "https://github.com/Bobanes1/AudioPlugins/releases/download/latest/NovaSynth-macos.zip",
        "linux": "https://github.com/Bobanes1/AudioPlugins/releases/download/latest/NovaSynth-linux.zip"
      },
      "source": "https://github.com/Bobanes1/AudioPlugins/tree/HEAD/plugins/NovaSynth"
    },
    {
      "id": "WarmDrive",
      "name": "Warm Drive",
      "code": "Wdrv",
      "type": "effect",
      "category": "Distortion",
      "vst3Categories": [
        "Fx",
        "Distortion"
      ],
      "version": "1.0.0",
      "color": "#ff7a45",
      "description": "Analog inspirierte Sättigung mit drei Charakteren (Tube, Tape, Fuzz), 4x Oversampling, Tonblende und Dry/Wet-Mix. Von dezenter Wärme bis zu kräftiger Verzerrung.",
      "tags": [
        "Sättigung",
        "Verzerrung",
        "Analog",
        "Mixing"
      ],
      "parameters": [
        {
          "id": "drive",
          "name": "Drive",
          "type": "float",
          "min": 0,
          "max": 36,
          "default": 12,
          "unit": "dB",
          "description": "Wie stark das Signal in die Sättigung gefahren wird"
        },
        {
          "id": "character",
          "name": "Character",
          "type": "choice",
          "choices": [
            "Tube",
            "Tape",
            "Fuzz"
          ],
          "default": 0,
          "description": "Art der Sättigung"
        },
        {
          "id": "tone",
          "name": "Tone",
          "type": "float",
          "min": 800,
          "max": 20000,
          "default": 9000,
          "unit": "Hz",
          "centre": 5000,
          "description": "Tiefpass nach der Sättigung - dunkler oder heller"
        },
        {
          "id": "mix",
          "name": "Mix",
          "type": "float",
          "min": 0,
          "max": 100,
          "default": 100,
          "unit": "%",
          "description": "Verhältnis von bearbeitetem zu trockenem Signal"
        },
        {
          "id": "output",
          "name": "Output",
          "type": "float",
          "min": -24,
          "max": 12,
          "default": 0,
          "unit": "dB",
          "description": "Ausgangslautstärke"
        }
      ],
      "downloads": {
        "windows": "https://github.com/Bobanes1/AudioPlugins/releases/download/latest/WarmDrive-windows.zip",
        "macos": "https://github.com/Bobanes1/AudioPlugins/releases/download/latest/WarmDrive-macos.zip",
        "linux": "https://github.com/Bobanes1/AudioPlugins/releases/download/latest/WarmDrive-linux.zip"
      },
      "source": "https://github.com/Bobanes1/AudioPlugins/tree/HEAD/plugins/WarmDrive"
    }
  ]
};
