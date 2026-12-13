"""Build Super LiberTEA - LE (Linux Edition): one HD2 Arsenal mod for Steam build 27243501 (Update 8.0.1) on Linux/Proton.

Two steps, each a subcommand:
  collect  copies every input into out/inputs/ and records it in INPUTS.json: the Arsenal packages as they deploy
           today (their patch files must be the ones in the game's data/ folder) and the LLL folder mods as they are
           installed and staged for 27243501 (DBF-MCM luajit.10, DBF Modular dev.33, Bridge Combat 27243501.5,
           War Journalist Proton b11d0b9, Gadget Kit 0.5.44-released.16).
  build    reads only out/inputs/ and the LLL drop-in inputs (../lll), and writes out/package/ (the Arsenal mod),
           out/Super-LiberTEA-LE-<version>-<build>.zip, the separate downloads beside it (SEPARATE_ZIP: LLL alone, each
           Arsenal part, each LLL folder mod), out/SHA256SUMS.txt over all of them, and RECEIPT.json.
The boot patch is LLL R38-27243501-luajit.1's drop-in boot patch (../lll/build_lll_boot.py, reproduced here byte for
byte before anything is added: same install block, prologue and LLL source) with mods_install.lua rendered after LLL's
own install block: at boot it writes the LLL folder mods into LOCALAPPDATA/LLL/Helldivers2/Mods. Gadget Kit LE =
Gadget Kit 0.5.44-released.16 with gadget-kit-le/ over it (Unlocks, Spawner and First Person pages, and the kit's code
warm-up; the Unlocks page since 1.1.1).
Built on the 1.1.x line (game build 26926980: the published 1.1.0 and 1.1.1; 1.1.2 is the 27243501 build of 1.1.1).
Not in 1.1.x for want of a port (NOT_PORTED): Diver's Best Friend (ASS) R46 LE, so there is no DBF choice (DBF Modular is the DBF; an R46 LE this
package wrote moves to Backups), and HudPlusPlus.
Zip bytes depend on zlib: use /usr/bin/python3 (3.14, zlib-ng), as LLL R38.
  /usr/bin/python3 -I build_package.py collect
  /usr/bin/python3 -I build_package.py build
"""
import argparse, hashlib, json, re, shutil, subprocess, sys, uuid, zipfile, zlib
from pathlib import Path

HERE = Path(__file__).resolve().parent
BUILDS = HERE.parent                      # builds/27243501 of ~/Projects/Linux HD2 Mods
LLL_DIR = BUILDS / "lll"
sys.path.insert(0, str(LLL_DIR))
import build_lll_boot as L  # noqa: E402

NAME = "Super LiberTEA - LE (Linux Edition)"
VERSION = "1.1.3"
GAME_BUILD = "27243501"
UPDATE = "Update 8.0.1"
LLL_RELEASE = "R38-27243501-luajit.1"
REPO = "https://github.com/HWG90/Super-LiberTEA-LE"
GUID = str(uuid.uuid5(uuid.NAMESPACE_URL, REPO))
# Shown in every Arsenal manifest this build writes (STAMP_LINE): the repo branch it is released from, the game build,
# the patch number of VERSION and when this release was made. CREATED is set per release, so builds stay reproducible.
BRANCH = "main"
CREATED = "2026-12-13 18:00"
STAMP = tuple(int(n) for n in re.split(r"[- :]", CREATED)) + (0,)
STAMP_LINE = "Super LiberTEA - LE %s · branch %s · build %s · patch %s · created %s" % (VERSION, BRANCH, GAME_BUILD, VERSION.rsplit(".", 1)[1], CREATED)
ARCHIVE = "9ba626afa44a3aa3.patch_0"
OUT = HERE / "out"
INPUTS = OUT / "inputs"
ARSENAL = Path.home() / ".config/hd2arsenal/mods"
GAME_DATA = Path("/home/goose/.local/share/Steam/steamapps/common/Helldivers 2/data")
PREFIX = Path("/home/goose/.local/share/Steam/steamapps/compatdata/553850/pfx/drive_c/users/steamuser/AppData/Local/LLL/Helldivers2")
STAGES = BUILDS / "mods"
LLL_PACKAGE = ARSENAL / "LLL-R38-LuaJIT-27243501"
# The LuaJIT runtime R38-27243501-luajit.1 embeds (its RECEIPT-DROPIN.json names this file and its hash).
RUNTIME_DLL = BUILDS / "runtime" / "out" / "cand" / "hd2_lua_environment.dll"
# The Megapack's 25 mods carry one licence (Zero-Clause BSD, CowboyBingus); LLL's conversions keep a copy per mod.
MEGAPACK_LICENSE = Path("/home/goose/Worktrees/linux-hd2/lll-r38-luajit2/bingus-conversions/BetterStratagemBounce/LICENSE")
WJ_BUILD = STAGES / "wj-proton" / "20261213.1834-b11d0b9"

LLL_NEEDS = "Live Lua Loader R38 (LuaJIT): the Live-Lua-Loader-R38-LuaJIT download of this release, or the full package."
# Arsenal packages, in the LuaJIT Proton profile's order. Their options go into the one manifest under a prefix.
PARTS = [
    dict(key="wj-assets", source="War-Journalist-1.2.0-Assets_AR297988", folder="War Journalist Assets",
         title="War Journalist assets 1.2.0", docs=["ASSET-MANIFEST.json", "INSTALL.txt"],
         zip="War-Journalist-Assets", needs="Nothing; War Journalist (Proton) uses them (the War-Journalist-Proton download)."),
    dict(key="diverkit", source="DiverKit-8.14.31-LuaJIT-27243501-r16", folder="DiverKit",
         title="DiverKit 8.14.31 r16", docs=["README-UPDATE.txt", "CHANGELOG-8.14.31.txt", "PORT-VALIDATION.json"], zip="DiverKit", needs=LLL_NEEDS),
    dict(key="sgd", source="Smarter-Guard-Dogs-5.2.0-LuaJIT-26926980", folder="Smarter Guard Dogs",
         title="Guard Dogs", docs=["PORT-VALIDATION.json", "thumbnail.png"], zip="Smarter-Guard-Dogs", needs=LLL_NEEDS),
    dict(key="megapack", source="Vanilla-Plus-Megapack-v42-LuaJIT-selfheal.1", folder="Vanilla Plus Megapack",
         title="Megapack", docs=["VanillaPlusMegapack-README.txt", "VanillaPlusMegapack-manifest.json", "thumbnail.png"],
         zip="Vanilla-Plus-Megapack", needs=LLL_NEEDS),
    dict(key="transmog", source="HD2-Transmog-Foundation-LuaJIT-26926980-heal.1", folder="Transmog",
         title="Transmog", docs=["README.md", "README.ru.md", "README.txt", "THIRD-PARTY-LICENSES.txt", "PORT-VALIDATION.json", "mod-icon.png"],
         zip="Transmog", needs=LLL_NEEDS),
]
# Arsenal mods released only as separate downloads beside the full package ("sha256" pins files to a build receipt).
# 1.0.6 carried HudPlusPlus Modular r1 for 26568081 here; it has no 26926980 build (NOT_PORTED), so 1.1.0 ships none.
EXTRA_PARTS = []
# Items of 1.0.6 (26568081) this release leaves out for want of a 26926980 port: no worktree, branch or stage for
# 26926980 exists for either (checked 2026-12-09). RECEIPT.json and INPUTS.json carry it; make_repo leaves their
# sources as the repository has them.
NOT_PORTED = {"divers_best_friend": "Diver's Best Friend (ASS) R46 LE, 1.0.6's second DBF choice (R46-luajit.2-26568081-le.1)",
              "hud-plus": "HudPlusPlus Modular r1 (LuaJIT 26568081), a separate download of 1.0.6"}
