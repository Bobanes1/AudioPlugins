#!/usr/bin/env python3
"""Erzeugt catalog.json (Plugin-Katalog fuer die AudioPlugins-App) aus allen plugins/*/plugin.json.

    python scripts/build_catalog.py --out dist/catalog.json

Die App laedt diese Datei aus dem GitHub-Release "latest".
"""
import argparse
import json
import subprocess
from datetime import datetime, timezone
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--out", default="dist/catalog.json")
    ap.add_argument("--sample-zip", action="append", default=[],
                    help="Sample-Paket (ZIP), dessen Groesse in den Katalog uebernommen wird")
    args = ap.parse_args()

    plugins = [json.loads(js.read_text(encoding="utf-8"))
               for js in sorted((ROOT / "plugins").glob("*/plugin.json"))]

    # Download-Groesse der Sample-Pakete (fuer die Anzeige in der App)
    for z in map(Path, args.sample_zip):
        for p in plugins:
            if z.exists() and p.get("samplePack", {}).get("file") == z.name:
                p["samplePack"]["size"] = z.stat().st_size
    try:
        commit = subprocess.run(["git", "rev-parse", "--short", "HEAD"], cwd=ROOT,
                                capture_output=True, text=True).stdout.strip()
    except Exception:
        commit = ""

    catalog = {
        "generatedAt": datetime.now(timezone.utc).isoformat(timespec="seconds"),
        "commit": commit,
        "plugins": plugins,
    }
    out = Path(args.out)
    out.parent.mkdir(parents=True, exist_ok=True)
    out.write_text(json.dumps(catalog, ensure_ascii=False, indent=2) + "\n", encoding="utf-8")
    print(f"{out}: {len(plugins)} Plugins")


if __name__ == "__main__":
    main()
