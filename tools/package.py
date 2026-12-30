"""Packages an EDOPro Team Play release.

Writes into --out:
  update-v<N>.zip           what the in-game updater installs over an existing copy
                            (ygoprodll.exe, ocgcore.dll, config/user_configs.json)
  EDOPro-TeamPlay-v<N>.zip  a complete first install for new players
  update-mac-v<N>.zip, EDOPro-TeamPlay-v<N>-mac.zip  the same for Macs (with --mac)
and updates the GitHub Pages site in --site:
  check/<k>.json  for every k < N: tells a v<k> client to download update-v<N>.zip
  check/mac/<k>.json  the same for Macs
  install-mac.sh  what the one-line install for Macs runs
  latest.json     the newest version and its download links
  index.html      a small download page

The client of version k fetches check/<k>.json (its URL is baked in at build time). The newest
version has no check file, so it never offers itself an update.
"""
import argparse
import hashlib
import json
import os
import subprocess
import tarfile
import zipfile

OWNER = "itsprofoak26-code"
# Files we ship on top of the asset pack (e.g. config/user_configs.json: image URLs and the
# CardScripts/BabelCDB repositories that keep base cards current)
PACKAGE_DIR = os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))), "package")
UPDATES_REPO = "teamplay-updates"


def display_version(version):
    """Public version name: the plain build number (v1, v2, ...)."""
    return str(version)


def release_url(version, name):
    return f"https://github.com/{OWNER}/{UPDATES_REPO}/releases/download/v{display_version(version)}/{name}"


def git_files(repo):
    out = subprocess.run(["git", "-C", repo, "ls-files", "-z"], check=True, capture_output=True).stdout
    return [p for p in out.decode("utf-8").split("\0") if p]


def add_file(zf, path, arcname):
    zf.write(path, arcname.replace("\\", "/"))


def build_update_zip(path, bin_dir, run_dir):
    with zipfile.ZipFile(path, "w", zipfile.ZIP_DEFLATED) as zf:
        add_file(zf, os.path.join(bin_dir, "ygoprodll.exe"), "ygoprodll.exe")
        add_file(zf, os.path.join(bin_dir, "ocgcore.dll"), "ocgcore.dll")
        add_file(zf, os.path.join(PACKAGE_DIR, "config", "user_configs.json"), "config/user_configs.json")


def add_mac_files(zf, mac_tar, top=""):
    """The app and the engine from the Mac build, still executable after unzipping."""
    count = 0
    with tarfile.open(mac_tar) as tar:
        for member in tar:
            if member.isdir():
                continue
            name = member.name[2:] if member.name.startswith("./") else member.name
            if not member.isfile() or name.startswith("/") or ".." in name.split("/"):
                raise SystemExit(f"unexpected entry in the Mac build: {member.name}")
            info = zipfile.ZipInfo(top + name, (2026, 1, 1, 0, 0, 0))
            info.create_system = 3
            info.compress_type = zipfile.ZIP_DEFLATED
            info.external_attr = (0o100000 | (0o755 if member.mode & 0o100 else 0o644)) << 16
            zf.writestr(info, tar.extractfile(member).read())
            count += 1
    if not count:
        raise SystemExit("the Mac build is empty")


def build_mac_update_zip(path, mac_tar):
    with zipfile.ZipFile(path, "w", zipfile.ZIP_DEFLATED) as zf:
        add_mac_files(zf, mac_tar)
        add_file(zf, os.path.join(PACKAGE_DIR, "config", "user_configs.json"), "config/user_configs.json")