# Patch files and the Lua copies Arsenal scans; backups such as *.before-dbf-save stay out.
GAME_FILE = re.compile(r"^[0-9a-f]{16}\.(patch_\d+(\.gpu_resources|\.stream)?|lua)$")

# The Gadget Kit build Gadget Kit LE is cut from (the installed folder's manifest version).
GADGET_KIT = "0.5.44-released.16-cffi-27243501"
# Gadget Kit LE builds of it: le.1 (1.1.0, Spawner and First Person), le.2 (1.1.1, with the Unlocks page).
LE_SUFFIX = "-le.2"
# LLL folder mods, written at boot. "source" is where collect copies from; every one is byte-identical to the folder
# installed in the live LLL Mods today (collect records same_as_installed). "git": (repo, commit) the folder is
# checked against (clean, at that commit); "origin": the commit a stage was built from, recorded only.
FOLDER_MODS = [
    dict(id="dbf_mcm", title="Mod Configuration Menu (DBF-MCM)", version="0.1.74-luajit.10",
         source=Path("/home/goose/Worktrees/linux-hd2/dbf-mcm-26926980/luajit-ports/dbf_mcm"),
         git=("/home/goose/Worktrees/linux-hd2/dbf-mcm-26926980", "c29ba236"), zip="DBF-MCM", needs=LLL_NEEDS),
    dict(id="dbf_modular", title="DBF Modular", version="0.1.0-dev.33-27243501", luajit_only=True,
         source=STAGES / "dbf-modular/stage/dbf_modular",
         origin=("/home/goose/Worktrees/linux-hd2/dbf-modular-26926980", "4596080", "indev/dbf-modular-27243501"),
         zip="DBF-Modular", needs="Live Lua Loader R38 (LuaJIT): the Live-Lua-Loader-R38-LuaJIT download of this release, or the full package; "
         "DBF-MCM and Mod Bindings Menu (in the Vanilla-Plus-Megapack download). Run one DBF: set [\"divers_best_friend\"] = false "
         "in LLL.cfg if Diver's Best Friend is installed."),
    dict(id="goose_bridge_combat", title="Goose Bridge Combat", version="0.1.17-experimental-27243501.7",
         source=STAGES / "bridge-combat/stage/goose_bridge_combat",
         origin=("/home/goose/Worktrees/linux-hd2/bridge-combat-27243501", "02366006", "indev/bridge-combat-27243501"),
         zip="Bridge-Combat", needs=LLL_NEEDS + " DBF-MCM is optional (its settings page)."),
    dict(id="dbf_freecam", title="War Journalist (Proton)", version="1.4.0-proton",
         source=WJ_BUILD / "stage/dbf_freecam", build="20261213.1834-b11d0b9",
         origin=("/home/goose/Worktrees/linux-hd2/wj-proton-26926980", "b11d0b9", "indev/wj-proton-no-pin (HWG90/DBF_PhotoMode, WJ-Proton line)"),
         zip="War-Journalist-Proton", needs="Live Lua Loader R38 (LuaJIT): the Live-Lua-Loader-R38-LuaJIT download of this release, or the full package; the War-Journalist-Assets download."),
    dict(id="goose_temporary_unlocks", title="Goose Gadget Kit LE", version=GADGET_KIT + LE_SUFFIX,
         source=STAGES / "gadget-kit/stage-released.16/goose_temporary_unlocks", base_version=GADGET_KIT,
         origin=("/home/goose/Worktrees/goose-gadgets/gadget-kit-27243501", "a3e3d76", "indev/gadget-kit-27243501"),
         zip="Gadget-Kit-LE", needs=LLL_NEEDS[:-1] + "; DBF-MCM (its pages are in the Mod Configuration Menu)."),
]
# LLL folder mods an earlier release of this package wrote and 1.1.0 no longer ships: Diver's Best Friend R46 LE (the
# other DBF choice of 1.0.4 and 1.0.6; no 26926980 port) and Nova Weapon FOV (the Nova needs no FOV change any more).
# (id, conflict, reason). When this package wrote the folder (its receipt names the manifest on disk) it moves to
# Backups/<id>-superlibertea-<time> and the log gives the reason; one installed another way is left alone, and
# reported with conflict when it clashes with a mod of this release (a second DBF).
RETIRED = [("divers_best_friend", "another DBF provider is installed; set one to false in LLL.cfg",
            "no build for game build %s yet; DBF Modular is installed in its place" % GAME_BUILD),
           ("goose_nova_weapon_fov", None, "no longer needed; the Nova needs no FOV change any more")]
# LuaJIT switches (Native/luajit-boot.enable) an earlier release of this package left that LLL R38-26926980-luajit.1's
# own install block does not move (it moves only the 26568081 runtime's name). 1.0.4 (game build 26251122) left its
# runtime's name, which refuses every later build; LLL R38-26568081-luajit.1 (1.0.5, 1.0.6) moved it, so a player
# coming straight from 1.0.4 would stay on Lua 5.1 without this. The mods block names this release's runtime instead
# when the switch names exactly one of these (never "off" or a name set by hand): (release, runtime file).
# Since 1.1.2 none: LLL R38-27243501-luajit.1's own block moves every earlier release's runtime name (26251122,
# 26568081 and 26926980), so the mods block has no switch of its own to move.
STALE_SWITCH = []
# DBF Modular: its native Heat Limiter stays out of the HUD package (the dev.31 stage already has none); the shipped
# CREDITS.md leaves out one sentence (the user's choice, 2026-11-09).
MODULAR_DROPPED = []
MODULAR_CREDITS = (b"The Original DBF MIT notice is retained in `LICENSE`. It does not relicense third-party reference\n"
                   b"material or separately installed shared frameworks. ")
