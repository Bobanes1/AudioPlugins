#!/usr/bin/env python3
"""Baut das Setup der Desktop-App "AudioPlugins" - App + alle Plugins in einem Installer.

    python scripts/package_app.py --build-dir build --out dist --os windows|macos|linux

Ergebnis:
  windows: dist/AudioPlugins-Windows-Setup.exe  Setup-Assistent (Inno Setup): App nach "Programme",
           Startmenue/Desktop, Plugins nach C:\\Program Files\\Common Files\\VST3, Deinstallation
  macos:   dist/AudioPlugins-macOS-Setup.pkg    Installer: App nach /Programme, Plugins (VST3 + AU)
           in die Plug-In-Ordner des angemeldeten Benutzers
  linux:   dist/AudioPlugins-Linux-Setup.tar.gz entpacken, ./AudioPlugins-Setup/install.sh

Jedes Setup schreibt "installed-by-setup.json" ({Id: Version}), damit die App die mitinstallierten
Plugins als installiert erkennt.
"""
import argparse
import io
import json
import os
import plistlib
import re
import shutil
import subprocess
import sys
import tarfile
from html import escape
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from package import find_bundles, load_plugins  # noqa: E402

ROOT = Path(__file__).resolve().parent.parent
MANIFEST = "installed-by-setup.json"


def app_version() -> str:
    text = (ROOT / "CMakeLists.txt").read_text(encoding="utf-8")
    m = re.search(r"project\s*\(\s*AudioPlugins\s+VERSION\s+([0-9.]+)", text)
    return m.group(1) if m else "1.0.0"


def find_app_artefacts(build_dir: Path) -> Path:
    arts = [a for a in build_dir.rglob("AudioPluginsApp_artefacts") if a.is_dir()]
    if not arts:
        sys.exit("Desktop-App wurde nicht gebaut (AudioPluginsApp_artefacts fehlt)")
    return arts[0]


def collect_plugins(build_dir: Path, ext: str):
    """[(plugin.json, [Bundles mit Endung ext ...])] fuer alle gebauten Plugins."""
    result, missing = [], []
    for p in load_plugins():
        bundles = [b for b in find_bundles(build_dir, p["id"]) if b.suffix in ext]
        if bundles:
            result.append((p, bundles))
        else:
            missing.append(p["id"])
    if missing:
        sys.exit("FEHLER: keine Build-Ergebnisse fuer: " + ", ".join(missing))
    return result


SAMPLES_DIR = None   # Path, per --samples gesetzt: Ordner mit entpackten Sample-Paketen


def sample_folder(p):
    """Entpacktes Sample-Paket eines Plugins (z.B. <samples>/GrooveKit) oder None."""
    pack = p.get("samplePack")
    if not pack or SAMPLES_DIR is None:
        if pack:
            print(f"  Hinweis: {p['id']} ohne Samples im Setup (--samples fehlt) - die App laedt sie nach")
        return None
    d = SAMPLES_DIR / pack.get("folder", p["id"])
    if not (d / "version.txt").exists():
        print(f"  Hinweis: Sample-Paket fuer {p['id']} nicht gefunden ({d}) - die App laedt es nach")
        return None
    return d


def copy_tree(src: Path, dst: Path):
    if dst.exists():
        shutil.rmtree(dst)
    shutil.copytree(src, dst, symlinks=True)


# =====================================================================================
# Windows: Inno Setup
# =====================================================================================
def find_iscc() -> str:
    for c in (shutil.which("iscc"), shutil.which("ISCC"),
              os.path.expandvars(r"%ProgramFiles(x86)%\Inno Setup 6\ISCC.exe"),
              os.path.expandvars(r"%ProgramFiles%\Inno Setup 6\ISCC.exe")):
        if c and Path(c).exists():
            return c
    sys.exit("Inno Setup (ISCC.exe) nicht gefunden - z.B. 'choco install innosetup'")


def iss_str(s: str) -> str:
    """Text fuer Inno-Script-Werte: Anfuehrungszeichen und geschweifte Klammern maskieren."""
    return s.replace('"', '""').replace("{", "{{")


