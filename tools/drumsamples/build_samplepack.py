#!/usr/bin/env python3
"""
Baut das Sample-Paket fuer Groove Kit aus frei lizenzierten Multimikrofon-Drumkits.

Quellen (oeffentliche SFZ-Ports auf GitHub, nur Lesezugriff):
  Studio  - DrumGizmo DRSKit       (CC-BY 4.0)  github.com/sfzinstruments/drumgizmo.drskit
  Vintage - DrumGizmo MuldjordKit  (CC-BY 4.0)  github.com/sfzinstruments/drumgizmo.muldjordkit
  Jazz    - Karoryfer Big Rusty    (CC0)        github.com/sfzinstruments/karoryfer.big-rusty-drums

Ablauf pro Artikulation (z.B. Snare):
  1. alle Schlaege finden, ein Mikrofon pro Schlag laden und die Lautstaerke messen
  2. nach Lautstaerke sortieren, bis zu 5 Velocity-Ebenen x 3 Round-Robins auswaehlen
  3. fuer die ausgewaehlten Schlaege alle Mikrofone laden und zu Stereo mischen
     (Close-Mics im Panorama, Overheads und Raum-Mikros links/rechts, Pegel automatisch balanciert)
  4. pro Mixer-Gruppe gemeinsam normalisieren, Stille abschneiden, ausblenden, als 16-Bit-FLAC speichern

Ausgabe: <out>/<Kit>/*.flac + kit.json, <out>/CREDITS.txt, <out>/version.txt
Benoetigt: git, ffmpeg, numpy.   Aufruf: python3 build_samplepack.py --out /tmp/pack [--cache dir] [--kits Studio,Jazz]
"""
import argparse
import io
import json
import re
import subprocess
import sys
import wave
from pathlib import Path

import numpy as np

PACK_VERSION = "1"
SR = 44100

# Mixer-Gruppen (entsprechen den Kanaelen im Plugin)
GROUPS = ["kick", "snare", "hats", "toms", "crash", "ride"]

REPOS = {
    "drskit": "https://github.com/sfzinstruments/drumgizmo.drskit",
    "muldjord": "https://github.com/sfzinstruments/drumgizmo.muldjordkit",
    "bigrusty": "https://github.com/sfzinstruments/karoryfer.big-rusty-drums",
}

# Panorama der Close-Mics aus Sicht des Zuhoerers vor dem Kit (-1 = links)
PAN = {"kick": 0.0, "snare": 0.05, "hats": 0.35, "tom1": 0.15, "tom2": -0.15, "tom3": -0.35, "tom4": -0.45,
       "ride": -0.4, "crash1": 0.4, "crash2": -0.45}


# ---------------------------------------------------------------------------------------------
# Kit-Definitionen
#   art: Name -> dict(group, pan, dir, close=[mics], rr, maxlen)
#   notes: MIDI-Note -> (Artikulation, Tune in Halbtoenen, Gain in dB)
# ---------------------------------------------------------------------------------------------
def dg_art(group, pan, d, close, rr=3, maxlen=3.0, layers=5):
    return dict(group=group, pan=pan, dir=d, close=close, rr=rr, maxlen=maxlen, layers=layers)


