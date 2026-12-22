#!/usr/bin/env python3
"""
Prepares the online app catalogue for the launcher's Store: copies every built app that
is not a developer app (PAPP_MF_HIDDEN), from build/apps and build/education (the education apps,
edu.*, built by apps/education/build.py; they go to the Education folder), its icon and the folder icons, and writes
apps.json next to them. --publish uploads them to the "apps" release on GitHub.

    python apps/build_all.py                       # build the apps first
    python tools/make_apps_release.py [--out build/apps_release] [--publish]
    python tools/make_apps_release.py --keep-apps --publish   # CI: community/store.json/gamepads/gamenames only
    python tools/make_apps_release.py --keep-apps --data --publish   # the same + the data packs rebuilt from SDcard/

.github/workflows/store.yml runs the --keep-apps form on every push to main that changes community/,
apps/store.json, SDcard/config/gamepads.txt or SDcard/roms/neogeo/gamenames.txt, so a merged community PR reaches the Store by itself.
A new version of one of the project's own apps still needs the full form from a PC that built it.

The "apps" release is a pre-release, so it never becomes releases/latest (where the
launcher looks for its own update); its files are replaced in place on each publish.
An app's version is its manifest's (the app's version.txt); the launcher offers an
update when the catalogue's is newer than the installed one.

apps.json:
  {"format": 1,
   "folders": {"Emulators": {"icon": url}, ...},
   "apps": [{"id", "name", "version", "folder", "dir", "file", "url", "size", "sha256", "icon",
             "category", "description"}],
   "gamepads": {"url", "size", "sha256"},
   "gamenames": {"url", "size", "sha256"},
   "codecs": {"h264": {"url", "size", "sha256", "version"}},
   "community": [{the app fields, plus "author", "license", "source"}],
   "data": [{"id", "name", "version", "app", "folder", "check", "url", "size", "sha256", "unpacked",
             "description"}]}
category and description: the Store's (launcher 0.26+), from apps/store.json for the project's
apps and from app.json for community ones (category optional there). category is emulators,
games, tools, productivity or education.
folder: where a new install goes (/sd/apps/<folder>/<dir>/<file>; "" = the main page).
An installed app is updated where it is, wherever the user moved it.
gamepads: the controller mapping database, SDcard/config/gamepads.txt; the launcher
replaces /sd/config/gamepads.txt with it when the Store reads the catalogue.
gamenames: the Neo Geo game names, SDcard/roms/neogeo/gamenames.txt; the launcher (0.35.2+)
replaces /sd/roms/neogeo/gamenames.txt with it, on cards that have that folder.
codecs: the CODC modules (build/codecs/<name>/<name>.papp, built by apps/codecs/<name>/build.py), uploaded
as codec_<name>.papp. An app with "needs": ["h264"] (apps/store.json, or a community app.json) gets them
installed with it in /sd/launcher/codecs (launcher 0.37.1+); reading the catalogue updates copies already there.
community: the apps under community/ (shared without source, checked by tools/community.py).
Their files are uploaded as c_<dir>.papp and c_<dir>.png, or the
app's own url is used. Launchers before 0.25 ignore this list. A community app goes into its category's
folder (Games, Emulators, Education, Tools: CATEGORY_FOLDER), else into "Community".
data: free game data packs (DATA below, from SDcard/), uploaded as data_<name>.zip: the launcher (0.50+) unpacks
one into <volume>/<folder> (files already there are kept) and counts it installed when <folder>/<check> exists.
The zips are made the same way every time (sorted, fixed dates), so an unchanged pack keeps its checksum.
Older launchers ignore this list. --keep-apps keeps the published packs (--data: rebuilds them).

apps.json is written without spaces: launchers 0.23 - 0.41.0 read at most 64 KB of it (the indented form
reached 65,492 bytes with 91 apps). A publish over 64 KB is refused.
"""
import argparse
import hashlib
import json
import os
import shutil
import struct
import subprocess
import sys
import urllib.request
import zipfile

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
REPO = "giltal/ESP32_P4_Launcher"
TAG = "apps"
BASE = f"https://github.com/{REPO}/releases/download/{TAG}/"
ICONS = os.path.join(ROOT, "apps", "common", "icons")
GAMEPADS = os.path.join(ROOT, "SDcard", "config", "gamepads.txt")
GAMENAMES = os.path.join(ROOT, "SDcard", "roms", "neogeo", "gamenames.txt")
PADS = os.path.join(ROOT, "SDcard", "config", "pads")   # controller pictures (tools/make_pad_pictures.py)
STORE = os.path.join(ROOT, "apps", "store.json")
CATEGORIES = ("emulators", "games", "tools", "productivity", "education")
FOLDERS = {"emu.": "Emulators", "game.": "Games", "edu.": "Education",
           "tool.files": "Tools"}   # app id prefixes and exact ids; others: main page