def build_install_zip(path, bin_dir, run_dir, cardscripts_dir, mac_tar=None):
    top = "EDOPro-TeamPlay/"
    added = set()

    def put(src, arc):
        arc = arc.replace("\\", "/")
        if arc in added or not os.path.isfile(src):
            return
        added.add(arc)
        zf.write(src, top + arc)

    with zipfile.ZipFile(path, "w", zipfile.ZIP_DEFLATED, compresslevel=6) as zf:
        # Our build and settings first (they win over the asset pack's copies)
        if mac_tar:
            add_mac_files(zf, mac_tar, top)
        else:
            put(os.path.join(bin_dir, "ygoprodll.exe"), "ygoprodll.exe")
            put(os.path.join(bin_dir, "ocgcore.dll"), "ocgcore.dll")
        put(os.path.join(PACKAGE_DIR, "config", "user_configs.json"), "config/user_configs.json")
        put(os.path.join(run_dir, "cacert.pem"), "cacert.pem")
        for name in sorted(os.listdir(os.path.join(run_dir, "deck"))):
            if name.endswith(".ydk"):
                put(os.path.join(run_dir, "deck", name), "deck/" + name)
        # ProjectIgnis/Distribution: the files it tracks, as committed (not our local edits)
        for rel in git_files(run_dir):
            if rel in ("config/system.conf", ".editorconfig", ".gitattributes", ".gitignore", ".gitmodules", "update.sh"):
                continue
            put(os.path.join(run_dir, rel), rel)
        system_conf = subprocess.run(["git", "-C", run_dir, "show", "HEAD:config/system.conf"],
                                     check=True, capture_output=True).stdout
        zf.writestr(top + "config/system.conf", system_conf)
        added.add("config/system.conf")
        # Base card databases and scripts (the client keeps them current from GitHub afterwards)
        exp = os.path.join(run_dir, "expansions")
        for name in sorted(os.listdir(exp)):
            # Set databases go stale (cards are renumbered on release); the client downloads current ones
            if name.endswith(".cdb") and not name.startswith(("prerelease-", "release-")):
                put(os.path.join(exp, name), "expansions/" + name)
        for rel in git_files(cardscripts_dir):
            if rel.startswith(".github/") or not rel.endswith(".lua"):
                continue
            put(os.path.join(cardscripts_dir, rel), "script/" + rel)
        puzzles = os.path.join(run_dir, "puzzles", "Canon collection")
        for rel in git_files(puzzles):
            put(os.path.join(puzzles, rel), "puzzles/Canon collection/" + rel)
    return len(added)


def md5(path):
    h = hashlib.md5()
    with open(path, "rb") as f:
        for chunk in iter(lambda: f.read(1 << 20), b""):
            h.update(chunk)
    return h.hexdigest()


INSTALL_MAC = """#!/bin/bash
# Installs EDOPro Team Play in ~/Applications/EDOPro-TeamPlay, or repairs the copy that is there.
# Your settings, decks and replays are kept.
set -e
url="@URL@"
dir="$HOME/Applications/EDOPro-TeamPlay"
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
echo "Downloading EDOPro Team Play..."
curl -fL --progress-bar -o "$tmp/game.zip" "$url"
echo "Unpacking..."
keep=()
if [ -f "$dir/config/system.conf" ]; then keep=(--exclude "EDOPro-TeamPlay/config/system.conf" --exclude "EDOPro-TeamPlay/deck/*"); fi
mkdir -p "$HOME/Applications"
rm -rf "$dir/EDOPro-TeamPlay.app"
# not unzip: the one on Macs fails on names with symbols such as a star
LC_ALL=en_US.UTF-8 tar -xf "$tmp/game.zip" -C "$HOME/Applications" ${keep[@]+"${keep[@]}"}
echo "Done. The game is in $dir"
open "$dir/EDOPro-TeamPlay.app"
"""


def write_checks(folder, version, update_zip):
    os.makedirs(folder, exist_ok=True)
    manifest = [{
        "name": os.path.basename(update_zip),
        "url": release_url(version, os.path.basename(update_zip)),
        "md5": md5(update_zip),
    }]
    for k in range(1, version):
        with open(os.path.join(folder, f"{k}.json"), "w", newline="\n") as f:
            json.dump(manifest, f, indent=1)
    return manifest


def update_mac_site(site, version, mac_update_zip, mac_install_zip):
    write_checks(os.path.join(site, "check", "mac"), version, mac_update_zip)
    with open(os.path.join(site, "install-mac.sh"), "w", encoding="utf-8", newline="\n") as f:
        f.write(INSTALL_MAC.replace("@URL@", release_url(version, os.path.basename(mac_install_zip))))