def make_iss(stage: Path, out: Path, plugins) -> str:
    version = app_version()
    lines = [
        "; Automatisch erzeugt von scripts/package_app.py",
        "[Setup]",
        "AppId={{B6F2C3D1-7A4E-4C9B-9E2F-5D8A1C3E7F60}",
        "AppName=AudioPlugins",
        f"AppVersion={version}",
        f"AppVerName=AudioPlugins {version}",
        "AppPublisher=AudioPlugins",
        "DefaultDirName={autopf}\\AudioPlugins",
        "DefaultGroupName=AudioPlugins",
        "DisableProgramGroupPage=yes",
        "PrivilegesRequired=admin",
        "ArchitecturesAllowed=x64compatible",
        "ArchitecturesInstallIn64BitMode=x64compatible",
        f"OutputDir={out}",
        "OutputBaseFilename=AudioPlugins-Windows-Setup",
        f"SetupIconFile={ROOT / 'app' / 'icon.ico'}",
        "UninstallDisplayIcon={app}\\AudioPlugins.exe",
        "UninstallDisplayName=AudioPlugins (App & Plugins)",
        "WizardStyle=modern",
        "Compression=lzma2/max",
        "SolidCompression=yes",
        "CloseApplications=yes",
        "",
        "[Languages]",
        'Name: "de"; MessagesFile: "compiler:Languages\\German.isl"',
        "",
        "[Types]",
        'Name: "full"; Description: "App und alle Plugins (empfohlen)"',
        'Name: "apponly"; Description: "Nur die App (Plugins später in der App auswählen)"',
        'Name: "custom"; Description: "Benutzerdefiniert"; Flags: iscustom',
        "",
        "[Components]",
        'Name: "app"; Description: "AudioPlugins-App (Plugin-Manager)"; Types: full apponly custom; Flags: fixed',
        'Name: "plugins"; Description: "Plugins (VST3 für Ableton, FL Studio, Cubase, Bitwig, Reaper …)"; Types: full',
    ]
    for p, _ in plugins:
        kind = "Instrument" if p.get("type") == "instrument" else "Effekt"
        lines.append(f'Name: "plugins\\{p["id"].lower()}"; Description: "{iss_str(p["name"])}  ({kind}, {iss_str(p.get("category", ""))})"; Types: full')

    lines += [
        "",
        "[Tasks]",
        'Name: "desktopicon"; Description: "{cm:CreateDesktopIcon}"; GroupDescription: "{cm:AdditionalIcons}"',
        "",
        "[Files]",
        f'Source: "{stage}\\AudioPlugins.exe"; DestDir: "{{app}}"; Components: app; Flags: ignoreversion',
    ]
    for p, bundles in plugins:
        for b in bundles:
            lines.append(f'Source: "{stage}\\VST3\\{b.name}\\*"; DestDir: "{{commoncf64}}\\VST3\\{iss_str(b.name)}"; '
                         f'Components: plugins\\{p["id"].lower()}; Flags: ignoreversion recursesubdirs createallsubdirs')
        if (stage / "Samples" / p["id"]).is_dir():
            folder = p["samplePack"].get("folder", p["id"])
            lines.append(f'Source: "{stage}\\Samples\\{p["id"]}\\*"; DestDir: "{{commonappdata}}\\AudioPlugins\\Samples\\{folder}"; '
                         f'Components: plugins\\{p["id"].lower()}; Flags: ignoreversion recursesubdirs createallsubdirs')

    lines += [
        "",
        "[Icons]",
        'Name: "{autoprograms}\\AudioPlugins"; Filename: "{app}\\AudioPlugins.exe"',
        'Name: "{autodesktop}\\AudioPlugins"; Filename: "{app}\\AudioPlugins.exe"; Tasks: desktopicon',
        "",
        "[Run]",
        'Filename: "{app}\\AudioPlugins.exe"; Description: "{cm:LaunchProgram,AudioPlugins}"; '
        "Flags: nowait postinstall skipifsilent runasoriginaluser",
        "",
        "[UninstallDelete]",
        f'Type: files; Name: "{{commonappdata}}\\AudioPlugins\\{MANIFEST}"',
        'Type: dirifempty; Name: "{commonappdata}\\AudioPlugins\\Samples"',
        'Type: dirifempty; Name: "{commonappdata}\\AudioPlugins"',
        "",
        "[Code]",
        "// Versionsliste der mitinstallierten Plugins fuer die App schreiben",
        "procedure CurStepChanged(CurStep: TSetupStep);",
        "var S: String;",
        "begin",
        "  if CurStep = ssPostInstall then",
        "  begin",
        "    S := '';",
    ]
    for p, _ in plugins:
        lines.append(f"    if WizardIsComponentSelected('plugins\\{p['id'].lower()}') then "
                     f"S := S + ', \"{p['id']}\": \"{p['version']}\"';")
    lines += [
        "    if S <> '' then Delete(S, 1, 2);",
        "    ForceDirectories(ExpandConstant('{commonappdata}\\AudioPlugins'));",
        f"    SaveStringToFile(ExpandConstant('{{commonappdata}}\\AudioPlugins\\{MANIFEST}'), '{{' + S + '}}', False);",
        "  end;",
        "end;",
        "",
    ]
    return "\n".join(lines)


