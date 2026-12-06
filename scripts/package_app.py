#!/usr/bin/env python3
"""Packt die Desktop-App "AudioPlugins" fuer den Download.

    python scripts/package_app.py --build-dir build --out dist --os windows|macos|linux

Ergebnis:
  windows: dist/AudioPlugins-Windows.exe   (eine Datei, keine Installation noetig)
  macos:   dist/AudioPlugins-macOS.dmg     (App in den Programme-Ordner ziehen)
  linux:   dist/AudioPlugins-Linux.tar.gz  (enthaelt install.sh)
"""
import argparse
import io
import shutil
import subprocess
import sys
import tarfile
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent

LINUX_INSTALL_SH = r"""#!/bin/sh
# Installiert die AudioPlugins-App fuer den aktuellen Benutzer (~/.local).
set -e
DIR="$(cd "$(dirname "$0")" && pwd)"
mkdir -p "$HOME/.local/bin" "$HOME/.local/share/applications" "$HOME/.local/share/icons/hicolor/512x512/apps"
cp "$DIR/AudioPlugins" "$HOME/.local/bin/AudioPlugins"
chmod +x "$HOME/.local/bin/AudioPlugins"
cp "$DIR/audioplugins.png" "$HOME/.local/share/icons/hicolor/512x512/apps/audioplugins.png"
{
  echo "[Desktop Entry]"
  echo "Type=Application"
  echo "Name=AudioPlugins"
  echo "Comment=Plugin-Manager fuer VST3-Plugins"
  echo "Exec=$HOME/.local/bin/AudioPlugins"
  echo "Icon=audioplugins"
  echo "Categories=AudioVideo;Audio;"
} > "$HOME/.local/share/applications/audioplugins.desktop"
echo "AudioPlugins installiert. Start ueber das Anwendungsmenue oder: ~/.local/bin/AudioPlugins"
"""


def find_artefacts(build_dir: Path) -> Path:
    arts = [a for a in build_dir.rglob("AudioPluginsApp_artefacts") if a.is_dir()]
    if not arts:
        sys.exit("Desktop-App wurde nicht gebaut (AudioPluginsApp_artefacts fehlt)")
    return arts[0]


def package_windows(art: Path, out: Path):
    exe = next(art.rglob("AudioPlugins.exe"))
    shutil.copy2(exe, out / "AudioPlugins-Windows.exe")
    return "AudioPlugins-Windows.exe"


def package_macos(art: Path, out: Path):
    app = next(p for p in art.rglob("AudioPlugins.app") if p.is_dir())
    stage = out / "dmg-stage"
    shutil.rmtree(stage, ignore_errors=True)
    stage.mkdir(parents=True)
    target = stage / "AudioPlugins.app"
    subprocess.run(["ditto", str(app), str(target)], check=True)
    # Ad-hoc-Signatur (noetig, damit die App auf Apple Silicon startet)
    subprocess.run(["codesign", "--force", "--deep", "--sign", "-", str(target)], check=True)
    (stage / "Applications").symlink_to("/Applications")
    dmg = out / "AudioPlugins-macOS.dmg"
    dmg.unlink(missing_ok=True)
    subprocess.run(["hdiutil", "create", "-volname", "AudioPlugins", "-srcfolder", str(stage),
                    "-ov", "-format", "UDZO", str(dmg)], check=True)
    shutil.rmtree(stage, ignore_errors=True)
    return dmg.name


def package_linux(art: Path, out: Path):
    binary = next(p for p in art.rglob("AudioPlugins") if p.is_file())
    tgz = out / "AudioPlugins-Linux.tar.gz"

    with tarfile.open(tgz, "w:gz") as tf:
        def add(name: str, data: bytes, mode: int):
            info = tarfile.TarInfo(f"AudioPlugins/{name}")
            info.size = len(data)
            info.mode = mode
            tf.addfile(info, io.BytesIO(data))

        add("AudioPlugins", binary.read_bytes(), 0o755)
        add("install.sh", LINUX_INSTALL_SH.encode(), 0o755)
        add("audioplugins.png", (ROOT / "app" / "icon.png").read_bytes(), 0o644)
    return tgz.name


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--build-dir", default="build")
    ap.add_argument("--out", default="dist")
    ap.add_argument("--os", required=True, choices=["windows", "macos", "linux"])
    args = ap.parse_args()

    build_dir = Path(args.build_dir).resolve()
    out = Path(args.out).resolve()
    out.mkdir(parents=True, exist_ok=True)
    art = find_artefacts(build_dir)
    name = {"windows": package_windows, "macos": package_macos, "linux": package_linux}[args.os](art, out)
    print(f"  App: {name}")


if __name__ == "__main__":
    main()