# Separate downloads beside the full package: each Arsenal part as its own Arsenal mod, LLL alone (luajit.1's files),
# and each LLL folder mod as a folder to extract into LLL's Mods folder. One boot patch is live at a time, so the
# folder mods cannot be Arsenal mods of their own.
SEPARATE_ZIP = "Super-LiberTEA-LE-%s-%s-%s.zip"
SEPARATE_NOTE = "SUPER-LIBERTEA-LE.txt"
ARSENAL_STEPS = ("1. Close the game. Import this zip in HD2 Arsenal.\n"
                 "2. Keep Live Lua Loader last in the load order (with first-mod priority on, first), then Purge / Deploy.")
FOLDER_STEPS = ("1. Close the game. Extract the {id} folder of this zip into %LOCALAPPDATA%\\LLL\\Helldivers2\\Mods inside the\n"
                "   game's Proton prefix (steamapps/compatdata/553850/pfx/drive_c/users/steamuser/AppData/Local/LLL/Helldivers2/Mods),\n"
                "   so that Mods\\{id}\\manifest.json exists. Start the game once with LLL first if that folder does not exist yet.\n"
                "2. Start the game. To turn it off, set [\"{id}\"] = false inside the \"enabled\" table of LLL\\Helldivers2\\LLL.cfg.")
# Gadget Kit LE: the kit without its Gameplay page. Since le.2 (1.1.1) LE has the Unlocks page and everything it runs:
# the catalogue preflight (backend:capture), the controller and core.lua, the Armory weapon registration
# (armory_weapons.lua with loadout_catalogue/loadout_parts; released.10 treats the LAS-22 Shear as a released weapon,
# so it adds nothing for it, and adds nothing at all on 8.0.0 until its records are checked: M.unchecked), remembered
# equipment (equipment.lua, equipment_backend.lua: the Unlocks page's "remembered and restored" line) and memory.lua.
# Gameplay modules that stay: freezes.lua, because controller.lua creates it (Controller.new requires it; with no
# Gameplay page it is never set and its update returns before any read), and extraction.lua / passive_ai.lua, which
# freezes.lua names (loaded only when Instant Extraction or Passive AI is on, which LE cannot turn on), so the
# declared-module rule needs them shipped. Dropped: Complete all objectives and Rapid Vent, which nothing else loads.
# Every native DLL of released.10 is loaded by First Person or memory.lua, so none is dropped.
LE_DROPPED = ["src/objectives.lua", "src/rapid_vent.lua"]
# What the Unlocks page runs: LE must ship these byte for byte as the kit has them.
LE_UNLOCKS = ["src/core.lua", "src/controller.lua", "src/freezes.lua", "src/backend.lua", "src/memory.lua", "src/armory_weapons.lua",
              "src/loadout_catalogue.lua", "src/loadout_parts.lua", "src/equipment.lua", "src/equipment_backend.lua"]
# The kit's source repo at 0.5.44-released.10 (06405d5): its tests of the Unlocks page's modules run on LE's stage.
KIT_TESTS = Path("/home/goose/Worktrees/goose-gadgets/gadget-kit-27243501/Goose Gadget Kit/tests")
KIT_UNLOCK_TESTS = [("lua5.1", "unlock_persistence.lua"), ("luajit", "unlock_guest_session.lua"), ("luajit", "armory_weapons.lua"),
                    ("luajit", "catalogue_backend.lua"), ("luajit", "equipment.lua"), ("luajit", "equipment_startup.lua"),
                    ("luajit", "freezes.lua"), ("luajit", "memory.lua")]
# The LAS-22 Shear (released in 8.0.0): not a candidate and no parts of the kit's own (released.10 as it is).
SHEAR = (2112173638, "7e3145a5baa4b948")
# A module path in a mod's Lua. Mods load modules through mod.require, Host.require or helpers of their own (Gadget
# Kit's first-person runtime has a local module()), so every quoted path counts; LLL refuses one the manifest omits.
MODULE_PATH = re.compile(r"['\"]((?:src|config)/[^'\"]+\.lua)['\"]")
# The Megapack's bundle file 79e4f54aa542ec98 (in each option, as a Lua copy and inside the patch) carries the CFFI
# port's private adapter, whose helper-DLL folder was written in as the development package's Arsenal folder on the
# porting machine. The bundle code only calls PORT51.kind, so the DLL is never loaded: since 1.0.1 the folder is
# dropped and the line padded to its old length, so every resource in the patch keeps its offset and size.
MEGAPACK_DIR = b'local mod={dir="/home/goose/.config/hd2arsenal/mods/Vanilla-Plus-Megapack-v42-CFFI-Development"}'
MEGAPACK_NO_DIR = b"local mod={} -- no helper DLL folder: this bundle file never loads it"
# What may not ship in a runtime file: a path into someone's Arsenal folder or a mod loaded from a drive path.
MACHINE_PATHS = (b"hd2arsenal", b"/.config/", b"io.open('Z:", b'io.open("Z:')


def sha(b):
    return hashlib.sha256(b).hexdigest()


def tree(root, keep=lambda rel: True):
    return {p.relative_to(root).as_posix(): p.read_bytes() for p in sorted(root.rglob("*")) if p.is_file() and keep(p.relative_to(root).as_posix())}


def write_tree(root, files):
    if root.exists():
        assert root.resolve().is_relative_to(OUT.resolve()), root
        shutil.rmtree(root)
    for name, data in files.items():
        (root / name).parent.mkdir(parents=True, exist_ok=True)
        (root / name).write_bytes(data)


def deployed_patches():
    return {sha(p.read_bytes()) for p in GAME_DATA.iterdir() if re.match(r"^[0-9a-f]{16}\.patch_\d+$", p.name)}


def git(repo, *args):
    return subprocess.run(["git", "-C", str(repo), *args], capture_output=True, text=True, check=True).stdout.strip()


