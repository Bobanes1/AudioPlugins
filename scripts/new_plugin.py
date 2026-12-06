#!/usr/bin/env python3
"""Legt ein neues Plugin aus einer Vorlage an.

    python scripts/new_plugin.py "Velvet Verb" --type effect --category Reverb --color "#9c7cff"
    python scripts/new_plugin.py "Bass Monster" --type instrument --category Synthesizer

Erzeugt plugins/<Id>/plugin.json und plugins/<Id>/Source/<Id>.cpp.
Danach: Parameter in plugin.json anpassen und process() implementieren.
"""
import argparse
import json
import random
import re
import string
import sys
import unicodedata
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent

EFFECT_TEMPLATE = r'''#include "PluginBase.h"

/** {name} - {category}. */
class {id} : public apb::PluginBase
{{
public:
    void prepare (double sampleRate, int maxBlock) override
    {{
        juce::ignoreUnused (maxBlock);
        gain.reset (sampleRate, 0.05);
        gain.setCurrentAndTargetValue (juce::Decibels::decibelsToGain (get ("output")));
    }}

    void resetState() override {{}}

    void process (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&) override
    {{
        const auto mix = get ("mix") / 100.0f;
        gain.setTargetValue (juce::Decibels::decibelsToGain (get ("output")));

        for (int i = 0; i < buffer.getNumSamples(); ++i)
        {{
            const auto g = gain.getNextValue();
            for (int ch = 0; ch < buffer.getNumChannels(); ++ch)
            {{
                auto* d = buffer.getWritePointer (ch);
                const auto dry = d[i];
                const auto wet = dry; // TODO: hier den Effekt berechnen
                d[i] = (dry + mix * (wet - dry)) * g;
            }}
        }}
    }}

private:
    juce::SmoothedValue<float, juce::ValueSmoothingTypes::Multiplicative> gain {{ 1.0f }};
}};

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{{
    return new {id}();
}}
'''

INSTRUMENT_TEMPLATE = r'''#include "PluginBase.h"

namespace
{{
    struct Sound : public juce::SynthesiserSound
    {{
        bool appliesToNote (int) override    {{ return true; }}
        bool appliesToChannel (int) override {{ return true; }}
    }};

    class Voice : public juce::SynthesiserVoice
    {{
    public:
        explicit Voice (apb::PluginBase& p)
            : attack (p.raw ("attack")), release (p.raw ("release")) {{}}

        bool canPlaySound (juce::SynthesiserSound* s) override {{ return dynamic_cast<Sound*> (s) != nullptr; }}

        void startNote (int note, float velocity, juce::SynthesiserSound*, int) override
        {{
            freq = (float) juce::MidiMessage::getMidiNoteInHertz (note);
            level = velocity;
            phase = 0.0f;
            env.setSampleRate (getSampleRate());
            env.setParameters ({{ attack->load() / 1000.0f, 0.1f, 1.0f, release->load() / 1000.0f }});
            env.noteOn();
        }}

        void stopNote (float, bool allowTailOff) override
        {{
            if (allowTailOff) env.noteOff();
            else {{ env.reset(); clearCurrentNote(); }}
        }}

        void pitchWheelMoved (int) override {{}}
        void controllerMoved (int, int) override {{}}
        using juce::SynthesiserVoice::renderNextBlock;

        void renderNextBlock (juce::AudioBuffer<float>& out, int start, int num) override
        {{
            if (! isVoiceActive()) return;
            const auto inc = freq / (float) getSampleRate();

            for (int i = 0; i < num; ++i)
            {{
                // TODO: hier den Klang erzeugen
                const auto s = std::sin (phase * juce::MathConstants<float>::twoPi) * env.getNextSample() * level * 0.3f;
                phase += inc;
                if (phase >= 1.0f) phase -= 1.0f;

                for (int ch = 0; ch < out.getNumChannels(); ++ch)
                    out.addSample (ch, start + i, s);

                if (! env.isActive()) {{ clearCurrentNote(); break; }}
            }}
        }}

    private:
        std::atomic<float>* attack;
        std::atomic<float>* release;
        juce::ADSR env;
        float freq = 440.0f, level = 1.0f, phase = 0.0f;
    }};
}}

/** {name} - {category}. */
class {id} : public apb::PluginBase
{{
public:
    {id}()
    {{
        for (int i = 0; i < 8; ++i)
            synth.addVoice (new Voice (*this));
        synth.addSound (new Sound());
    }}

    void prepare (double sampleRate, int) override
    {{
        synth.setCurrentPlaybackSampleRate (sampleRate);
        volume.reset (sampleRate, 0.05);
    }}

    void resetState() override {{ synth.allNotesOff (0, false); }}

    void process (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi) override
    {{
        synth.renderNextBlock (buffer, midi, 0, buffer.getNumSamples());
        volume.setTargetValue (juce::Decibels::decibelsToGain (get ("volume")));
        volume.applyGain (buffer, buffer.getNumSamples());
    }}

private:
    juce::Synthesiser synth;
    juce::SmoothedValue<float> volume {{ 0.5f }};
}};

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{{
    return new {id}();
}}
'''

