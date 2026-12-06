#!/usr/bin/env python3
"""Testet alle gebauten VST3s und erzeugt Screenshots der Plugin-Oberflaechen.

Voraussetzung (Linux): Build mit -DAPB_STANDALONE=ON -DAPB_BUILD_TESTER=ON,
ImageMagick ("import") und Pillow. Unter einem virtuellen Bildschirm ausfuehren:

    xvfb-run -a -s "-screen 0 1400x1000x24" python3 scripts/screenshots.py --build-dir build --out web/img
"""
import argparse
import json
import subprocess
import sys
import tempfile
import time
from pathlib import Path

from PIL import Image

ROOT = Path(__file__).resolve().parent.parent


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--build-dir", default="build")
    ap.add_argument("--out", default="screenshots")
    args = ap.parse_args()

    build = Path(args.build_dir).resolve()
    out = Path(args.out).resolve()
    out.mkdir(parents=True, exist_ok=True)

    tester = next(build.rglob("PluginTester_artefacts/**/PluginTester"), None)
    vst3s = sorted(p for p in build.glob("*_artefacts/**/VST3/*.vst3"))
    if tester is None or not vst3s:
        sys.exit("PluginTester oder VST3-Builds nicht gefunden")

    # 1) Funktionstest + Editor-Groessen
    res = subprocess.run([str(tester), *map(str, vst3s)], capture_output=True, text=True)
    print(res.stdout)
    if res.returncode != 0:
        sys.exit("Plugin-Test fehlgeschlagen:\n" + res.stderr)
    sizes = {}
    for line in res.stdout.splitlines():
        if line.startswith("EDITOR "):
            name, w, h = line[7:].split("|")
            sizes[name] = (int(w), int(h))

    # 2) Standalone starten, Bildschirm abfotografieren, Editor ausschneiden
    for js in sorted((ROOT / "plugins").glob("*/plugin.json")):
        spec = json.loads(js.read_text(encoding="utf-8"))
        pid, name = spec["id"], spec["name"]
        exe = next((p for p in build.glob(f"{pid}_artefacts/**/Standalone/*") if p.is_file()), None)
        if exe is None or name not in sizes:
            print(f"  {pid}: uebersprungen (kein Standalone-Build)")
            continue

        proc = subprocess.Popen([str(exe)], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        try:
            time.sleep(4)
            with tempfile.TemporaryDirectory() as tmp:
                shot = Path(tmp) / "screen.png"
                subprocess.run(["import", "-window", "root", str(shot)], check=True)
                img = Image.open(shot).convert("RGB")
        finally:
            proc.kill()
            proc.wait()

        bbox = img.point(lambda v: 255 if v > 8 else 0).convert("L").getbbox()
        if bbox is None:
            print(f"  {pid}: leerer Screenshot")
            continue
        w, h = sizes[name]
        left, _, right, bottom = bbox
        left += max(0, (right - left - w) // 2)
        img.crop((left, bottom - h, left + w, bottom)).save(out / f"{pid}.png", optimize=True)
        print(f"  {pid}: {out / (pid + '.png')}")


if __name__ == "__main__":
    main()