def collect(args):
    record = {"purpose": "Inputs of %s %s, as collected; build reads only these copies" % (NAME, VERSION), "parts": {}, "mods": {},
              "not_ported": NOT_PORTED}
    live = deployed_patches()
    for part in PARTS + EXTRA_PARTS:
        src = ARSENAL / part["source"]
        manifest = json.loads((src / "manifest.json").read_text())
        options = manifest.get("Options") or []
        # A manifest without options deploys the mod's root folder.
        folders = set() if options else {""}
        for option in options:
            for entry in [option] + (option.get("SubOptions") or []):
                folders.update(entry.get("Include") or [])
        images = {o.get("Image") for o in options if o.get("Image")} | {s.get("Image") for o in options for s in o.get("SubOptions") or [] if s.get("Image")}
        def keep(rel):
            top = rel.rsplit("/", 1)[0] if "/" in rel else ""
            return rel == "manifest.json" or rel in part["docs"] or rel in images or (top in folders and GAME_FILE.match(rel.rsplit("/", 1)[-1]) is not None)
        files = tree(src, keep)
        patches = {n: sha(d) for n, d in files.items() if re.search(r"\.patch_\d+$", n)}
        for name, digest in part.get("sha256", {}).items():
            assert sha(files[name]) == digest, "%s: %s is not the receipt's build" % (part["key"], name)
        # What runs live today: every patch of an option the profile deploys is in the game's data/ folder.
        unseen = sorted(n for n, h in patches.items() if h not in live)
        write_tree(INPUTS / part["key"], files)
        record["parts"][part["key"]] = {"source": str(src), "name": manifest["Name"], "guid": manifest["Guid"], "files": len(files),
                                        "patches": patches, "patches_not_deployed_now": unseen}
    for mod in FOLDER_MODS:
        src = mod["source"]
        files = tree(src)
        manifest = json.loads(files["manifest.json"])
        assert manifest["id"] == mod["id"] and manifest["version"] == mod.get("base_version", mod["version"]), (mod["id"], manifest["version"])
        entry = {"source": str(src), "version": manifest["version"], "files": {n: sha(d) for n, d in files.items()}}
        if "git" in mod:
            repo, commit = mod["git"]
            head = git(repo, "rev-parse", "HEAD")
            dirty = git(repo, "status", "--porcelain", "--", str(src))
            assert head.startswith(commit) and not dirty, (mod["id"], head, dirty)
            entry["git"] = {"repo": repo, "commit": head}
        if "origin" in mod:
            repo, commit, branch = mod["origin"]
            entry["origin"] = {"repo": repo, "commit": git(repo, "rev-parse", commit), "branch": branch,
                               "head_is_commit": git(repo, "rev-parse", "HEAD").startswith(commit)}
        if mod["id"] == "dbf_freecam":
            receipt = json.loads((WJ_BUILD / "BUILD-RECEIPT.json").read_text())
            provenance = json.loads(files["PROVENANCE.json"])
            assert all(sha(files[n]) == h for n, h in provenance["source_sha256"].items()) and receipt["module_audit"]["passed"]
            assert provenance["build"] == mod["build"] and mod["build"].endswith("-" + mod["origin"][1])
            entry.update(build=provenance["build"], package_sha256=receipt["sha256"])
        installed = PREFIX / "Mods" / mod["id"]
        live = tree(installed) if installed.is_dir() else {}
        entry["same_as_installed"] = live == files
        if mod["id"] == "dbf_freecam" and not entry["same_as_installed"]:
            # The harness-tested copy was built earlier and had fixed files (steam_hud.lua d9a42f6, font.lua b11d0b9)
            # swapped in live; this stage is b11d0b9 built clean. Same code: only the stamp line of main.lua, PROVENANCE.json and FILES-SHA256.txt differ.
            differ = sorted(set(live) ^ set(files) | {n for n in files if n in live and live[n] != files[n]})
            strip = lambda b: b.split(b"\n", 2)[2]
            assert set(differ) <= {"main.lua", "PROVENANCE.json", "FILES-SHA256.txt"} and strip(live["main.lua"]) == strip(files["main.lua"]), differ
            live_build = json.loads(live["PROVENANCE.json"])["build"]
            entry["same_code_as_installed"] = {"installed_build": live_build, "differ_only_in": differ}
        else:
            assert entry["same_as_installed"], "%s: the stage is not what is installed live" % mod["id"]
        write_tree(INPUTS / mod["id"], files)
        record["mods"][mod["id"]] = entry
    (HERE / "INPUTS.json").write_text(json.dumps(record, indent=1) + "\n")
    print(json.dumps({k: {n: v.get("version", v.get("name")) for n, v in record[k].items()} for k in ("parts", "mods")}, indent=1))


def lua_check(root, names, vms):
    """Every Lua file compiles under the mod's VMs: LLL on Proton runs LuaJIT, its fallback the game's Lua 5.1.
    LuaJIT-only mods (0ULL literals) are checked under LuaJIT alone."""
    checker = OUT / "work" / "check.lua"
    checker.parent.mkdir(parents=True, exist_ok=True)
    checker.write_text("for i=1,#arg do local f,e=loadfile(arg[i]) if not f then io.stderr:write(e,'\\n') os.exit(1) end end\n")
    for vm in vms:
        run = subprocess.run([vm, str(checker), *[str(root / n) for n in names]], capture_output=True, text=True)
        assert run.returncode == 0, "%s: %s" % (vm, run.stderr)


def dll_used(name, text):
    stem = name.rsplit("/", 1)[-1][:-4]
    return stem.encode() in text or stem.rsplit("_", 1)[-1].encode() in text