def package_windows(build_dir: Path, art: Path, out: Path):
    plugins = collect_plugins(build_dir, {".vst3"})
    stage = out / "setup-stage"
    shutil.rmtree(stage, ignore_errors=True)
    (stage / "VST3").mkdir(parents=True)
    shutil.copy2(next(art.rglob("AudioPlugins.exe")), stage / "AudioPlugins.exe")
    for p, bundles in plugins:
        for b in bundles:
            copy_tree(b, stage / "VST3" / b.name)
        if (sf := sample_folder(p)) is not None:
            copy_tree(sf, stage / "Samples" / p["id"])

    iss = stage / "AudioPlugins.iss"
    iss.write_text(make_iss(stage, out, plugins), encoding="utf-8-sig")
    subprocess.run([find_iscc(), "/Q", str(iss)], check=True)
    shutil.rmtree(stage, ignore_errors=True)
    return "AudioPlugins-Windows-Setup.exe"


# =====================================================================================
# macOS: Installer-Paket (.pkg) mit Auswahl pro Plugin
# =====================================================================================
PLUGIN_POSTINSTALL = r"""#!/bin/bash
# Kopiert das Plugin in die Plug-In-Ordner des angemeldeten Benutzers (dort sucht auch die App)
ID="__ID__"; NAME="__NAME__"; VERSION="__VERSION__"
SRC="/Library/Application Support/AudioPlugins/Setup/$ID"

USER_NAME=$(stat -f%Su /dev/console)
if [ -z "$USER_NAME" ] || [ "$USER_NAME" = "root" ] || [ "$USER_NAME" = "loginwindow" ]; then
  LIB="/Library"; OWNER="root:wheel"          # niemand angemeldet: systemweit installieren
else
  HOME_DIR=$(dscl . -read "/Users/$USER_NAME" NFSHomeDirectory | awk '{print $2}')
  LIB="$HOME_DIR/Library"; OWNER="$USER_NAME:staff"
fi

install_bundle() {  # $1 = Unterordner (VST3/Components), $2 = Endung
  local src="$SRC/$NAME.$2"
  [ -d "$src" ] || return 0
  local dir="$LIB/Audio/Plug-Ins/$1"
  mkdir -p "$dir"
  rm -rf "$dir/$NAME.$2"
  ditto "$src" "$dir/$NAME.$2"
  chown "$OWNER" "$LIB/Audio/Plug-Ins" "$dir" 2>/dev/null || true
  chown -R "$OWNER" "$dir/$NAME.$2" 2>/dev/null || true
  xattr -dr com.apple.quarantine "$dir/$NAME.$2" 2>/dev/null || true
}
install_bundle VST3 vst3
install_bundle Components component

# Sample-Paket (falls enthalten), z.B. fuer Groove Kit
if [ -d "$SRC/Samples" ]; then
  for d in "$SRC/Samples"/*; do
    dest="$LIB/Application Support/AudioPlugins/Samples/$(basename "$d")"
    mkdir -p "$(dirname "$dest")"
    rm -rf "$dest"
    ditto "$d" "$dest"
  done
fi

# Versionsliste fuer die AudioPlugins-App
APPDIR="$LIB/Application Support/AudioPlugins"
mkdir -p "$APPDIR/setup-versions"
echo "$VERSION" > "$APPDIR/setup-versions/$ID"
{
  printf '{'
  sep=""
  for f in "$APPDIR/setup-versions"/*; do
    printf '%s"%s": "%s"' "$sep" "$(basename "$f")" "$(head -n1 "$f")"
    sep=", "
  done
  printf '}\n'
} > "$APPDIR/__MANIFEST__"
chown -R "$OWNER" "$APPDIR" 2>/dev/null || true

rm -rf "$SRC"
rmdir "/Library/Application Support/AudioPlugins/Setup" 2>/dev/null || true
# Logic Pro / GarageBand: Audio-Unit-Cache auffrischen
killall -9 AudioComponentRegistrar 2>/dev/null || true
exit 0
"""