KITS = {
    "Studio": dict(
        repo="drskit", kind="drumgizmo", base="DrumGizmo/DRSKit/Samples",
        oh=["OHL", "OHR"], amb=["AmbL", "AmbR"],
        credit="DRSKit von DrumGizmo (Lars Muldjord, Bent Bisballe Nyeng) und Jes Eiler / DRSDrums, "
               "SFZ-Port von kinwie – Lizenz CC-BY 4.0 (https://creativecommons.org/licenses/by/4.0/). "
               "Quelle: https://github.com/sfzinstruments/drumgizmo.drskit – fuer Groove Kit zu Stereo gemischt, "
               "ausgewaehlt, gekuerzt und nach 16 Bit gewandelt.",
        license="CC-BY-4.0", short="DRSKit – DrumGizmo & DRSDrums (CC-BY 4.0)",
        arts={
            "kick":      dg_art("kick", PAN["kick"], "Kdrum_without_contact", ["Kdrum_back", "Kdrum_front"], maxlen=2.0),
            "snare":     dg_art("snare", PAN["snare"], "Snare", ["Snare_top", "Snare_bottom"], maxlen=2.0),
            "rimshot":   dg_art("snare", PAN["snare"], "Snare_rest", ["Snare_top", "Snare_bottom"], maxlen=2.0),
            "sidestick": dg_art("snare", PAN["snare"], "Snare_rim", ["Snare_top", "Snare_bottom"], maxlen=1.0, layers=3),
            "hhclosed":  dg_art("hats", PAN["hats"], "Hihat_closed", ["Hihat"], maxlen=1.0),
            "hhpedal":   dg_art("hats", PAN["hats"], "Hihat_foot", ["Hihat"], maxlen=1.0, layers=3),
            "hhopen":    dg_art("hats", PAN["hats"], "Hihat_open", ["Hihat"], rr=2, maxlen=3.0, layers=4),
            "tom1":      dg_art("toms", PAN["tom1"], "Tom1", ["Tom1"], maxlen=2.5),
            "tom2":      dg_art("toms", PAN["tom2"], "Tom2", ["Tom2"], maxlen=3.0),
            "tom3":      dg_art("toms", PAN["tom3"], "Tom3", ["Tom3"], maxlen=3.5),
            "crash1":    dg_art("crash", PAN["crash1"], "Crash_left_shank", [], rr=2, maxlen=5.0, layers=4),
            "crash2":    dg_art("crash", PAN["crash2"], "Crash_right_shank", [], rr=2, maxlen=5.0, layers=4),
            "ride":      dg_art("ride", PAN["ride"], "Ride_tip", ["Ride"], rr=2, maxlen=4.0, layers=4),
            "ridebell":  dg_art("ride", PAN["ride"], "Ride_tip_bell", ["Ride"], rr=2, maxlen=4.0, layers=3),
        },
        notes={36: ("kick", 0, 0), 35: ("kick", -1, 0), 38: ("snare", 0, 0), 40: ("rimshot", 0, 0),
               37: ("sidestick", 0, 0), 42: ("hhclosed", 0, 0), 44: ("hhpedal", 0, -4), 46: ("hhopen", 0, 0),
               50: ("tom1", 1, 0), 48: ("tom1", 0, 0), 47: ("tom2", 1, 0), 45: ("tom2", 0, 0),
               43: ("tom3", 1, 0), 41: ("tom3", 0, 0), 49: ("crash1", 0, 0), 57: ("crash2", 0, 0),
               55: ("crash2", 3, -3), 52: ("crash1", -2, -2), 51: ("ride", 0, 0), 59: ("ride", 0, -2),
               53: ("ridebell", 0, 0)},
    ),
    "Vintage": dict(
        repo="muldjord", kind="drumgizmo", base="DrumGizmo/MuldjordKit/Samples",
        oh=["OHL", "OHR"], amb=["AmbL", "AmbR"],
        credit="MuldjordKit von DrumGizmo (Lars Muldjord, Bent Bisballe Nyeng), SFZ-Port von kinwie – "
               "Lizenz CC-BY 4.0 (https://creativecommons.org/licenses/by/4.0/). "
               "Quelle: https://github.com/sfzinstruments/drumgizmo.muldjordkit – fuer Groove Kit zu Stereo gemischt, "
               "ausgewaehlt, gekuerzt und nach 16 Bit gewandelt.",
        license="CC-BY-4.0", short="MuldjordKit – DrumGizmo (CC-BY 4.0)",
        arts={
            "kick":      dg_art("kick", PAN["kick"], "KdrumR", ["KdrumL", "KdrumR"], maxlen=2.0),
            "snare":     dg_art("snare", PAN["snare"], "Snare", ["Snare_top", "Snare_bottom"], maxlen=2.0),
            "sidestick": dg_art("snare", PAN["snare"], "SnareRest", ["Snare_top", "Snare_bottom"], maxlen=1.0, layers=3),
            "hhclosed":  dg_art("hats", PAN["hats"], "HihatClosed", ["Hihat"], maxlen=1.0),
            "hhopen":    dg_art("hats", PAN["hats"], "HihatOpen", ["Hihat"], rr=2, maxlen=3.0, layers=4),
            "tom1":      dg_art("toms", PAN["tom1"], "Tom1", ["Tom1"], maxlen=2.5),
            "tom2":      dg_art("toms", PAN["tom2"], "Tom2", ["Tom2"], maxlen=2.5),
            "tom3":      dg_art("toms", PAN["tom3"], "Tom3", ["Tom3"], maxlen=3.0),
            "tom4":      dg_art("toms", PAN["tom4"], "Tom4", ["Tom4"], maxlen=3.5),
            "crash1":    dg_art("crash", PAN["crash1"], "CrashL", [], rr=2, maxlen=5.0, layers=4),
            "crash2":    dg_art("crash", PAN["crash2"], "CrashR", [], rr=2, maxlen=5.0, layers=4),
            "china":     dg_art("crash", PAN["crash2"], "China", [], rr=2, maxlen=4.0, layers=3),
            "ride":      dg_art("ride", PAN["ride"], "RideR", ["RideR"], rr=2, maxlen=4.0, layers=4),
            "ridebell":  dg_art("ride", PAN["ride"], "RideRBell", ["RideR"], rr=2, maxlen=4.0, layers=3),
        },
        notes={36: ("kick", 0, 0), 35: ("kick", -1, 0), 38: ("snare", 0, 0), 40: ("snare", 0, 1),
               37: ("sidestick", 0, 0), 42: ("hhclosed", 0, 0), 44: ("hhclosed", -1, -8), 46: ("hhopen", 0, 0),
               50: ("tom1", 0, 0), 48: ("tom2", 0, 0), 47: ("tom2", -1, 0), 45: ("tom3", 0, 0),
               43: ("tom4", 0, 0), 41: ("tom4", -1.5, 0), 49: ("crash1", 0, 0), 57: ("crash2", 0, 0),
               55: ("crash2", 3, -3), 52: ("china", 0, 0), 51: ("ride", 0, 0), 59: ("ride", 0, -2),
               53: ("ridebell", 0, 0)},
    ),
    "Jazz": dict(
        repo="bigrusty", kind="karoryfer", base="Samples",
        credit="Big Rusty Drums von Karoryfer Samples – Lizenz CC0 (gemeinfrei). "
               "Quelle: https://github.com/sfzinstruments/karoryfer.big-rusty-drums – fuer Groove Kit zu Stereo gemischt, "
               "ausgewaehlt, gekuerzt und nach 16 Bit gewandelt.",
        license="CC0-1.0", short="Big Rusty Drums – Karoryfer Samples (CC0)",
        arts={
            "kick":      dg_art("kick", PAN["kick"], "kick_24/kick", ["kick"], maxlen=2.0),
            "snare":     dg_art("snare", PAN["snare"], "snare_14/center", ["top", "btm"], maxlen=2.0),
            "rimshot":   dg_art("snare", PAN["snare"], "snare_14/rimshot", ["top", "btm"], maxlen=2.0),
            "sidestick": dg_art("snare", PAN["snare"], "snare_14/sidestick", ["top", "btm"], maxlen=1.0, layers=3),
            "hhclosed":  dg_art("hats", PAN["hats"], "hihat_14/cl", ["cl"], maxlen=1.0),
            "hhpedal":   dg_art("hats", PAN["hats"], "hihat_14/chik", ["cl"], maxlen=1.0, layers=3),
            "hhopen":    dg_art("hats", PAN["hats"], "hihat_14/open", ["cl"], rr=2, maxlen=3.0, layers=4),
            "tom1":      dg_art("toms", PAN["tom1"], "tom_14/center", ["cl"], maxlen=2.5),
            "tom2":      dg_art("toms", PAN["tom2"], "tom_15/center", ["cl"], maxlen=3.0),
            "tom3":      dg_art("toms", PAN["tom3"], "tom_18/center", ["cl"], maxlen=3.5),
            "crash1":    dg_art("crash", PAN["crash1"], "crash_17/cr", ["cl"], rr=2, maxlen=5.0, layers=4),
            "crash2":    dg_art("crash", PAN["crash2"], "crash_sizzle_17/cr", ["cl"], rr=2, maxlen=5.0, layers=4),
            "china":     dg_art("crash", PAN["crash2"], "china_18/cn", ["cl"], rr=2, maxlen=4.0, layers=3),
            "ride":      dg_art("ride", PAN["ride"], "ride_22/rd", ["cl"], rr=2, maxlen=4.0, layers=4),
            "ridebell":  dg_art("ride", PAN["ride"], "ride_22/bl", ["cl"], rr=2, maxlen=4.0, layers=3),
            "ride2":     dg_art("ride", PAN["ride"], "ride_sizzle_19/rd", ["cl"], rr=2, maxlen=4.0, layers=3),
        },
        notes={36: ("kick", 0, 0), 35: ("kick", -1, 0), 38: ("snare", 0, 0), 40: ("rimshot", 0, 0),
               37: ("sidestick", 0, 0), 42: ("hhclosed", 0, 0), 44: ("hhpedal", 0, -4), 46: ("hhopen", 0, 0),
               50: ("tom1", 1, 0), 48: ("tom1", 0, 0), 47: ("tom2", 1, 0), 45: ("tom2", 0, 0),
               43: ("tom3", 1, 0), 41: ("tom3", 0, 0), 49: ("crash1", 0, 0), 57: ("crash2", 0, 0),
               55: ("crash2", 3, -3), 52: ("china", 0, 0), 51: ("ride", 0, 0), 59: ("ride2", 0, 0),
               53: ("ridebell", 0, 0)},
    ),
}