def gadget_le(files):
    """Gadget Kit (GADGET_KIT) with gadget-kit-le/ over it: only what the Unlocks page, the Spawner (with its loadout
    editor), First Person and the code warm-up load. DLLs no Lua of the kit names would be older native builds left beside the
    current ones; they stay out too."""
    text = b"\n".join(d for n, d in files.items() if n.endswith(".lua"))
    stale = [n for n in files if n.endswith(".dll") and not dll_used(n, text)]
    out = {n: d for n, d in files.items() if n not in LE_DROPPED and n not in stale}
    assert len(out) == len(files) - len(set(LE_DROPPED) | set(stale)), "an LE_DROPPED file is missing"
    for name in ("main.lua", "src/mcm.lua"):
        out[name] = (HERE / "gadget-kit-le" / name).read_bytes()
    manifest = json.loads(files["manifest.json"])
    seen, queue = set(), MODULE_PATH.findall(out["main.lua"].decode())
    while queue:
        name = queue.pop()
        if name not in seen and (name in out or name in LE_DROPPED):
            seen.add(name)
            queue += MODULE_PATH.findall(out[name].decode()) if name in out else []
    modules = [m for m in manifest["lll"]["modules"] if m in seen]
    assert set(modules) == seen and not seen & set(LE_DROPPED), sorted(seen ^ set(modules))
    # The code warm-up and its site table are the full kit's (8.0.0 keeps game.dll code pages encrypted until run).
    assert {"src/code_warmup.lua", "src/code_warmup_sites.lua", "src/backend.lua"} <= seen, "Gadget Kit LE lost the code warm-up"
    for name in ("src/code_warmup.lua", "src/code_warmup_sites.lua", "src/backend.lua"):
        assert out[name] == files[name], name
    # The Unlocks page: its modules load and are the kit's own; nothing of the Gameplay page's own modules loads.
    assert set(LE_UNLOCKS) <= seen, "Gadget Kit LE lost an Unlocks module: %s" % sorted(set(LE_UNLOCKS) - seen)
    for name in LE_UNLOCKS:
        assert out[name] == files[name], name
    assert "src/objectives.lua" not in seen and "src/rapid_vent.lua" not in seen
    catalogue = out["src/loadout_catalogue.lua"].decode()
    shear_rows = [line for line in catalogue.splitlines() if str(SHEAR[0]) in line or SHEAR[1] in line]
    assert len(shear_rows) == 1 and "hidden=true" not in shear_rows[0], "the LAS-22 Shear must stay a released weapon: %s" % shear_rows
    assert str(SHEAR[0]).encode() not in out["src/loadout_parts.lua"] and SHEAR[1].encode() not in out["src/loadout_parts.lua"], "no parts of the kit's own for the Shear"
    text = b"\n".join(d for n, d in out.items() if n.endswith(".lua"))
    for name in out:
        if name.endswith(".dll"):
            assert dll_used(name, text), name + " is not used"
    manifest.update(name="Goose Gadget Kit LE", version=GADGET_KIT + LE_SUFFIX,
                    description="Local equipment unlocks, native ADS / True First Person and a support weapon spawner with its loadout "
                                "editor for build %s (%s). The Super LiberTEA - LE build of Goose Gadget Kit %s: no Gameplay page."
                                % (GAME_BUILD, UPDATE, GADGET_KIT.rsplit("-cffi", 1)[0]))
    manifest["lll"]["modules"] = modules
    out["manifest.json"] = (json.dumps(manifest, indent=2) + "\n").encode()
    note = ("> **Gadget Kit LE** (Super LiberTEA - LE): this build has the **Unlocks**, **Spawner** and **First Person** pages. "
            "The **Gameplay** page (holds, Passive AI, Instant Extraction, Rapid Vent, Complete all objectives) is not in this build. "
            "The LAS-22 Shear is a released weapon in 8.0.0: the game's own Armory entry, parts and levels are used and this "
            "build adds nothing for it; sections below about Shear parts or hidden weapons describe earlier game builds.\n\n")
    out["README.md"] = note.encode() + files["README.md"]
    return out


def modular_package(files):
    """DBF Modular as its HUD package ships: without the withheld Heat Limiter DLL (MODULAR_DROPPED) and with
    CREDITS.md less MODULAR_CREDITS."""
    out = {n: d for n, d in files.items() if n not in MODULAR_DROPPED}
    assert len(out) == len(files) - len(MODULAR_DROPPED), "a MODULAR_DROPPED file is missing"
    assert not any("HeatLimiter" in n for n in out), "DBF Modular carries a Heat Limiter DLL"
    assert files["CREDITS.md"].count(MODULAR_CREDITS) == 1, "DBF Modular's CREDITS.md changed"
    out["CREDITS.md"] = files["CREDITS.md"].replace(MODULAR_CREDITS, b"")
    return out


def megapack_portable(files):
    """The Megapack options without the porting machine's folder in the bundle file (MEGAPACK_DIR)."""
    out, changed = dict(files), []
    new = MEGAPACK_NO_DIR.ljust(len(MEGAPACK_DIR))
    assert len(MEGAPACK_NO_DIR) <= len(MEGAPACK_DIR)
    for name, data in files.items():
        if MEGAPACK_DIR in data:
            assert name.startswith("options/") and name.endswith(("/79e4f54aa542ec98.lua", ".patch_0")) and data.count(MEGAPACK_DIR) == 1, name
            out[name] = data.replace(MEGAPACK_DIR, new)
            changed.append(name)
    folders = sorted({n.rsplit("/", 1)[0] for n in changed})
    bundles = sorted({n.rsplit("/", 1)[0] for n in files if n.endswith("/79e4f54aa542ec98.lua")})
    # Each option whose bundle file has the line has it once in its Lua copy and once in its patch (24 of the 25:
    # Match Your Colors' bundle file is another build without it, as in 1.0.x). MACHINE_PATHS checks the rest.
    assert set(folders) <= set(bundles) and len(folders) == 24 and len(changed) == 2 * len(folders), (len(folders), len(bundles), len(changed))
    for folder in folders:
        # The Lua copy Arsenal scans is the patch's resource, byte for byte, before and after.
        lua, patch = folder + "/79e4f54aa542ec98.lua", folder + "/" + ARCHIVE
        assert files[lua] in files[patch] and out[lua] in out[patch] and len(out[patch]) == len(files[patch]), folder
    stage = OUT / "stage" / "megapack-bundle"
    write_tree(stage, {n: out[n] for n in changed if n.endswith(".lua")})
    lua_check(stage, [n for n in changed if n.endswith(".lua")], ("lua5.1", "luajit"))
    return out, changed


def render_mods(mods, retire, marker):
    """The mods block: install each mod, then set aside the mods an earlier release wrote and this one dropped."""
    blocks = []
    for mod_id, files in mods.items():
        names = sorted(n for n in files if n != "manifest.json") + ["manifest.json"]
        assert all(n.isascii() and '"' not in n and "\\" not in n for n in names), mod_id
        rows = ",\n".join("     {%s,%s,%d}" % (json.dumps(n), L.literal(files[n]), zlib.adler32(files[n])) for n in names)
        blocks.append("    install(%s,{\n%s,\n    })" % (json.dumps(mod_id), rows))
    blocks += ["    retire(%s,%s,%s)" % (json.dumps(mod_id), json.dumps(conflict) if conflict else "nil", json.dumps(reason))
               for mod_id, conflict, reason in retire]
    stale = "".join("   [%s]=%s,\n" % (json.dumps(name + "\n"), json.dumps(release)) for release, name in STALE_SWITCH)
    template = (HERE / "mods_install.lua").read_text()
    out = template.replace("@MODS@", "\n".join(blocks)).replace("@VERSION@", VERSION).replace("@STALE@\n", stale).replace("@RUNTIME@", marker)
    assert "@" not in out.replace("@native", ""), "unrendered placeholder"
    return out.encode()