WELCOME_HTML = """<html><body style="font-family: -apple-system, Helvetica; font-size: 13px">
<h2>AudioPlugins</h2>
<p>Dieses Setup installiert die <b>AudioPlugins-App</b> in den Programme-Ordner und – wenn ausgewählt –
alle <b>Plugins</b> als VST3 und Audio Unit (für Logic Pro und GarageBand).</p>
<p>Unter „Anpassen“ kannst du einzelne Plugins abwählen. Weitere Plugins und Updates installierst du
später mit einem Klick in der App.</p>
<p>Nach der Installation die DAW (neu) starten bzw. nach neuen Plugins suchen lassen.
Hersteller: <b>AudioPlugins</b>.</p>
</body></html>
"""

CONCLUSION_HTML = """<html><body style="font-family: -apple-system, Helvetica; font-size: 13px">
<h2>Fertig!</h2>
<p>Die App findest du unter <b>Programme → AudioPlugins</b>.</p>
<ul>
<li><b>Logic Pro / GarageBand:</b> neu starten – die Audio Units werden automatisch geprüft.</li>
<li><b>Ableton Live:</b> Einstellungen → Plug-Ins → „Audio Units“ bzw. „VST3 System-Ordner“ an → Neu scannen.</li>
<li><b>FL Studio:</b> Options → Manage plugins → „Find installed plugins“.</li>
</ul>
</body></html>
"""


def unrelocatable_component_plist(root: Path, plist: Path):
    """Bundles im Paket nicht 'relocatable' machen - sonst ueberschreibt der Installer
    vorhandene Kopien an anderer Stelle statt am Zielort zu installieren."""
    subprocess.run(["pkgbuild", "--analyze", "--root", str(root), str(plist)], check=True)
    data = plistlib.loads(plist.read_bytes())

    def fix(entries):
        for e in entries:
            e["BundleIsRelocatable"] = False
            e["BundleOverwriteAction"] = "upgrade"
            fix(e.get("ChildBundles", []))

    fix(data)
    plist.write_bytes(plistlib.dumps(data))