FOLDER_ICONS = {"Emulators": "folder_emulators.png", "Games": "folder_games.png",
                "Community": "folder_community.png", "Education": "folder_education.png",
                "Tools": "folder_tools.png"}
COMMUNITY_FOLDER = "Community"
# A community app installs into the folder of its category, like the project's apps of that kind;
# no category (or a directory name taken there) = the Community folder
CATEGORY_FOLDER = {"games": "Games", "emulators": "Emulators", "education": "Education", "tools": "Tools"}
PAPP_MAGIC = 0x32504150          # "PAP2"
MANIFEST_MAGIC = 0x464E414D      # "MANF"
MF_HIDDEN = 1 << 1
CODECS = ("h264",)               # build/codecs/<name>/<name>.papp; the test modules (dummy) stay out
# Free game data: shareware / freeware that may be shared (SDcard/.gitignore). src = a folder in SDcard/,
# packed with its files relative to it; folder = where it goes on the card; bump version when the files change
DATA = [
    dict(id="data.doom1", name="Doom shareware episode", version="1.0.0", app="game.doom", src="roms/doom",
         folder="roms/doom", files=["doom1.wad"], check="doom1.wad",
         description="Knee-Deep in the Dead, the free first episode of Doom (doom1.wad)."),
    dict(id="data.quake1", name="Quake shareware episode", version="1.0.0", app="game.quake", src="roms/quake",
         folder="roms/quake", files=["id1/pak0.pak"], check="id1/pak0.pak",
         description="Dimension of the Doomed, the free first episode of Quake (id1/pak0.pak)."),
    dict(id="data.tyrian21", name="Tyrian 2.1 game data", version="1.0.0", app="game.opentyrian", src="Tyrian",
         folder="tyrian", files=None, check="data/tyrian1.lvl",
         description="Tyrian 2.1, released as freeware by its authors: the game OpenTyrian plays."),
    dict(id="data.gngeo", name="Neo Geo emulator data", version="1.0.0", app="emu.neogeo", src="roms/neogeo",
         folder="roms/neogeo", files=["gngeo_data.zip"], check="gngeo_data.zip",
         description="gngeo_data.zip, which the Neo Geo emulator needs. The neogeo.zip BIOS is still your own."),
]
SDCARD = os.path.join(ROOT, "SDcard")
OLD_LAUNCHER_MAX = 64 * 1024    # CATALOGUE_MAX of launchers 0.23 - 0.41.0

# What the catalogue is made of besides the built apps: these must match origin/main when publishing
SYNCED = ["community", "apps/store.json", "SDcard/config/gamepads.txt", "SDcard/roms/neogeo/gamenames.txt",
          "SDcard/config/pads", "SDcard/roms/doom", "SDcard/roms/quake", "SDcard/Tyrian", "SDcard/roms/neogeo"]


def check_git_sync():
    """--publish only from what is on GitHub: community apps, descriptions and the gamepad list
    as merged on origin/main, nothing uncommitted. Another checkout's publish isn't undone this way."""
    git = lambda *a: subprocess.run(["git", "-C", ROOT, *a], capture_output=True, text=True)
    if git("fetch", "-q", "origin", "main").returncode != 0:
        raise SystemExit("git fetch origin main failed: can't check the catalogue is in sync")
    problems = []
    dirty = git("status", "--porcelain", "--", *SYNCED).stdout.strip()
    if dirty:
        problems.append("not committed:\n" + dirty)
    diff = git("diff", "--name-status", "origin/main", "--", *SYNCED).stdout.strip()
    if diff:
        problems.append("differs from origin/main (pull, or merge your branch first):\n" + diff)
    return problems