def lll_dropin():
    """LLL R38-26926980-luajit.1's drop-in boot patch, rebuilt from its inputs with ../lll/build_lll_boot.py into
    out/work/lll (nothing in ../lll is written) and checked byte for byte against its receipt, the Arsenal package
    and the game's data folder. Returns what the pack's boot patch is composed from."""
    dropin = json.loads((LLL_DIR / "RECEIPT-DROPIN.json").read_text())
    receipt = json.loads((LLL_DIR / "RECEIPT.json").read_text())
    build = json.loads((BUILDS / "BUILD.json").read_text())
    assert dropin["release"] == LLL_RELEASE and dropin["mode"] == "luajit" and build["build_id"] == GAME_BUILD == L.BUILD_ID
    extracted = (BUILDS / "stock" / "startup-f476df93691895fa.bin").read_bytes()
    assert sha(extracted) == build["extra_pins"]["stock_startup_sha256"] == receipt["stock_startup_sha256"]
    original = L.ORIGINAL.read_bytes()
    assert sha(original) == L.ORIGINAL_SHA
    prologue = (L.MAIN / "prologue.lua").read_bytes()
    assert sha(prologue) == L.PROLOGUE_SHA == dropin["prologue_sha256"]
    head = git(L.NEW_LLL, "rev-parse", "HEAD")
    # The LLL release put its public tag on a README-only commit after the build commit (1a9eb71 on 11db558); the
    # boot patch is built from the receipt's commit, so a checkout ahead of it only in README.md is accepted (the
    # source bytes are checked against the receipt below either way).
    ahead = git(L.NEW_LLL, "diff", "--name-only", receipt["lll_commit"], "HEAD").split()
    assert git(L.NEW_LLL, "merge-base", "--is-ancestor", receipt["lll_commit"], "HEAD") == "" and set(ahead) <= {"README.md"} \
        and not git(L.NEW_LLL, "status", "--porcelain"), "the LLL checkout is not the release's commit, clean"
    head = receipt["lll_commit"]
    files, marker = L.native_set(LLL_DIR / "native", RUNTIME_DLL)
    assert marker == dropin["marker"] and {n: sha(d) for n, d in files.items()} == dropin["files"]
    upgrades = [(u["from_release"], u["from_marker"]) for u in dropin["upgrade"]]
    template = (LLL_DIR / "dropin_install.lua").read_text()
    work = OUT / "work" / "lll"
    new = L.build(work, L.NEW_LLL, extracted[8:], prologue, original, files, marker, LLL_RELEASE, upgrades, template)
    assert sha(new["source"]) == dropin["lll_source_sha256"] == receipt["lll_source_sha256"]
    assert sha(new["install"]) == dropin["install_block_sha256"], "LLL's install block is not luajit.1's"
    assert sha(new["dropin"]) == dropin["patch_sha256"], "luajit.1's drop-in patch not reproduced"
    assert new["dropin"] == (LLL_PACKAGE / "LLL-R38" / ARCHIVE).read_bytes(), "the Arsenal package is not luajit.1's"
    # Recorded, not required: the harness deploys LuaJIT Proton for its passes and Lua5.1 again after them.
    deployed = dropin["patch_sha256"] in deployed_patches()
    return dict(deployed_now=deployed, files=files, marker=marker, install=new["install"], prologue=prologue, source=new["source"], original=original,
                dropin=dropin, lll_commit=head)


def boot_patch(lll, mods_block):
    """LLL's drop-in boot patch with the mods block after LLL's install block (install-blocks.lua is what
    test_install.py runs)."""
    work = OUT / "work"
    (work / "install-blocks.lua").write_bytes(lll["install"] + mods_block)
    (work / "boot-source.lua").write_bytes(lll["install"] + mods_block + lll["prologue"] + lll["source"])
    chunk = L.dump(work / "boot-source.lua", work / "boot.luac")
    # Once each in LLL's block; a mod may carry the same bytes (a port51 nativeinfo can be LLL's).
    for name, data in lll["files"].items():
        assert chunk.count(data) >= 1, "%s not embedded" % name
    return L.archive(lll["original"], chunk), chunk, {
        "lll_release": LLL_RELEASE, "lll_commit": lll["lll_commit"], "lll_install_block_sha256": sha(lll["install"]),
        "mods_block_sha256": sha(mods_block), "prologue_sha256": sha(lll["prologue"]), "lll_source_sha256": sha(lll["source"]),
        "lll_files": {n: sha(d) for n, d in lll["files"].items()}, "marker": lll["marker"],
        "lll_luajit1_patch_sha256": lll["dropin"]["patch_sha256"], "lll_patch_deployed_at_build": lll["deployed_now"]}


def option_prefix(part, manifest):
    folder, single = part["folder"], len(manifest["Options"]) == 1
    def move(entry):
        entry = dict(entry)
        if entry.get("Include"):
            entry["Include"] = [folder + "/" + i for i in entry["Include"]]
        if entry.get("Image"):
            entry["Image"] = folder + "/" + entry["Image"]
        if entry.get("SubOptions"):
            entry["SubOptions"] = [move(s) for s in entry["SubOptions"]]
        return entry
    options = []
    for option in manifest["Options"]:
        option = move(option)
        option["Name"] = part["title"] if single else "%s · %s" % (part["title"], option["Name"])
        options.append(option)
    return options


def write_zip(path, files):
    """A reproducible zip of {name: bytes}, read back whole. Returns its sha256."""
    with zipfile.ZipFile(path, "w", zipfile.ZIP_DEFLATED) as z:
        for name, data in sorted(files.items()):
            info = zipfile.ZipInfo(name, STAMP)
            info.compress_type, info.external_attr = zipfile.ZIP_DEFLATED, 0o644 << 16
            z.writestr(info, data)
    with zipfile.ZipFile(path) as z:
        assert z.testzip() is None and {i.filename: z.read(i) for i in z.infolist()} == files
    return sha(path.read_bytes())


def check_options(options, files):
    """Every option's folders and images are in the archive."""
    for option in options:
        for entry in [option] + (option.get("SubOptions") or []):
            for folder in entry.get("Include") or []:
                assert any(n.startswith(folder + "/") for n in files), folder
            assert not entry.get("Image") or entry["Image"] in files, entry["Image"]