EFFECT_PARAMS = [
    {"id": "mix", "name": "Mix", "type": "float", "min": 0, "max": 100, "default": 100, "unit": "%",
     "description": "Verhältnis von bearbeitetem zu trockenem Signal"},
    {"id": "output", "name": "Output", "type": "float", "min": -24, "max": 12, "default": 0, "unit": "dB",
     "description": "Ausgangslautstärke"},
]

INSTRUMENT_PARAMS = [
    {"id": "attack", "name": "Attack", "type": "float", "min": 1, "max": 5000, "default": 5, "unit": "ms", "centre": 300,
     "description": "Einschwingzeit"},
    {"id": "release", "name": "Release", "type": "float", "min": 1, "max": 8000, "default": 300, "unit": "ms", "centre": 500,
     "description": "Ausklingzeit"},
    {"id": "volume", "name": "Volume", "type": "float", "min": -36, "max": 6, "default": -6, "unit": "dB",
     "description": "Gesamtlautstärke"},
]


UMLAUTS = {"ä": "ae", "ö": "oe", "ü": "ue", "Ä": "Ae", "Ö": "Oe", "Ü": "Ue", "ß": "ss"}


def to_ascii(name: str) -> str:
    """Plugin-Namen muessen ASCII sein (Dateinamen der Bundles in allen DAWs/Systemen)."""
    for k, v in UMLAUTS.items():
        name = name.replace(k, v)
    return unicodedata.normalize("NFKD", name).encode("ascii", "ignore").decode().strip()


def to_id(name: str) -> str:
    ascii_name = unicodedata.normalize("NFKD", name).encode("ascii", "ignore").decode()
    words = re.findall(r"[A-Za-z0-9]+", ascii_name)
    ident = "".join(w[:1].upper() + w[1:] for w in words)
    if not ident or not ident[0].isalpha():
        ident = "P" + ident
    return ident


def existing_codes():
    codes = set()
    for js in (ROOT / "plugins").glob("*/plugin.json"):
        codes.add(json.loads(js.read_text(encoding="utf-8"))["code"])
    return codes


def make_code(ident: str) -> str:
    used = existing_codes()
    base = ident[0].upper() + re.sub(r"[^a-z0-9]", "", ident[1:].lower())
    candidates = [(base + "xxx")[:4]]
    rnd = random.Random(ident)
    candidates += [ident[0].upper() + "".join(rnd.choice(string.ascii_lowercase) for _ in range(3)) for _ in range(50)]
    for c in candidates:
        if c not in used:
            return c
    sys.exit("Konnte keinen freien Plugin-Code finden")


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("name", help='Anzeigename, z.B. "Velvet Verb"')
    ap.add_argument("--type", choices=["effect", "instrument"], default="effect")
    ap.add_argument("--category", default=None)
    ap.add_argument("--color", default="#7c9cff")
    ap.add_argument("--description", default="")
    args = ap.parse_args()

    args.name = to_ascii(args.name)
    ident = to_id(args.name)
    folder = ROOT / "plugins" / ident
    if folder.exists():
        sys.exit(f"{folder} existiert bereits")

    instrument = args.type == "instrument"
    spec = {
        "id": ident,
        "name": args.name,
        "code": make_code(ident),
        "type": args.type,
        "category": args.category or ("Synthesizer" if instrument else "Effekt"),
        "vst3Categories": ["Instrument", "Synth"] if instrument else ["Fx"],
        "version": "1.0.0",
        "color": args.color,
        "description": args.description or "TODO: Beschreibung",
        "tags": [],
        "parameters": INSTRUMENT_PARAMS if instrument else EFFECT_PARAMS,
    }
    if instrument:
        spec["tailSeconds"] = 2

    (folder / "Source").mkdir(parents=True)
    (folder / "plugin.json").write_text(json.dumps(spec, ensure_ascii=False, indent=2) + "\n", encoding="utf-8")
    template = INSTRUMENT_TEMPLATE if instrument else EFFECT_TEMPLATE
    (folder / "Source" / f"{ident}.cpp").write_text(
        template.format(id=ident, name=args.name, category=spec["category"]), encoding="utf-8")

    print(f"Neues Plugin angelegt: plugins/{ident}  (Code {spec['code']})")
    print(f"  plugins/{ident}/plugin.json         <- Name, Beschreibung, Parameter")
    print(f"  plugins/{ident}/Source/{ident}.cpp  <- Audio-Verarbeitung")


if __name__ == "__main__":
    main()