def check_live(catalogue, withdrawn=()):
    """Nothing in the published catalogue may disappear (except the withdrawn ids: "store": false in
    apps/store.json) or go back to an older version."""
    try:
        with urllib.request.urlopen(BASE + "apps.json", timeout=30) as r:
            live = json.load(r)
    except Exception as e:                          # first publish, or offline
        print(f"note: could not read the published catalogue ({e})")
        return []
    ver = lambda v: tuple(int(x) for x in (v.split(".") + ["0", "0"])[:3] if x.isdigit())
    problems = []
    for key in ("apps", "community", "codecs", "data"):
        as_list = lambda c: [dict(id=k, **v) for k, v in c.items()] if key == "codecs" else c
        mine = {a["id"]: a["version"] for a in as_list(catalogue.get(key, {} if key == "codecs" else []))}
        for a in as_list(live.get(key, {} if key == "codecs" else [])):
            if a["id"] not in mine and a["id"] in withdrawn:
                print(f"note: {a['id']} leaves the Store (\"store\": false in apps/store.json)")
            elif a["id"] not in mine:
                problems.append(f"{a['id']} {a['version']} is published but would be removed")
            elif ver(mine[a["id"]]) < ver(a["version"]):
                problems.append(f"{a['id']} would go back from {a['version']} to {mine[a['id']]} "
                                f"(rebuild it: python apps/build_all.py)")
    return problems


def make_data_zip(d, out):
    """The pack's zip at out (same bytes every time: sorted, fixed dates); returns its unpacked size."""
    src = os.path.join(SDCARD, d["src"])
    names = d["files"]
    if names is None:                               # the whole folder
        names = sorted(os.path.relpath(os.path.join(dp, f), src).replace(os.sep, "/")
                       for dp, _, fs in os.walk(src) for f in fs if f != ".gitkeep")
    total = 0
    with zipfile.ZipFile(out, "w") as z:
        for n in names:
            path = os.path.join(src, n)
            info = zipfile.ZipInfo(n, date_time=(2026, 1, 1, 0, 0, 0))
            info.external_attr = 0o644 << 16
            # already compressed: stored
            info.compress_type = zipfile.ZIP_STORED if n.endswith(".zip") else zipfile.ZIP_DEFLATED
            data = open(path, "rb").read()
            z.writestr(info, data, compresslevel=9)
            total += len(data)
    if d["check"] not in names:
        raise SystemExit(f"{d['id']}: its check file {d['check']} is not in the pack")
    return total


def manifest(path):
    """id, name, version, flags of a .papp, or None."""
    data = open(path, "rb").read()
    magic, = struct.unpack_from("<I", data, 0)
    header_size, = struct.unpack_from("<H", data, 6)
    manifest_off, = struct.unpack_from("<I", data, 32)
    if magic != PAPP_MAGIC or not manifest_off:
        return None
    m = data[header_size + manifest_off:header_size + manifest_off + 96]
    if struct.unpack_from("<I", m, 0)[0] != MANIFEST_MAGIC:
        return None
    cstr = lambda b: b.split(b"\0")[0].decode("utf-8", "replace")
    return dict(id=cstr(m[8:40]), name=cstr(m[40:72]), version=cstr(m[72:88]),
                flags=struct.unpack_from("<I", m, 92)[0])