def separate_zips(lll, parts, mods, extras):
    """The separate downloads, {zip name: files}: LLL alone (luajit.1's Arsenal package), each Arsenal part with its own
    manifest, each LLL folder mod as its folder. Each carries SEPARATE_NOTE: how to install it and what it needs."""
    def note(title, steps, needs):
        return ("%s\nfrom %s %s, Helldivers 2 Steam build %s (%s). Linux/Proton only.\n\nINSTALL\n%s\n\nNEEDS\n%s\n\n"
                "The full package, the other separate downloads, credits and every item's source: %s\n"
                % (title, NAME, VERSION, GAME_BUILD, UPDATE, steps, needs, REPO)).encode()
    def stamped(raw):
        manifest = json.loads(raw)
        manifest["Description"] = "From %s. %s" % (STAMP_LINE, manifest.get("Description", ""))
        return (json.dumps(manifest, indent=2, ensure_ascii=False) + "\n").encode()
    out = {}
    package = tree(LLL_PACKAGE)
    package["manifest.json"] = stamped(package["manifest.json"])
    assert sha(package["LLL-R38/" + ARCHIVE]) == lll["dropin"]["patch_sha256"], "the LLL package is not luajit.1's"
    check_options(json.loads(package["manifest.json"])["Options"], package)
    package[SEPARATE_NOTE] = note("Live Lua Loader R38 (LuaJIT) %s" % LLL_RELEASE, ARSENAL_STEPS + "\n   Turn off any other Live Lua Loader, "
                                  "Bingus Shared Loader, Boot Mod Loader or Chef Shared Loader, and the full package.", "Nothing else.")
    out[SEPARATE_ZIP % (VERSION, GAME_BUILD, "Live-Lua-Loader-R38-LuaJIT")] = package
    for part in PARTS + EXTRA_PARTS:
        manifest, files = (parts if part in PARTS else extras)[part["key"]]
        files = dict(files)
        files["manifest.json"] = stamped(files["manifest.json"])
        check_options(manifest.get("Options") or [], files)
        if part["key"] == "megapack":
            files["LICENSE"] = MEGAPACK_LICENSE.read_bytes()
        files[SEPARATE_NOTE] = note(manifest["Name"], ARSENAL_STEPS, part["needs"])
        out[SEPARATE_ZIP % (VERSION, GAME_BUILD, part["zip"])] = files
    for mod in FOLDER_MODS:
        files = {mod["id"] + "/" + n: d for n, d in mods[mod["id"]].items()}
        files[SEPARATE_NOTE] = note("%s (version %s)" % (mod["title"], mod["version"]), FOLDER_STEPS.format(id=mod["id"]), mod["needs"])
        out[SEPARATE_ZIP % (VERSION, GAME_BUILD, mod["zip"])] = files
    for name, files in out.items():
        for f, data in files.items():
            found = [p.decode() for p in MACHINE_PATHS if p in data]
            assert not found or f.rsplit("/", 1)[-1] == "PORT-VALIDATION.json", (name, f, found)
    return out


