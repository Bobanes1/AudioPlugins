#!/usr/bin/env python3
"""Packt die gebauten Plugins in Download-ZIPs.

    python scripts/package.py --build-dir build --out dist --os macos

Ergebnis pro Plugin:  dist/<Id>-<os>.zip   (VST3 + AU + Installationsanleitung)
plus ein Sammelpaket: dist/AllPlugins-<os>.zip
"""
import argparse
import json
import shutil
import subprocess
import sys
import zipfile
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent

INSTALL = {
    "windows": """{name} - Installation (Windows)
==========================================

1. Den Ordner "{name}.vst3" kopieren nach:
       C:\\Program Files\\Common Files\\VST3

2. In deiner DAW nach neuen Plugins suchen lassen:
   - Ableton Live:  Optionen > Einstellungen > Plug-Ins > "VST3 Plug-In System-Ordner verwenden" an > Neu scannen
   - FL Studio:     Options > Manage plugins > "Find installed plugins"
   - Andere DAWs:   Plugin-Ordner neu scannen

Das Plugin erscheint unter dem Hersteller "AudioPlugins".
""",
    "macos": """{name} - Installation (macOS)
========================================

1. Dateien kopieren (Finder > Gehe zu > Gehe zum Ordner ...):
       "{name}.vst3"       ->  ~/Library/Audio/Plug-Ins/VST3
       "{name}.component"  ->  ~/Library/Audio/Plug-Ins/Components   (fuer Logic Pro / GarageBand)

2. Die Plugins sind nicht von Apple notarisiert. Einmalig im Terminal freigeben:
       xattr -dr com.apple.quarantine ~/Library/Audio/Plug-Ins/VST3/"{name}.vst3"
       xattr -dr com.apple.quarantine ~/Library/Audio/Plug-Ins/Components/"{name}.component"

3. DAW neu starten bzw. neu scannen:
   - Logic Pro:     startet automatisch die AU-Pruefung (sonst: Logic Pro > Einstellungen > Plug-in-Manager)
   - Ableton Live:  Einstellungen > Plug-Ins > Audio Units / VST3 aktivieren > Neu scannen
   - FL Studio:     Options > Manage plugins > "Find installed plugins"

Das Plugin erscheint unter dem Hersteller "AudioPlugins".
""",
    "linux": """{name} - Installation (Linux)
========================================

1. Den Ordner "{name}.vst3" kopieren nach:  ~/.vst3
2. In der DAW (z.B. Bitwig, Reaper, Ardour) die Plugins neu scannen.
""",
}


def load_plugins():
    plugins = []
    for js in sorted((ROOT / "plugins").glob("*/plugin.json")):
        plugins.append(json.loads(js.read_text(encoding="utf-8")))
    return plugins


def find_bundles(build_dir: Path, plugin_id: str):
    bundles = []
    for art in build_dir.rglob(f"{plugin_id}_artefacts"):
        for fmt, ext in (("VST3", ".vst3"), ("AU", ".component")):
            for b in art.rglob(f"{fmt}/*{ext}"):
                if b not in bundles:
                    bundles.append(b)
    return bundles


def copy_bundle(src: Path, dst_dir: Path) -> Path:
    dst = dst_dir / src.name
    if src.is_dir():
        shutil.copytree(src, dst, symlinks=True)
    else:
        shutil.copy2(src, dst)
    return dst


def make_zip(src_dir: Path, zip_path: Path, os_name: str):
    zip_path.unlink(missing_ok=True)
    if os_name == "macos":
        # ditto erhaelt Symlinks, Rechte und Signaturen der Bundles
        subprocess.run(["ditto", "-c", "-k", "--sequesterRsrc", str(src_dir), str(zip_path)], check=True)
        return
    with zipfile.ZipFile(zip_path, "w", zipfile.ZIP_DEFLATED) as zf:
        for f in sorted(src_dir.rglob("*")):
            zf.write(f, f.relative_to(src_dir))


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--build-dir", default="build")
    ap.add_argument("--out", default="dist")
    ap.add_argument("--os", required=True, choices=["windows", "macos", "linux"])
    args = ap.parse_args()

    build_dir = Path(args.build_dir).resolve()
    out = Path(args.out).resolve()
    stage_root = out / "stage"
    shutil.rmtree(stage_root, ignore_errors=True)
    out.mkdir(parents=True, exist_ok=True)
    all_dir = stage_root / "AllPlugins"
    all_dir.mkdir(parents=True)

    missing = []
    for p in load_plugins():
        pid, name = p["id"], p["name"]
        bundles = find_bundles(build_dir, pid)
        if not bundles:
            missing.append(pid)
            continue

        stage = stage_root / pid
        stage.mkdir(parents=True)
        for b in bundles:
            copied = copy_bundle(b, stage)
            if args.os == "macos":
                subprocess.run(["codesign", "--force", "--deep", "--sign", "-", str(copied)], check=True)
            copy_bundle(copied, all_dir)

        (stage / "INSTALLATION.txt").write_text(INSTALL[args.os].format(name=name), encoding="utf-8")
        make_zip(stage, out / f"{pid}-{args.os}.zip", args.os)
        print(f"  {pid}: {', '.join(b.name for b in bundles)}")

    (all_dir / "INSTALLATION.txt").write_text(INSTALL[args.os].format(name="<Plugin-Name>"), encoding="utf-8")
    make_zip(all_dir, out / f"AllPlugins-{args.os}.zip", args.os)
    shutil.rmtree(stage_root, ignore_errors=True)

    if missing:
        print("FEHLER: keine Build-Ergebnisse fuer: " + ", ".join(missing), file=sys.stderr)
        sys.exit(1)


if __name__ == "__main__":
    main()