# offene Hi-Hat wird von geschlossener/Pedal-Hi-Hat abgewuergt
CHOKES = {"hhopen": ["hhclosed", "hhpedal"]}


# ---------------------------------------------------------------------------------------------
class Repo:
    """Partieller Git-Klon (ohne Datei-Inhalte); Dateien werden erst bei Bedarf geholt."""

    def __init__(self, url, path: Path):
        self.path = path
        if not (path / ".git").exists():
            path.parent.mkdir(parents=True, exist_ok=True)
            subprocess.run(["git", "clone", "-q", "--depth", "1", "--filter=blob:none", "--no-checkout", url, str(path)],
                           check=True, env={"GIT_LFS_SKIP_SMUDGE": "1", **__import__("os").environ})
        out = subprocess.run(["git", "-C", str(path), "ls-tree", "-r", "--name-only", "HEAD"],
                             check=True, capture_output=True, text=True).stdout
        self.files = out.splitlines()

    def fetch(self, rel_paths):
        missing = [p for p in rel_paths if not (self.path / p).exists()]
        for i in range(0, len(missing), 400):
            chunk = missing[i:i + 400]
            subprocess.run(["git", "-C", str(self.path), "checkout", "HEAD", "--pathspec-from-file=-"],
                           input="\n".join(chunk), text=True, check=True, capture_output=True)

    def license_text(self):
        for name in ("LICENSE", "license.txt", "LICENSE.md", "License.txt"):
            for f in self.files:
                if f.split("/")[-1] == name and "/" not in f:
                    self.fetch([f])
                    return (self.path / f).read_text(errors="replace")
        return ""