def build(args):
    record = json.loads((HERE / "INPUTS.json").read_text())
    package, options, megapack, parts = {}, [], [], {}
    for part in PARTS:
        files = tree(INPUTS / part["key"])
        raw = files.pop("manifest.json")
        manifest = json.loads(raw)
        assert {n: sha(d) for n, d in files.items() if re.search(r"\.patch_\d+$", n)} == record["parts"][part["key"]]["patches"]
        if part["key"] == "megapack":
            files, megapack = megapack_portable(files)
        options += option_prefix(part, manifest)
        parts[part["key"]] = (manifest, dict(files, **{"manifest.json": raw}))
        for name, data in files.items():
            package[part["folder"] + "/" + name] = data
    extras = {}
    for part in EXTRA_PARTS:
        files = tree(INPUTS / part["key"])
        assert {n: sha(d) for n, d in files.items() if re.search(r"\.patch_\d+$", n)} == record["parts"][part["key"]]["patches"]
        extras[part["key"]] = (json.loads(files["manifest.json"]), files)
    mods = {}
    for mod in FOLDER_MODS:
        files = tree(INPUTS / mod["id"])
        assert {n: sha(d) for n, d in files.items()} == record["mods"][mod["id"]]["files"], mod["id"] + ": inputs changed since collect"
        if mod["id"] == "goose_temporary_unlocks":
            files = gadget_le(files)
        if mod["id"] == "dbf_modular":
            files = modular_package(files)
        manifest = json.loads(files["manifest.json"])
        assert manifest["id"] == mod["id"] and manifest["version"] == mod["version"]
        spec = manifest["lll"]
        declared = [spec["entry"]] + spec["modules"] + ([spec["defaults"]] if spec.get("defaults") else [])
        for name in declared:
            assert name in files, "%s: %s missing" % (mod["id"], name)
        undeclared = sorted({n for f, d in files.items() if f.endswith(".lua") for n in MODULE_PATH.findall(d.decode(errors="replace"))
                             if n in files and n not in declared})
        assert not undeclared, "%s: shipped and loaded but not declared, LLL would refuse: %s" % (mod["id"], undeclared)
        stage = OUT / "stage" / mod["id"]
        write_tree(stage, files)
        lua_check(stage, [n for n in files if n.endswith(".lua")], ("luajit",) if mod.get("luajit_only") else ("lua5.1", "luajit"))
        mods[mod["id"]] = files
    test = subprocess.run(["lua5.1", str(HERE / "gadget-kit-le/tests/mcm_le.lua")], cwd=OUT / "stage" / "goose_temporary_unlocks", capture_output=True, text=True)
    assert test.returncode == 0, test.stderr
    print(test.stdout.strip())
    test = subprocess.run(["luajit", str(HERE / "gadget-kit-le/tests/main_le.lua")], cwd=OUT / "stage" / "goose_temporary_unlocks", capture_output=True, text=True)
    assert test.returncode == 0, test.stdout + test.stderr
    print(test.stdout.strip())
    # The kit's own tests of what the Unlocks page runs (its source repo at released.10), on LE's staged folder.
    for interpreter, name in KIT_UNLOCK_TESTS:
        test = subprocess.run([interpreter, str(KIT_TESTS / name)], cwd=OUT / "stage" / "goose_temporary_unlocks", capture_output=True, text=True)
        assert test.returncode == 0, name + ": " + test.stdout + test.stderr
        print("kit tests/%s (%s): %s" % (name, interpreter, test.stdout.strip().splitlines()[-1][:110]))

    lll = lll_dropin()
    # The stale switches are runtimes LLL's block does not move, and none of them this release's.
    moved = {u["from_marker"] for u in lll["dropin"]["upgrade"]}
    for release, name in STALE_SWITCH:
        assert name not in moved and name != lll["marker"], name
    # Every runtime an earlier release of this package switched to is one LLL's block moves.
    for old in ("26251122", "26568081", "26926980"):
        if old == "26251122":
            continue  # 1.0.0-1.0.4's luajit.2 runtime: listed in LLL's upgrade rows (9a596e2f), checked below
        marker = json.loads((BUILDS.parent / old / "lll" / "RECEIPT-DROPIN.json").read_text())["marker"]
        assert marker in moved, "LLL's block does not move the %s runtime %s" % (old, marker)
    assert "hd2_luajit_runtime_9a596e2f766ff92c.dll" in moved
    mods_block = render_mods(mods, RETIRED, lll["marker"])
    patch, chunk, boot = boot_patch(lll, mods_block)
    package["LLL/" + ARCHIVE] = patch
    package["LLL/" + ARCHIVE + ".gpu_resources"] = b""
    package["LLL/" + ARCHIVE + ".stream"] = b""
    boot["stale_switch"] = [{"from_release": r, "from_marker": n} for r, n in STALE_SWITCH]
    # One DBF on this build: the 1.0.6 receipt's layout with a single variant (folder "LLL", no sub-options).
    variants = {"modular": {"option": "Live Lua Loader R38 (LuaJIT) + LLL mods", "folder": "LLL", "mods": list(mods),
                            "sets_aside": [i for i, _, _ in RETIRED], "patch_sha256": sha(patch), "patch_bytes": len(patch),
                            "chunk_bytes": len(chunk), "boot": boot}}
    options.append({"Name": "Live Lua Loader R38 (LuaJIT) + LLL mods",
                    "Description": "Required, keep it on. LLL %s's boot patch: hands the game over to LuaJIT and writes LLL's native "
                                   "files and the LLL mods (DBF-MCM, DBF Modular, Bridge Combat, War Journalist Proton, Gadget Kit LE) "
                                   "into %%LOCALAPPDATA%%\\LLL\\Helldivers2 at boot. Last option, so its patch loads last." % LLL_RELEASE,
                    "Include": ["LLL"]})
    for name in sorted(n for n in (LLL_PACKAGE / "LICENSES").iterdir()):
        package["LICENSES/LLL/" + name.name] = name.read_bytes()
    package["LICENSES/Vanilla-Plus-Megapack-0BSD.txt"] = MEGAPACK_LICENSE.read_bytes()
    for name in (HERE / "package").rglob("*"):
        if name.is_file():
            # README.txt names the Gadget Kit build LE is cut from as @GADGET@.
            data = name.read_bytes().replace(b"@GADGET@", GADGET_KIT.rsplit("-cffi", 1)[0].encode())
            assert b"@GADGET@" not in data and b"@VERSION@" not in data, name
            package[name.relative_to(HERE / "package").as_posix()] = data
    manifest = {"Version": 1, "Guid": GUID, "Name": "%s %s" % (NAME, VERSION),
                "Description": STAMP_LINE + ". Steam build %s (%s), Linux/Proton only. Live Lua Loader with LuaJIT and its mods "
                               "in one archive: DBF-MCM, DBF Modular, Bridge Combat, War Journalist (Proton) with assets, Goose Gadget "
                               "Kit LE, DiverKit, Transmog, Smarter Guard Dogs & Sentries and the Vanilla Plus Megapack. "
                               "Keep it last in the load order. See README.txt." % (GAME_BUILD, UPDATE),
                "IconPath": "icon.png", "Options": options}
    package["manifest.json"] = (json.dumps(manifest, indent=2, ensure_ascii=False) + "\n").encode()
    check_options(options, package)
    assert "icon.png" in package and "README.txt" in package
    for name, data in package.items():
        # PORT-VALIDATION.json files are the ports' records of where they were validated, not code.
        found = [p.decode() for p in MACHINE_PATHS if p in data]
        assert not found or name.endswith("/PORT-VALIDATION.json"), (name, found)
    package["FILES-SHA256.txt"] = "".join("%s  %s\n" % (sha(v), k) for k, v in sorted(package.items())).encode()
    write_tree(OUT / "package", package)
    zip_name = "Super-LiberTEA-LE-%s-%s.zip" % (VERSION, GAME_BUILD)
    digest = write_zip(OUT / zip_name, package)
    sums, separate = ["%s  %s\n" % (digest, zip_name)], {}
    for name, files in separate_zips(lll, parts, mods, extras).items():
        separate[name] = {"sha256": write_zip(OUT / name, files), "bytes": (OUT / name).stat().st_size, "files": len(files)}
        sums.append("%s  %s\n" % (separate[name]["sha256"], name))
    (OUT / "SHA256SUMS.txt").write_text("".join(sums))
    result = {"name": NAME, "version": VERSION, "game_build": GAME_BUILD, "guid": GUID, "branch": BRANCH, "created": CREATED, "zip": zip_name, "zip_sha256": digest,
              "zip_bytes": (OUT / zip_name).stat().st_size, "variants": variants, "options": [o["Name"] for o in options],
              "megapack_bundle_folder_removed": {"from": MEGAPACK_DIR.decode(), "to": MEGAPACK_NO_DIR.decode(), "files": megapack},
              "gadget_kit_le_dropped": LE_DROPPED, "not_ported": NOT_PORTED,
              "retired": {i: reason for i, _, reason in RETIRED},
              "mods": {i: {"version": json.loads(f["manifest.json"])["version"], "files": len(f), "bytes": sum(map(len, f.values())),
                           "manifest_sha256": sha(f["manifest.json"])} for i, f in mods.items()},
              "zip_contents": len(package), "separate": separate, "live_acceptance": "pending"}
    (HERE / "RECEIPT.json").write_text(json.dumps(result, indent=1, ensure_ascii=False) + "\n")
    print(json.dumps({k: result[k] for k in ("zip", "zip_sha256", "zip_bytes", "mods", "separate")}, indent=1))


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    sub = parser.add_subparsers(dest="step", required=True)
    sub.add_parser("collect")
    sub.add_parser("build")
    args = parser.parse_args()
    (collect if args.step == "collect" else build)(args)


if __name__ == "__main__":
    main()