def package_macos(build_dir: Path, art: Path, out: Path):
    plugins = collect_plugins(build_dir, {".vst3", ".component"})
    version = app_version()
    work = out / "pkg-work"
    shutil.rmtree(work, ignore_errors=True)
    pkgs, res = work / "pkgs", work / "resources"
    pkgs.mkdir(parents=True)
    res.mkdir()

    # --- App -> /Applications
    app_root = work / "app-root"
    app_root.mkdir()
    app = next(p for p in art.rglob("AudioPlugins.app") if p.is_dir())
    subprocess.run(["ditto", str(app), str(app_root / "AudioPlugins.app")], check=True)
    subprocess.run(["codesign", "--force", "--deep", "--sign", "-", str(app_root / "AudioPlugins.app")], check=True)
    unrelocatable_component_plist(app_root, work / "app.plist")
    subprocess.run(["pkgbuild", "--root", str(app_root), "--component-plist", str(work / "app.plist"),
                    "--identifier", "com.audioplugins.app", "--version", version,
                    "--install-location", "/Applications", str(pkgs / "app.pkg")], check=True)

    # --- je Plugin ein Paket (Zwischenablage + postinstall in den Benutzer-Ordner)
    choices, refs = [], [f'<pkg-ref id="com.audioplugins.app" version="{version}" onConclusion="none">app.pkg</pkg-ref>']
    for p, bundles in plugins:
        pid = p["id"]
        root = work / f"root-{pid}"
        (root / pid).mkdir(parents=True)
        for b in bundles:
            dst = root / pid / b.name
            copy_tree(b, dst)
            subprocess.run(["codesign", "--force", "--deep", "--sign", "-", str(dst)], check=True)
        if (sf := sample_folder(p)) is not None:
            copy_tree(sf, root / pid / "Samples" / p["samplePack"].get("folder", pid))

        scripts = work / f"scripts-{pid}"
        scripts.mkdir()
        post = scripts / "postinstall"
        post.write_text(PLUGIN_POSTINSTALL.replace("__ID__", pid).replace("__NAME__", p["name"])
                        .replace("__VERSION__", p["version"]).replace("__MANIFEST__", MANIFEST), encoding="utf-8")
        post.chmod(0o755)

        unrelocatable_component_plist(root, work / f"{pid}.plist")
        ident = f"com.audioplugins.plugin.{pid.lower()}"
        subprocess.run(["pkgbuild", "--root", str(root), "--component-plist", str(work / f"{pid}.plist"),
                        "--scripts", str(scripts), "--identifier", ident, "--version", p["version"],
                        "--install-location", "/Library/Application Support/AudioPlugins/Setup",
                        str(pkgs / f"{pid}.pkg")], check=True)

        kind = "Instrument" if p.get("type") == "instrument" else "Effekt"
        choices.append(f'<choice id="p_{pid}" title="{escape(p["name"])}" '
                       f'description="{escape(kind + " – " + p.get("description", ""))}">'
                       f'<pkg-ref id="{ident}"/></choice>')
        refs.append(f'<pkg-ref id="{ident}" version="{p["version"]}" onConclusion="none">{pid}.pkg</pkg-ref>')

    outline = "\n".join(f'      <line choice="p_{p["id"]}"/>' for p, _ in plugins)
    distribution = f"""<?xml version="1.0" encoding="utf-8"?>
<installer-gui-script minSpecVersion="2">
  <title>AudioPlugins</title>
  <welcome file="welcome.html" mime-type="text/html"/>
  <conclusion file="conclusion.html" mime-type="text/html"/>
  <options customize="allow" require-scripts="false" rootVolumeOnly="true" hostArchitectures="arm64,x86_64"/>
  <domains enable_localSystem="true"/>
  <choices-outline>
    <line choice="app"/>
    <line choice="plugins">
{outline}
    </line>
  </choices-outline>
  <choice id="app" title="AudioPlugins-App" description="Plugin-Manager: Plugins installieren, aktualisieren, entfernen." enabled="false" selected="true">
    <pkg-ref id="com.audioplugins.app"/>
  </choice>
  <choice id="plugins" title="Plugins (VST3 + Audio Unit)" description="Alle Plugins für Logic Pro, Ableton Live, FL Studio &amp; Co."/>
  {chr(10).join("  " + c for c in choices)}
  {chr(10).join("  " + r for r in refs)}
</installer-gui-script>
"""
    (work / "distribution.xml").write_text(distribution, encoding="utf-8")
    (res / "welcome.html").write_text(WELCOME_HTML, encoding="utf-8")
    (res / "conclusion.html").write_text(CONCLUSION_HTML, encoding="utf-8")

    target = out / "AudioPlugins-macOS-Setup.pkg"
    target.unlink(missing_ok=True)
    subprocess.run(["productbuild", "--distribution", str(work / "distribution.xml"), "--resources", str(res),
                    "--package-path", str(pkgs), str(target)], check=True)
    shutil.rmtree(work, ignore_errors=True)
    return target.name


# =====================================================================================
# Linux: Setup-Archiv mit install.sh / uninstall.sh
# =====================================================================================
LINUX_INSTALL_SH = r"""#!/bin/sh
# Installiert AudioPlugins (App + Plugins) fuer den aktuellen Benutzer.
#   ./install.sh               App und alle Plugins
#   ./install.sh --app-only    nur die App
set -e
DIR="$(cd "$(dirname "$0")" && pwd)"
CONF="${XDG_CONFIG_HOME:-$HOME/.config}/AudioPlugins"
SHARE="$HOME/.local/share/audioplugins"

mkdir -p "$HOME/.local/bin" "$HOME/.local/share/applications" "$HOME/.local/share/icons/hicolor/512x512/apps" "$SHARE"
cp "$DIR/AudioPlugins" "$HOME/.local/bin/AudioPlugins"
chmod +x "$HOME/.local/bin/AudioPlugins"
cp "$DIR/audioplugins.png" "$HOME/.local/share/icons/hicolor/512x512/apps/audioplugins.png"
cp "$DIR/uninstall.sh" "$SHARE/uninstall.sh"
chmod +x "$SHARE/uninstall.sh"
{
  echo "[Desktop Entry]"
  echo "Type=Application"
  echo "Name=AudioPlugins"
  echo "Comment=Plugin-Manager für VST3-Plugins"
  echo "Exec=$HOME/.local/bin/AudioPlugins"
  echo "Icon=audioplugins"
  echo "Categories=AudioVideo;Audio;"
} > "$HOME/.local/share/applications/audioplugins.desktop"
echo "App installiert:     ~/.local/bin/AudioPlugins (auch im Anwendungsmenü)"

if [ "$1" != "--app-only" ]; then
  mkdir -p "$HOME/.vst3" "$CONF"
  for b in "$DIR"/plugins/*.vst3; do
    rm -rf "$HOME/.vst3/$(basename "$b")"
    cp -r "$b" "$HOME/.vst3/"
    echo "Plugin installiert:  ~/.vst3/$(basename "$b")"
  done
  if [ -d "$DIR/samples" ]; then
    mkdir -p "$HOME/.local/share/AudioPlugins/Samples"
    for d in "$DIR"/samples/*; do
      rm -rf "$HOME/.local/share/AudioPlugins/Samples/$(basename "$d")"
      cp -r "$d" "$HOME/.local/share/AudioPlugins/Samples/"
      echo "Samples installiert: ~/.local/share/AudioPlugins/Samples/$(basename "$d")"
    done
  fi
  cp "$DIR/__MANIFEST__" "$CONF/__MANIFEST__"
fi
echo
echo "Fertig. In der DAW (Bitwig, Reaper, Ardour ...) nach neuen Plugins suchen lassen."
echo "Deinstallieren: ~/.local/share/audioplugins/uninstall.sh"
"""