def load_audio(path: Path):
    """Datei per ffmpeg als 32-Bit-WAV dekodieren -> float32 (Samples, Kanaele), 44.1 kHz."""
    raw = subprocess.run(["ffmpeg", "-v", "error", "-i", str(path), "-ar", str(SR), "-f", "wav", "-c:a", "pcm_s32le", "-"],
                         check=True, capture_output=True).stdout
    with wave.open(io.BytesIO(raw)) as w:
        ch = w.getnchannels()
        data = np.frombuffer(w.readframes(w.getnframes()), dtype="<i4").astype(np.float32) / 2147483648.0
    return data.reshape(-1, ch)


def to_stereo(x, pan):
    """Mono mit Panorama (gleiche Leistung) bzw. Stereo unveraendert."""
    if x.shape[1] >= 2:
        return x[:, :2].copy()
    a = (pan + 1.0) * np.pi / 4.0
    return np.stack([x[:, 0] * np.cos(a) * np.sqrt(2), x[:, 0] * np.sin(a) * np.sqrt(2)], axis=1)


def pad_to(arrs):
    n = max(a.shape[0] for a in arrs)
    return [np.pad(a, ((0, n - a.shape[0]), (0, 0))) for a in arrs]


def attack_level(x):
    """Pegel des Anschlags: Spitzenwert in den ersten 60 ms nach dem Einsatz."""
    m = np.abs(x).max(axis=1)
    if m.max() <= 0:
        return 1e-9
    onset = int(np.argmax(m > m.max() * 0.1))
    return float(m[onset:onset + int(0.06 * SR)].max())


