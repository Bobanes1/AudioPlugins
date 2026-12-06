#!/usr/bin/env python3
"""Erzeugt web/plugins.js (Katalog fuer die Web-App) aus allen plugins/*/plugin.json."""
import json
import os
import re
import subprocess
from datetime import datetime, timezone
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
DEFAULT_REPO = "bobanes1/AudioPlugins"


def detect_repo() -> str:
    if os.environ.get("GITHUB_REPOSITORY"):
        return os.environ["GITHUB_REPOSITORY"]
    try:
        url = subprocess.run(["git", "remote", "get-url", "origin"], cwd=ROOT,
                             capture_output=True, text=True, check=True).stdout.strip()
        m = re.search(r"github\.com[:/]([^/]+/[^/.]+)", url) or re.search(r"/git/([^/]+/[^/.]+)", url)
        if m:
            return m.group(1)
    except Exception:
        pass
    return DEFAULT_REPO


def main():
    repo = detect_repo()
    base = f"https://github.com/{repo}/releases/download/latest"
    plugins = []
    for js in sorted((ROOT / "plugins").glob("*/plugin.json")):
        p = json.loads(js.read_text(encoding="utf-8"))
        p["downloads"] = {os_: f"{base}/{p['id']}-{os_}.zip" for os_ in ("windows", "macos", "linux")}
        p["source"] = f"https://github.com/{repo}/tree/HEAD/plugins/{p['id']}"
        plugins.append(p)

    catalog = {
        "repo": repo,
        "generatedAt": datetime.now(timezone.utc).isoformat(timespec="seconds"),
        "bundles": {os_: f"{base}/AllPlugins-{os_}.zip" for os_ in ("windows", "macos", "linux")},
        "plugins": plugins,
    }
    out = ROOT / "web" / "plugins.js"
    out.write_text("// Automatisch generiert von scripts/build_catalog.py - nicht bearbeiten.\n"
                   "window.PLUGIN_CATALOG = " + json.dumps(catalog, ensure_ascii=False, indent=2) + ";\n",
                   encoding="utf-8")
    print(f"{out.relative_to(ROOT)}: {len(plugins)} Plugins ({repo})")


if __name__ == "__main__":
    main()