def update_site(site, version, update_zip, install_zip, notes, mac_update_zip=None, mac_install_zip=None):
    manifest = write_checks(os.path.join(site, "check"), version, update_zip)
    install_url = release_url(version, os.path.basename(install_zip))
    mac = ""
    if mac_update_zip:
        update_mac_site(site, version, mac_update_zip, mac_install_zip)
    # Without a new Mac version the page keeps offering the last one
    if os.path.exists(os.path.join(site, "install-mac.sh")):
        mac = f"""<h2>Mac</h2>
<p>Open <b>Terminal</b>, paste this line and press Return:</p>
<pre>curl -fsSL https://{OWNER}.github.io/{UPDATES_REPO}/install-mac.sh | bash</pre>
<p>It puts the game in <code>Applications/EDOPro-TeamPlay</code> in your home folder and starts it. Later, open
<code>EDOPro-TeamPlay</code> there. The game has no Apple developer signature, so macOS blocks it when it is
downloaded with a browser; this way it is not blocked.</p>
"""
    with open(os.path.join(site, "latest.json"), "w", newline="\n") as f:
        json.dump({"version": version, "display": display_version(version), "install": install_url,
                   "update": manifest[0]["url"], "notes": notes}, f, indent=1)
    with open(os.path.join(site, ".nojekyll"), "w") as f:
        pass
    with open(os.path.join(site, "index.html"), "w", encoding="utf-8", newline="\n") as f:
        f.write(f"""<!doctype html>
<html lang="en"><head><meta charset="utf-8"><meta name="viewport" content="width=device-width, initial-scale=1">
<title>EDOPro Team Play</title>
<style>body{{font-family:system-ui,sans-serif;max-width:40rem;margin:2rem auto;padding:0 1rem;line-height:1.5}}
a.button{{display:inline-block;padding:.6rem 1rem;background:#2563eb;color:#fff;border-radius:6px;text-decoration:none}}
pre{{background:#f1f5f9;padding:.8rem;border-radius:6px;overflow-x:auto}}</style>
</head><body>
<h1>EDOPro Team Play</h1>
<p>A team mode for EDOPro where teammates play at the same time: two teams, 3-way or 4-way, with up to 3 duelists each.</p>
<h2>Windows</h2>
<p><a class="button" href="{install_url}">Download v{display_version(version)} for Windows</a></p>
<p>Unzip it anywhere and run <code>ygoprodll.exe</code>. The game keeps itself up to date: card updates
come from Project Ignis, and Team Play updates are offered from the main menu.</p>
<h3 id="missing">The game is missing or won't start</h3>
<p>If <code>ygoprodll.exe</code> is not in the folder, or the game stopped working after an update, your antivirus has
probably removed or blocked it. The game is new and has no digital signature, which some antivirus programs distrust.</p>
<ol>
<li>Check that you downloaded the Windows file with the button above, not the Mac file or GitHub's "Source code".
Windows may show <code>ygoprodll.exe</code> as just <code>ygoprodll</code>, type "Application".</li>
<li>Open <b>Windows Security</b>, <b>Virus &amp; threat protection</b>, <b>Protection history</b>. With another antivirus,
open its quarantine list.</li>
<li>If <code>ygoprodll.exe</code> or <code>ocgcore.dll</code> is listed, send a screenshot to the person who gave you
this link, so the false alarm can be reported.</li>
<li>If you downloaded the game from this page and trust it, restore or allow that one file. If it is still missing,
unzip the download again.</li>
</ol>
<p>Leave your antivirus on: there is no need to switch it off for this game.</p>
{mac}<p>Rules: <a href="https://github.com/{OWNER}/edopro-teamplay/blob/main/TEAMPLAY_RULES.md">TEAMPLAY_RULES.md</a>.
Source: <a href="https://github.com/{OWNER}/edopro/tree/teamplay">EDOPro fork</a>,
<a href="https://github.com/{OWNER}/ygopro-core/tree/teamplay">engine fork</a> (GNU AGPL v3).</p>
</body></html>
""")


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--version", type=int, required=True)
    ap.add_argument("--bin", required=True, help="folder with the built ygoprodll.exe and ocgcore.dll")
    ap.add_argument("--run", required=True, help="the run/ folder (ProjectIgnis/Distribution checkout)")
    ap.add_argument("--cardscripts", required=True)
    ap.add_argument("--out", required=True)
    ap.add_argument("--site", required=True, help="checkout of the teamplay-updates Pages repo")
    ap.add_argument("--notes", default="")
    ap.add_argument("--mac", help="mac.tar.gz from the Mac build on GitHub")
    ap.add_argument("--mac-only", action="store_true", help="add the Mac files to a version that is out for Windows")
    a = ap.parse_args()
    os.makedirs(a.out, exist_ok=True)
    update_zip = os.path.join(a.out, f"update-v{display_version(a.version)}.zip")
    install_zip = os.path.join(a.out, f"EDOPro-TeamPlay-v{display_version(a.version)}.zip")
    zips, count = [], 0
    if not a.mac_only:
        build_update_zip(update_zip, a.bin, a.run)
        count = build_install_zip(install_zip, a.bin, a.run, a.cardscripts)
        zips = [update_zip, install_zip]
    mac_zips = []
    if a.mac:
        mac_zips = [os.path.join(a.out, f"update-mac-v{display_version(a.version)}.zip"),
                    os.path.join(a.out, f"EDOPro-TeamPlay-v{display_version(a.version)}-mac.zip")]
        build_mac_update_zip(mac_zips[0], a.mac)
        build_install_zip(mac_zips[1], a.bin, a.run, a.cardscripts, a.mac)
    if a.mac_only:
        update_mac_site(a.site, a.version, *mac_zips)
    else:
        update_site(a.site, a.version, update_zip, install_zip, a.notes, *mac_zips)
    for p in zips + mac_zips:
        print(f"{os.path.basename(p)}: {os.path.getsize(p) / 1e6:.1f} MB")
    print(f"install zip files: {count}")


if __name__ == "__main__":
    main()