# ---------------------------------------------------------------------------------------------
def enumerate_hits(kit, repo, art):
    """-> Liste von Schlaegen: dict(id, mics={mic: relpath}). Unabhaengig vom Quellformat."""
    hits = {}
    if kit["kind"] == "drumgizmo":
        d = f"{kit['base']}/{art['dir']}/"
        rx = re.compile(re.escape(d) + r"(\d+)-[^/]*?-([A-Za-z0-9_]+)\.flac$")
        for f in repo.files:
            m = rx.match(f)
            if m:
                hits.setdefault(int(m.group(1)), {})[m.group(2)] = f
    else:  # karoryfer: <dir>/<mic>/<name>_vl<v>_rr<r>.flac
        d = f"{kit['base']}/{art['dir']}/"
        rx = re.compile(re.escape(d) + r"([^/]+)/[^/]*_vl(\d+)_rr(\d+)\.(?:flac|wav)$")
        for f in repo.files:
            m = rx.match(f)
            if m:
                hits.setdefault((int(m.group(2)), int(m.group(3))), {})[m.group(1)] = f
    return [dict(id=k, mics=v) for k, v in sorted(hits.items())]


def mic_roles(kit, art, mics):
    """Teilt die vorhandenen Mikrofone in close / overhead / ambience ein."""
    if kit["kind"] == "drumgizmo":
        close = [m for m in art["close"] if m in mics]
        oh = [m for m in kit["oh"] if m in mics]
        amb = [m for m in kit["amb"] if m in mics]
    else:
        close = [m for m in art["close"] if m in mics]
        oh = [m for m in mics if m == "oh"]
        amb = []
    return close, oh, amb