LINUX_UNINSTALL_SH = r"""#!/bin/sh
# Entfernt die AudioPlugins-App. Mit --all auch alle AudioPlugins-Plugins aus ~/.vst3.
CONF="${XDG_CONFIG_HOME:-$HOME/.config}/AudioPlugins"
rm -f "$HOME/.local/bin/AudioPlugins" "$HOME/.local/share/applications/audioplugins.desktop" \
      "$HOME/.local/share/icons/hicolor/512x512/apps/audioplugins.png"
if [ "$1" = "--all" ]; then
__REMOVE_PLUGINS__
  rm -rf "$CONF" "$HOME/.local/share/AudioPlugins/Samples"
  echo "App und Plugins entfernt."
else
  echo "App entfernt (Plugins bleiben; mit --all ebenfalls entfernen)."
fi
rm -rf "$HOME/.local/share/audioplugins"
"""


def package_linux(build_dir: Path, art: Path, out: Path):
    plugins = collect_plugins(build_dir, {".vst3"})
    binary = next(p for p in art.rglob("AudioPlugins") if p.is_file())
    manifest = json.dumps({p["id"]: p["version"] for p, _ in plugins}, indent=2) + "\n"
    remove = "\n".join(f'  rm -rf "$HOME/.vst3/{b.name}"' for _, bs in plugins for b in bs)
    tgz = out / "AudioPlugins-Linux-Setup.tar.gz"

    with tarfile.open(tgz, "w:gz") as tf:
        def add(name: str, data: bytes, mode: int):
            info = tarfile.TarInfo(f"AudioPlugins-Setup/{name}")
            info.size = len(data)
            info.mode = mode
            tf.addfile(info, io.BytesIO(data))

        add("AudioPlugins", binary.read_bytes(), 0o755)
        add("install.sh", LINUX_INSTALL_SH.replace("__MANIFEST__", MANIFEST).encode(), 0o755)
        add("uninstall.sh", LINUX_UNINSTALL_SH.replace("__REMOVE_PLUGINS__", remove).encode(), 0o755)
        add("audioplugins.png", (ROOT / "app" / "icon.png").read_bytes(), 0o644)
        add(MANIFEST, manifest.encode(), 0o644)
        for p, bundles in plugins:
            for b in bundles:
                tf.add(b, arcname=f"AudioPlugins-Setup/plugins/{b.name}")
            if (sf := sample_folder(p)) is not None:
                tf.add(sf, arcname=f"AudioPlugins-Setup/samples/{p['samplePack'].get('folder', p['id'])}")
    return tgz.name


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--build-dir", default="build")
    ap.add_argument("--out", default="dist")
    ap.add_argument("--os", required=True, choices=["windows", "macos", "linux"])
    ap.add_argument("--samples", help="Ordner mit entpackten Sample-Paketen (z.B. dist/samples mit GrooveKit/)")
    args = ap.parse_args()

    global SAMPLES_DIR
    SAMPLES_DIR = Path(args.samples).resolve() if args.samples else None

    build_dir = Path(args.build_dir).resolve()
    out = Path(args.out).resolve()
    out.mkdir(parents=True, exist_ok=True)
    art = find_app_artefacts(build_dir)
    fn = {"windows": package_windows, "macos": package_macos, "linux": package_linux}[args.os]
    print(f"  Setup: {fn(build_dir, art, out)}")


if __name__ == "__main__":
    main()