def sha256(path):
    return hashlib.sha256(open(path, "rb").read()).hexdigest()


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--out", default=os.path.join(ROOT, "build", "apps_release"))
    ap.add_argument("--publish", action="store_true", help=f"upload to the '{TAG}' release with gh")
    ap.add_argument("--force", action="store_true", help="publish even if not in sync with origin/main "
                    "or the published catalogue")
    ap.add_argument("--base", default=BASE, help="where the files will be (to test from another server, "
                    "named in /sd/update/apps_url.txt on the card)")
    ap.add_argument("--keep-apps", action="store_true", help="take the project's apps from the published "
                    "catalogue instead of build/apps (nothing built, their files not uploaded again); "
                    "community apps, store.json descriptions, gamepads.txt and gamenames.txt are refreshed. For CI")
    ap.add_argument("--data", action="store_true", help="with --keep-apps: build the data packs from SDcard/ "
                    "instead of keeping the published ones")
    args = ap.parse_args()
    base = args.base if args.base.endswith("/") else args.base + "/"
    os.makedirs(args.out, exist_ok=True)
    for old in os.listdir(args.out):                # emptied, not removed: a test server may serve it
        if os.path.isfile(os.path.join(args.out, old)):
            os.remove(os.path.join(args.out, old))

    store = json.load(open(STORE, encoding="utf-8"))
    apps, files, folders = [], [], {}

    def store_info(app_id):
        info = store.get(app_id)
        if not info or info.get("category") not in CATEGORIES or not info.get("description"):
            raise SystemExit(f"{app_id}: add its category and description to apps/store.json")
        if len(info["description"]) > 120:
            raise SystemExit(f"{app_id}: description in apps/store.json is longer than 120 characters")
        return info

    def needs_of(app_id, info):
        needs = info.get("needs", [])
        if not isinstance(needs, list) or any(n not in codecs for n in needs):
            if args.keep_apps and isinstance(needs, list):  # CI: a codec not published yet comes with the next full publish
                print(f"note: {app_id} needs {needs}, published codecs are {sorted(codecs)}: left out")
                return [n for n in needs if n in codecs]
            raise SystemExit(f"{app_id}: needs {needs}, the codecs are {sorted(codecs)} "
                             "(build one with apps/codecs/<name>/build.py)")
        return needs

    codecs = {}
    if args.keep_apps:
        if base != BASE:
            raise SystemExit("--keep-apps keeps the published files: it can't be used with --base")
        with urllib.request.urlopen(BASE + "apps.json", timeout=30) as r:
            live = json.load(r)
        folders = {k: v for k, v in live.get("folders", {}).items() if k != COMMUNITY_FOLDER}
        codecs = live.get("codecs", {})
        for entry in live.get("apps", []):
            if store.get(entry["id"], {}).get("store") is False:
                continue                            # taken out of the Store
            info = store_info(entry["id"])
            entry["category"], entry["description"] = info["category"], info["description"]
            entry.pop("needs", None)
            if needs_of(entry["id"], info):
                entry["needs"] = needs_of(entry["id"], info)
            apps.append(entry)
            print(f"{entry['name']:16s} {entry['version']:8s} {entry['folder'] or '(main page)'} (as published)")
    else:
        for name in CODECS:
            papp = os.path.join(ROOT, "build", "codecs", name, name + ".papp")
            if not os.path.isfile(papp):
                print(f"note: no codec {name} (python apps/codecs/{name}/build.py)")
                continue
            m = dict(version=open(os.path.join(ROOT, "apps", "codecs", name, "version.txt")).read().strip())
            asset = f"codec_{name}.papp"
            shutil.copyfile(papp, os.path.join(args.out, asset))
            files.append(asset)
            codecs[name] = dict(url=base + asset, size=os.path.getsize(papp), sha256=sha256(papp),
                                version=m["version"])
            print(f"codec {name:10s} {m['version']:8s} {os.path.getsize(papp):,} bytes")
    # build/apps (apps/build_all.py) and build/education (apps/education/build.py, which build_all runs too)
    builds = [] if args.keep_apps else [os.path.join(ROOT, "build", d) for d in ("apps", "education")]
    for built, name in [(b, n) for b in builds if os.path.isdir(b) for n in sorted(os.listdir(b))]:
        papp = os.path.join(built, name, name + ".papp")
        if not os.path.isfile(papp):
            continue
        m = manifest(papp)
        if not m:
            print(f"skip {name}: no manifest")
            continue
        if m["flags"] & MF_HIDDEN or store.get(m["id"], {}).get("store") is False:
            continue
        folder = next((f for p, f in FOLDERS.items() if m["id"].startswith(p)), "")
        entry = dict(id=m["id"], name=m["name"], version=m["version"], folder=folder, dir=name,
                     file=name + ".papp", url=base + name + ".papp", size=os.path.getsize(papp),
                     sha256=sha256(papp))
        info = store_info(m["id"])
        entry["category"], entry["description"] = info["category"], info["description"]
        if needs_of(m["id"], info):
            entry["needs"] = needs_of(m["id"], info)
        shutil.copyfile(papp, os.path.join(args.out, name + ".papp"))
        files.append(name + ".papp")
        icon = os.path.join(built, name, "icon.png")
        if os.path.isfile(icon):
            shutil.copyfile(icon, os.path.join(args.out, name + ".png"))
            files.append(name + ".png")
            entry["icon"] = base + name + ".png"
        apps.append(entry)
        if folder and folder not in folders:
            folders[folder] = {}
            fi = FOLDER_ICONS.get(folder)
            if fi and os.path.isfile(os.path.join(ICONS, fi)):
                shutil.copyfile(os.path.join(ICONS, fi), os.path.join(args.out, fi))
                files.append(fi)
                folders[folder]["icon"] = base + fi
        print(f"{m['name']:16s} {m['version']:8s} {folder or '(main page)'}")
    if not apps:
        raise SystemExit("no app built: run python apps/build_all.py")

    def add_folder_icon(folder):
        if folder in folders:
            return
        folders[folder] = {}
        fi = FOLDER_ICONS.get(folder)
        if fi and os.path.isfile(os.path.join(ICONS, fi)):
            shutil.copyfile(os.path.join(ICONS, fi), os.path.join(args.out, fi))
            files.append(fi)
            folders[folder]["icon"] = base + fi

    community = []
    sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
    import community as cm
    for folder in cm.folders():
        app, errors = cm.load(folder)
        if errors:
            raise SystemExit(f"community/{app['dir']}: " + "; ".join(errors) + " (python tools/community.py)")
        if app["id"] in {a["id"] for a in apps}:
            raise SystemExit(f"community/{app['dir']}: id {app['id']} is one of the project's apps")
        meta = app["meta"]
        entry = dict(id=app["id"], name=app["name"], version=app["version"], folder=COMMUNITY_FOLDER,
                     dir=app["dir"], file=app["papp_file"], size=app["size"], sha256=app["sha256"],
                     author=meta["author"].strip(), description=meta["description"].strip(),
                     license=meta["license"].strip())
        if meta.get("source"):
            entry["source"] = meta["source"]
        if meta.get("category"):
            entry["category"] = meta["category"]
        folder_of = CATEGORY_FOLDER.get(meta.get("category", ""))
        if folder_of and not any(a["folder"] == folder_of and a["dir"] == app["dir"] for a in apps):
            entry["folder"] = folder_of
        if needs_of(app["id"], meta):
            entry["needs"] = needs_of(app["id"], meta)
        if app.get("path"):
            asset = f"c_{app['dir']}.papp"
            shutil.copyfile(app["path"], os.path.join(args.out, asset))
            files.append(asset)
            entry["url"] = base + asset
        else:
            entry["url"] = app["url"]
        asset = f"c_{app['dir']}.png"
        shutil.copyfile(os.path.join(folder, "icon.png"), os.path.join(args.out, asset))
        files.append(asset)
        entry["icon"] = base + asset
        community.append(entry)
        add_folder_icon(entry["folder"])
        print(f"{app['name']:16s} {app['version']:8s} community, by {entry['author']}, folder {entry['folder']}")

    data = []
    if args.keep_apps and not args.data:
        data = live.get("data", [])
        for d in data:
            print(f"data {d['id']:16s} {d['version']:8s} (as published)")
    else:
        for d in DATA:
            asset = "data_" + d["id"].split(".", 1)[1] + ".zip"
            out = os.path.join(args.out, asset)
            unpacked = make_data_zip(d, out)
            files.append(asset)
            data.append(dict(id=d["id"], name=d["name"], version=d["version"], app=d["app"], folder=d["folder"],
                             check=d["check"], url=base + asset, size=os.path.getsize(out), sha256=sha256(out),
                             unpacked=unpacked, description=d["description"]))
            print(f"data {d['id']:16s} {d['version']:8s} {os.path.getsize(out):,} bytes, {unpacked:,} unpacked")

    catalogue = dict(format=1, folders=folders, apps=apps)
    if codecs:
        catalogue["codecs"] = codecs
    if community:
        catalogue["community"] = community
    if data:
        catalogue["data"] = data
    if os.path.isfile(GAMEPADS):
        shutil.copyfile(GAMEPADS, os.path.join(args.out, "gamepads.txt"))
        files.append("gamepads.txt")
        catalogue["gamepads"] = dict(url=base + "gamepads.txt", size=os.path.getsize(GAMEPADS),
                                     sha256=sha256(GAMEPADS))
        pads = sum(1 for line in open(GAMEPADS) if line.strip() and not line.lstrip().startswith("#"))
        print(f"gamepads.txt: {pads} controllers")
    if os.path.isfile(GAMENAMES):
        shutil.copyfile(GAMENAMES, os.path.join(args.out, "gamenames.txt"))
        files.append("gamenames.txt")
        catalogue["gamenames"] = dict(url=base + "gamenames.txt", size=os.path.getsize(GAMENAMES),
                                      sha256=sha256(GAMENAMES))
        names = sum(1 for line in open(GAMENAMES, encoding="utf-8") if "=" in line)
        print(f"gamenames.txt: {names} Neo Geo games")
    if os.path.isdir(PADS):
        # Controller pictures: "pads":{"gamepad.png":{url,size,sha256},...}; release assets get a "pad_" prefix.
        # The launcher (0.38+) keeps /sd/config/pads like gamepads.txt
        pads_map = {}
        for name in sorted(os.listdir(PADS)):
            src = os.path.join(PADS, name)
            if not os.path.isfile(src) or not name.endswith((".png", ".txt")):
                continue
            shutil.copyfile(src, os.path.join(args.out, "pad_" + name))
            files.append("pad_" + name)
            pads_map[name] = dict(url=base + "pad_" + name, size=os.path.getsize(src), sha256=sha256(src))
        if pads_map:
            catalogue["pads"] = pads_map
            print(f"pads: {len(pads_map)} picture files")
    with open(os.path.join(args.out, "apps.json"), "w") as f:
        json.dump(catalogue, f, separators=(",", ":"))   # no spaces: see OLD_LAUNCHER_MAX
    files.append("apps.json")
    size = os.path.getsize(os.path.join(args.out, "apps.json"))
    print(f"{len(apps)} apps and {len(community)} community apps in {args.out}, apps.json {size:,} bytes")
    if size > OLD_LAUNCHER_MAX:
        print(f"warning: apps.json is over {OLD_LAUNCHER_MAX:,} bytes: launchers 0.23 - 0.41.0 can't read it")

    paths = [os.path.join(args.out, n) for n in files]
    if not args.publish:
        print(f"\npublish with: python tools/make_apps_release.py --publish")
        return
    problems = check_git_sync() + check_live(catalogue, {k for k, v in store.items() if isinstance(v, dict) and v.get("store") is False})
    if size > OLD_LAUNCHER_MAX:
        problems.append(f"apps.json is {size:,} bytes: launchers 0.23 - 0.41.0 read at most {OLD_LAUNCHER_MAX:,}")
    if problems:
        print("\nnot published, the catalogue is out of sync:\n- " + "\n- ".join(problems))
        if not args.force:
            raise SystemExit("fix the above, or --force to publish anyway")
        print("--force: publishing anyway")
    exists = subprocess.run(["gh", "release", "view", TAG, "-R", REPO], capture_output=True).returncode == 0
    if not exists:
        subprocess.run(["gh", "release", "create", TAG, "-R", REPO, "--prerelease", "--title", "Apps",
                        "--notes", "Apps for the Store on the launcher. Replaced in place on each "
                        "publish; the launcher compares versions."], check=True)
    subprocess.run(["gh", "release", "upload", TAG, "-R", REPO, "--clobber"] + paths, check=True)
    print(f"published {len(apps)} apps to {BASE}apps.json")


if __name__ == "__main__":
    sys.exit(main())