def build_articulation(kit, repo, name, art, log):
    hits = enumerate_hits(kit, repo, art)
    if not hits:
        raise SystemExit(f"{name}: keine Samples gefunden ({art['dir']})")
    close0, oh0, _ = mic_roles(kit, art, hits[0]["mics"])
    probe = close0[0] if close0 else oh0[0]
    hits = [h for h in hits if probe in h["mics"]]

    # 1) Lautstaerke aller Schlaege am Probe-Mikrofon
    repo.fetch([h["mics"][probe] for h in hits])
    for h in hits:
        h["level"] = attack_level(load_audio(repo.path / h["mics"][probe]))
    hits.sort(key=lambda h: h["level"])

    # 2) Ebenen x Round-Robins auswaehlen (aus der Mitte jedes Lautstaerke-Bereichs)
    rr = min(art["rr"], len(hits))
    n_layers = max(1, min(art["layers"], len(hits) // rr))
    layers = []
    for li in range(n_layers):
        chunk = hits[li * len(hits) // n_layers:(li + 1) * len(hits) // n_layers]
        start = max(0, (len(chunk) - rr) // 2)
        layers.append(chunk[start:start + rr])

    # 3) alle Mikrofone der ausgewaehlten Schlaege laden und mischen
    chosen = [h for layer in layers for h in layer]
    close, oh, amb = mic_roles(kit, art, chosen[0]["mics"])
    repo.fetch([h["mics"][m] for h in chosen for m in close + oh + amb if m in h["mics"]])

    # Polaritaet des zweiten Close-Mics (z.B. Snare unten) an das erste anpassen
    loud = layers[-1][-1]
    flip = 1.0
    if len(close) == 2:
        a = load_audio(repo.path / loud["mics"][close[0]])[:, 0]
        b = load_audio(repo.path / loud["mics"][close[1]])[:, 0]
        n = min(len(a), len(b), int(0.05 * SR))
        if n > 10 and np.dot(a[:n], b[:n]) < 0:
            flip = -1.0

    def group_mix(h, ms, pans, gains):
        parts = [to_stereo(load_audio(repo.path / h["mics"][m]), p) * g
                 for m, p, g in zip(ms, pans, gains) if m in h["mics"]]
        return sum(pad_to(parts)) if parts else None

    def stems(h):
        lr = lambda ms: [-1.0, 1.0] if len(ms) == 2 else [0.0] * len(ms)
        c = group_mix(h, close, [art["pan"]] * len(close), [1.0, flip][:len(close)])
        o = group_mix(h, oh, lr(oh), [1.0] * len(oh))
        a = group_mix(h, amb, lr(amb), [1.0] * len(amb))
        return c, o, a

    # Balance: Overheads/Raum relativ zum Close-Signal (am lautesten Schlag gemessen)
    def rms(x):
        return float(np.sqrt(np.mean(x[: int(0.4 * SR)] ** 2))) if x is not None else 0.0
    c, o, a = stems(loud)
    cymbal = art["group"] in ("crash", "ride", "hats")
    target_oh = 1.2 if cymbal else 0.55    # Becken leben von den Overheads
    target_amb = 0.30
    ref = rms(c) if c is not None else rms(o)
    g_oh = (target_oh * ref / rms(o)) if o is not None and rms(o) > 0 and c is not None else 1.0
    g_amb = (target_amb * ref / rms(a)) if a is not None and rms(a) > 0 else 0.0

    out_layers = []
    for layer in layers:
        mixed = []
        for h in layer:
            c, o, a = stems(h)
            parts = [p for p in (c, None if o is None else o * g_oh, None if a is None else a * g_amb) if p is not None]
            mixed.append(sum(pad_to(parts)))
        out_layers.append(mixed)
    log(f"    {name:10s} {len(hits):3d} Schlaege -> {n_layers} Ebenen x {rr} RR"
        f"  (Close {close}, OH {len(oh)}, Raum {len(amb)}{', Polaritaet gedreht' if flip < 0 else ''})")
    return out_layers


def trim(x, maxlen):
    """Vorlauf entfernen, Ausklang bis -70 dBFS behalten, kurz ausblenden, auf maxlen begrenzen."""
    m = np.abs(x).max(axis=1)
    onset = max(0, int(np.argmax(m > 10 ** (-50 / 20))) - int(0.001 * SR))
    x = x[onset:]
    env = np.maximum.accumulate(np.abs(x).max(axis=1)[::-1])[::-1]   # max. Pegel ab jeder Position
    end = int(np.argmax(env < 10 ** (-70 / 20))) if (env < 10 ** (-70 / 20)).any() else len(x)
    end = min(max(end, int(0.05 * SR)), int(maxlen * SR), len(x))
    x = x[:end].copy()
    fade = min(int(0.08 * SR), end // 3)
    x[end - fade:] *= np.linspace(1, 0, fade)[:, None] ** 2
    return x


def write_flac(path: Path, x):
    pcm = (np.clip(x, -1, 1) * 32767 + np.random.uniform(-0.5, 0.5, x.shape)).round().clip(-32768, 32767).astype("<i2")
    subprocess.run(["ffmpeg", "-v", "error", "-y", "-f", "s16le", "-ar", str(SR), "-ac", "2", "-i", "-",
                    "-c:a", "flac", "-compression_level", "8", str(path)], input=pcm.tobytes(), check=True)


def build_kit(kit_name, kit, cache: Path, out: Path, log):
    log(f"== {kit_name}")
    repo = Repo(REPOS[kit["repo"]], cache / kit["repo"])
    kdir = out / kit_name
    kdir.mkdir(parents=True, exist_ok=True)

    built = {name: build_articulation(kit, repo, name, art, log) for name, art in kit["arts"].items()}

    # pro Mixer-Gruppe gemeinsam auf -1 dBFS normalisieren (Verhaeltnisse innerhalb der Gruppe bleiben)
    norm = {}
    for g in GROUPS:
        peaks = [np.abs(x).max() for name, ls in built.items() if kit["arts"][name]["group"] == g for l in ls for x in l]
        norm[g] = 10 ** (-1 / 20) / max(peaks) if peaks else 1.0

    arts_json, total = {}, 0
    for name, layers in built.items():
        art = kit["arts"][name]
        jl = []
        for li, layer in enumerate(layers):
            files, levels = [], []
            for ri, x in enumerate(layer):
                x = trim(x * norm[art["group"]], art["maxlen"])
                fn = f"{name}_v{li + 1}_rr{ri + 1}.flac"
                write_flac(kdir / fn, x)
                total += (kdir / fn).stat().st_size
                files.append(fn)
                levels.append(20 * np.log10(max(1e-9, attack_level(x))))
            jl.append({"db": round(float(np.mean(levels)), 2), "files": files})
        arts_json[name] = {"group": art["group"], "layers": jl}

    kit_json = {
        "name": kit_name, "version": PACK_VERSION, "sampleRate": SR, "license": kit["license"], "credit": kit["credit"],
        "short": kit["short"],
        "articulations": arts_json,
        "notes": {str(n): {"art": a, "tune": t, "gain": g} for n, (a, t, g) in sorted(kit["notes"].items())},
        "chokes": {k: v for k, v in CHOKES.items() if k in arts_json},
    }
    (kdir / "kit.json").write_text(json.dumps(kit_json, indent=1, ensure_ascii=False))
    lic = repo.license_text()
    if lic:
        (kdir / "LICENSE-source.txt").write_text(lic)
    log(f"   {kit_name}: {total / 1e6:.1f} MB")
    return kit["credit"]


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--out", required=True, type=Path)
    ap.add_argument("--cache", type=Path, default=Path.home() / ".cache" / "apb-drumsources")
    ap.add_argument("--kits", default=",".join(KITS))
    args = ap.parse_args()
    args.out.mkdir(parents=True, exist_ok=True)

    def log(s):
        print(s, flush=True)

    credits = []
    for name in args.kits.split(","):
        credits.append(f"{name}: " + build_kit(name, KITS[name], args.cache, args.out, log))
    (args.out / "CREDITS.txt").write_text(
        "Groove Kit – Sample-Paket\n\nDie Samples stammen aus frei lizenzierten Community-Drumkits:\n\n"
        + "\n\n".join(credits) + "\n")
    (args.out / "version.txt").write_text(PACK_VERSION + "\n")
    print("fertig:", args.out)


if __name__ == "__main__":
    sys.exit(main())
