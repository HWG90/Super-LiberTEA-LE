"""Assemble the shareable Super LiberTEA - LE repository: the package's build files and the source of every item.

Run after build_package.py collect + build. Writes <repo>/package/ (this folder's tracked files), <repo>/sources/<item>/
(each with SOURCE.md naming where it came from) and leaves README.md, CREDITS.md and .gitignore to the repo itself.
Nothing here is captured game code: the runtime's evidence and the Gadget Kit's research stay out, and binaries
are only the ones that ship. The release zip is uploaded as a release asset, never committed.

The 27243501 build (1.1.2) of the 26926980 line (1.1.0, 1.1.1), itself built on the 1.0.6 line (26568081):
- sources/ass and sources/hudplusplus: 1.0.6's 26568081 ports. Neither has a 26926980 or 27243501 port (build_package.NOT_PORTED),
  so both are left exactly as the repo has them (KEPT), as 1.0.5 did with 1.0.4's.
- sources/nova-weapon-fov goes: 1.1.0 dropped Nova Weapon FOV (the Nova needs no FOV change any more).
- sources/gadget-kit comes from the kit's own repository (goose-gadgets, private; the Gadget Kit LE origin commit)
  under the rule of 1.0.0 to 1.0.6: the kit's source without its research and build output (GADGET_PRIVATE: dist/,
  docs/, port51/, native/memory/) and without binaries, then every non-binary file of the kit as it ships. When the
  repo's folder holds uncommitted changes this script stops before writing anything.
  /usr/bin/python3 -I make_repo.py --repo ~/Projects/Super-LiberTEA-LE
"""
import argparse, io, json, re, shutil, struct, subprocess, sys, tarfile
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
from build_package import PARTS, GADGET_KIT, GAME_BUILD, MODULAR_CREDITS, FOLDER_MODS, LLL_RELEASE, LLL_DIR, NOT_PORTED  # noqa: E402

INPUTS = HERE / "out" / "inputs"
SHIPPED = HERE / "out" / "package"
STAGE = HERE / "out" / "stage"  # the LLL folder mods as shipped (Gadget Kit LE after its LE changes)
FOLDERS = {part["key"]: part["folder"] for part in PARTS}
ORIGIN = {mod["id"]: mod.get("origin") for mod in FOLDER_MODS}
LUA_TYPE = 0xA14E8DFA2CD117E2
BINARY = re.compile(r"\.(dll|exe|lib|pdb|obj|o|a|so|bin|dmp|zip)$", re.I)
WORKTREES = Path("/home/goose/Worktrees/linux-hd2")
GADGET_FOLDER = "Goose Gadget Kit/"
GADGET_PRIVATE = ("dist/", "docs/", "port51/", "native/memory/")   # the kit's research and build output: never public
SOURCE_OF = {"divers_best_friend": "ass", "hud-plus": "hudplusplus"}
KEPT = tuple(SOURCE_OF[k] for k in NOT_PORTED)   # items this release does not ship: their sources stay as the repo has them


def git(repo, *args):
    return subprocess.run(["git", "-C", str(repo), *args], capture_output=True, text=True, check=True).stdout


def git_export(repo, commit, dest, paths=(), keep=lambda name: True, strip=""):
    """The files of <commit> (optionally only <paths>) into dest, as git stores them, less a leading <strip>."""
    data = subprocess.run(["git", "-C", str(repo), "archive", "--format=tar", commit, *paths], capture_output=True, check=True).stdout
    with tarfile.open(fileobj=io.BytesIO(data)) as tar:
        for member in tar.getmembers():
            if member.isfile() and keep(member.name):
                assert member.name.startswith(strip), member.name
                target = dest / member.name[len(strip):]
                target.parent.mkdir(parents=True, exist_ok=True)
                target.write_bytes(tar.extractfile(member).read())
    return git(repo, "rev-parse", commit).strip()


def copy_tree(src, dest, keep=lambda rel: True):
    count = 0
    for path in sorted(src.rglob("*")):
        rel = path.relative_to(src).as_posix()
        if path.is_file() and keep(rel):
            (dest / rel).parent.mkdir(parents=True, exist_ok=True)
            shutil.copyfile(path, dest / rel)
            count += 1
    return count


def lua_resources(patch):
    """Plain-text Lua resources of a patch archive: {key hex: text}. The envelope is a length and a format word."""
    data = patch.read_bytes()
    magic, types, count = struct.unpack_from("<III", data)
    assert magic == 0xF0000011, patch
    out = {}
    for index in range(count):
        entry = struct.unpack_from("<7Q6I", data, 72 + types * 32 + index * 80)
        if entry[1] != LUA_TYPE:
            continue
        body = data[entry[2]:entry[2] + entry[7]]
        size, kind = struct.unpack_from("<II", body)
        text = body[8:8 + size]
        assert kind == 2 and size == len(body) - 8 and not text.startswith(b"\x1bLua"), (patch, hex(entry[0]))
        out["%016x" % entry[0]] = text
    return out


def extract_part(part, dest, root=None):
    """Every Lua resource of every patch the package ships for an Arsenal part, by option folder (root: a part that
    ships only as a separate download, read from its inputs)."""
    count, root = 0, root or SHIPPED / FOLDERS[part]
    for patch in sorted(root.rglob("*.patch_*")):
        if re.search(r"\.patch_\d+$", patch.name):
            folder = patch.parent.relative_to(root).as_posix()
            for key, text in lua_resources(patch).items():
                target = dest / folder / (key + ".lua")
                target.parent.mkdir(parents=True, exist_ok=True)
                target.write_bytes(text)
                count += 1
    return count


def source_md(dest, title, lines):
    (dest / "SOURCE.md").write_text("# %s\n\n%s\n" % (title, "\n".join(lines)))


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--repo", required=True, type=Path)
    repo = parser.parse_args().repo.expanduser()
    inputs = json.loads((HERE / "INPUTS.json").read_text())
    receipt = json.loads((HERE / "RECEIPT.json").read_text())
    repo_gk, commit_gk, branch_gk = ORIGIN["goose_temporary_unlocks"]
    dirty = git(repo, "status", "--porcelain", "--", "sources/gadget-kit")
    if dirty:
        sys.exit("%s/sources/gadget-kit has uncommitted changes (%d paths). Commit or move that work first; this release takes "
                 "the kit's source from %s at %s. Nothing was written." % (repo, len(dirty.splitlines()), repo_gk, commit_gk))
    # package/ and sources/ are regenerated, except the sources of items this release does not ship (KEPT).
    shutil.rmtree(repo / "package", ignore_errors=True)
    for path in (repo / "sources").iterdir() if (repo / "sources").exists() else []:
        if path.name not in KEPT:
            shutil.rmtree(path) if path.is_dir() else path.unlink()
    package = repo / "package"
    for name in ["build_package.py", "make_repo.py", "mods_install.lua", "test_install.py", "icon.svg", "INPUTS.json", "RECEIPT.json"]:
        (package / name).parent.mkdir(parents=True, exist_ok=True)
        shutil.copyfile(HERE / name, package / name)
    copy_tree(HERE / "package", package / "package")
    copy_tree(HERE / "gadget-kit-le", package / "gadget-kit-le")
    for name in ["build_lll_boot.py", "dropin_install.lua", "build_arsenal_package.py", "RECEIPT.json", "RECEIPT-DROPIN.json", "ARSENAL-PACKAGE.json"]:
        (package / "lll-dropin" / name).parent.mkdir(parents=True, exist_ok=True)
        shutil.copyfile(LLL_DIR / name, package / "lll-dropin" / name)
    src = repo / "sources"
    report = {}
    lll = json.loads((LLL_DIR / "RECEIPT.json").read_text())

    dest = src / "live-lua-loader"
    commit = git_export(WORKTREES / "lll-27243501", lll["lll_commit"], dest)
    source_md(dest, "Live Lua Loader (LLL) R38", [
        "HWG90/LLL, branch `indev/lll-27243501` (Steam build 27243501, Update 8.0.1), commit `%s` (release %s)." % (commit, LLL_RELEASE),
        "The Lua 5.1 LLL in the boot patch is composed from this tree (`tools/build_steam_release.py`); the LuaJIT runtime",
        "embeds its in-process variant (see `../luajit-runtime`). The drop-in boot patch is built by `package/lll-dropin/`",
        "(`build_lll_boot.py`); `package/build_package.py` rebuilds it and checks it byte for byte before adding the mods."])
    report["live-lua-loader"] = commit

    dest = src / "luajit-runtime"
    dropin = json.loads((LLL_DIR / "RECEIPT-DROPIN.json").read_text())
    paths = ["runtime-modules/vm-poc", "runtime-modules/boot-handoff", "runtime-modules/boot-27243501"]
    commit = git_export(WORKTREES / "runtime-27243501", "e68b2c68", dest, paths,
                        keep=lambda n: not BINARY.search(n) or n.endswith("tools/lua32"))
    runtime = dropin["files"]["Native/" + dropin["marker"]]
    source_md(dest, "LuaJIT boot runtime %s" % dropin["marker"], [
        "The Linux HD2 workspace, branch `indev/runtime-27243501`, commit `%s`: the three folders the runtime is built" % commit,
        "from. `runtime-modules/boot-27243501/build_runtime_27243501_inproc.sh` builds it (expected sha256 %s)," % runtime,
        "with LLL %s embedded. LuaJIT 2.1 itself is upstream LuaJIT (MIT), linked as `libluajit.a`." % lll["lll_commit"][:7],
        "`boot-handoff/tools/lua32` is the stock Lua 5.1.4 compiler that compiles the boot chunk."])
    report["luajit-runtime"] = commit

    dest = src / "war-journalist-proton"
    repo_wj, commit_wj, branch_wj = ORIGIN["dbf_freecam"]
    commit = git_export(Path(repo_wj), commit_wj, dest, keep=lambda n: not n.endswith((".zip", ".dll", ".exe")))
    wj = inputs["mods"]["dbf_freecam"]
    source_md(dest, "War Journalist (Proton) 1.4.0", [
        "HWG90/DBF_PhotoMode, branch `%s`, commit `%s`. The LLL folder mod `dbf_freecam`" % (branch_wj, commit),
        "is built by `python3 tools/build_proton_candidate.py` (build %s, package sha256 %s)." % (wj["build"], wj["package_sha256"]),
        "Its native bridges come from `tools/build_steam_native_bridge.py` and `tools/build_steam_scene_bridge.py`.",
        "The 1.2.0 assets (compiled game resources) ship as they are; their shader sources are under `freecam/assets/`."])
    report["war-journalist-proton"] = commit

    dest = src / "dbf-mcm"
    copy_tree(STAGE / "dbf_mcm", dest / "dbf_mcm")
    source_md(dest, "Mod Configuration Menu (DBF-MCM) 0.1.74-luajit.10", [
        "The LLL folder mod as shipped: `luajit-ports/dbf_mcm` of the Linux HD2 workspace, branch",
        "`indev/dbf-mcm-26926980`, commit `%s`." % inputs["mods"]["dbf_mcm"]["git"]["commit"]])
    report["dbf-mcm"] = inputs["mods"]["dbf_mcm"]["git"]["commit"]

    # Bridge Combat: the folder as shipped and its builder, committed (27243501.5, b8e1d59e); a change in its working
    # tree would be copied over the commit and counted.
    dest = src / "bridge-combat"
    copy_tree(STAGE / "goose_bridge_combat", dest / "goose_bridge_combat")
    repo_bc, commit_bc, _ = ORIGIN["goose_bridge_combat"]
    keep = lambda n: "/out/" not in n and not BINARY.search(n)  # noqa: E731
    commit = git_export(Path(repo_bc), commit_bc, dest / "builder", ["native-work/bridge-original"], keep=keep)
    changed = [line[3:] for line in git(repo_bc, "status", "--porcelain", "--untracked-files=all", "--", "native-work/bridge-original").splitlines()]
    assert all(line.startswith("native-work/bridge-original/port-27243501/") for line in changed), changed
    for name in changed:
        if keep(name) and (Path(repo_bc) / name).is_file():
            shutil.copyfile(Path(repo_bc) / name, dest / "builder" / name)
    port = dest / "builder/native-work/bridge-original/port-27243501/goose_bridge_combat"
    differ = [p.relative_to(STAGE / "goose_bridge_combat").as_posix() for p in (STAGE / "goose_bridge_combat").rglob("*")
              if p.is_file() and not BINARY.search(p.name) and (port / p.relative_to(STAGE / "goose_bridge_combat")).read_bytes() != p.read_bytes()]
    assert not differ, "the Bridge builder's port folder is not what ships: %s" % differ[:5]
    source_md(dest, "Goose Bridge Combat 0.1.17-experimental-27243501.5", [
        "`goose_bridge_combat/` is the LLL folder mod as shipped. `builder/native-work/bridge-original` is the Linux HD2",
        "workspace, branch `indev/bridge-combat-27243501`, commit `%s`%s. `port-27243501/`" % (commit, " with %d changed files of its working tree" % len(changed) if changed else ""),
        "holds the ported folder, its fixtures and the weapon menu DLL source (`dll/`, built with `build_dll.py`, Zig 0.14.1)."])
    report["bridge-combat"] = commit + (" + %d uncommitted" % len(changed) if changed else "")

    # Gadget Kit: the kit's own repository at the commit the shipped kit was staged from, less GADGET_PRIVATE and
    # binaries; then the kit as it ships (non-binary), which must agree with that commit wherever both have a file.
    dest = src / "gadget-kit"
    commit = git_export(Path(repo_gk), commit_gk, dest, [GADGET_FOLDER.rstrip("/")], strip=GADGET_FOLDER,
                        keep=lambda n: not BINARY.search(n) and not n[len(GADGET_FOLDER):].startswith(GADGET_PRIVATE) and "/__pycache__/" not in n)
    assert json.loads((dest / "manifest.json").read_text())["version"] == GADGET_KIT, "the Gadget Kit commit is not the collected kit"
    kit = INPUTS / "goose_temporary_unlocks"
    differ = [p.relative_to(kit).as_posix() for p in kit.rglob("*") if p.is_file() and not BINARY.search(p.name)
              and (dest / p.relative_to(kit)).is_file() and (dest / p.relative_to(kit)).read_bytes() != p.read_bytes()]
    assert not differ, "the Gadget Kit commit differs from the collected kit: %s" % differ[:5]
    copy_tree(kit, dest, keep=lambda rel: not BINARY.search(rel))
    # Under GADGET_PRIVATE only what the kit itself ships (its first-person docs, as in 1.0.6) may be here.
    leaked = [p.relative_to(dest).as_posix() for p in dest.rglob("*") if p.is_file() and p.relative_to(dest).as_posix().startswith(GADGET_PRIVATE)
              and not (kit / p.relative_to(dest)).is_file()]
    assert not leaked, "research the kit does not ship: %s" % leaked[:5]
    source_md(dest, "Goose Gadget Kit %s (the LE build ships the Unlocks, Spawner and First Person pages)" % GADGET_KIT.split("-cffi-")[0], [
        "The kit's source for Steam build %s (branch `%s`, commit `%s`) with the Lua exactly as %s ships." % (GAME_BUILD, branch_gk, commit, GADGET_KIT),
        "Super LiberTEA - LE builds Gadget Kit LE from it with `package/gadget-kit-le/` (its main.lua and src/mcm.lua) and",
        "leaves out the Gameplay page's own modules, Complete all objectives and Rapid Vent (`package/build_package.py`,",
        "LE_DROPPED); it keeps the Unlocks page and the kit's code warm-up.",
        "Native helpers: `native/first_person/` and `native/near_clip/` (`build*.py`); the binaries ship in the release."])
    report["gadget-kit"] = "%s (%s)" % (GADGET_KIT, commit)

    dest = src / "dbf-modular"
    repo_dm, commit_dm, branch_dm = ORIGIN["dbf_modular"]
    copy_tree(STAGE / "dbf_modular", dest / "dbf_modular")
    commit = git_export(Path(repo_dm), commit_dm, dest, ["tests", "tools", "design", "README.md", "LICENSE"],
                        keep=lambda n: not BINARY.search(n) and "/__pycache__/" not in n)
    credits = git(repo_dm, "show", "%s:CREDITS.md" % commit_dm).encode()
    assert credits.count(MODULAR_CREDITS) == 1
    (dest / "CREDITS.md").write_bytes(credits.replace(MODULAR_CREDITS, b""))
    source_md(dest, "DBF Modular 0.1.0-dev.33-27243501", [
        "`dbf_modular/` is the LLL folder mod as shipped (without the withheld native Heat Limiter). `tests/`, `tools/`,",
        "`design/`, README and LICENSE are the project's, branch `%s`, commit `%s`. Its offline tests read" % (branch_dm, commit),
        "snapshots of LLL and DBF-MCM, whose sources are in `../live-lua-loader` and `../dbf-mcm`."])
    report["dbf-modular"] = commit

    for part, folder, title, notes in [
        ("diverkit", "diverkit", "DiverKit Alpha 8.14.31, LuaJIT 27243501 r16",
         ["Original: Nexus Mods (Helldivers 2) mod 16493. LuaJIT port for build 27243501 by Goose (Linux HD2 workspace,",
          "branch `indev/diverkit-27243501`, 5dd03624). Extracted from the shipped patch, by option folder; each file is",
          "one Lua resource named by its resource key."]),
        ("transmog", "transmog", "HD2 Transmog Foundation 0.2.4, LuaJIT 26926980 heal.1",
         ["Original by its authors (see README.md and THIRD-PARTY-LICENSES.txt). LuaJIT port for build 26926980 by Goose;",
          "heal.1 finds its game code again by byte proof on later builds (tested on 27243501; Linux HD2 workspace,",
          "branch `indev/transmog-selfheal`, bcec511a).",
          "Extracted from the shipped patches, by option folder; each file is one Lua resource named by its resource key."]),
        ("sgd", "smarter-guard-dogs", "Smarter Guard Dogs & Sentries 5.2.0, LuaJIT 26926980 range.3 names.1",
         ["Original: Nexus Mods (Helldivers 2) mod 16610. LuaJIT port for build 26926980 by Goose; it runs unchanged on",
          "27243501 (tested there).",
          "Extracted from the shipped patches, by option folder; each file is one Lua resource named by its resource key."]),
        ("megapack", "vanilla-plus-megapack", "Vanilla Plus Megapack v42, LuaJIT self-healing (selfheal.4)",
         ["Original by CowboyBingus and the authors of the bundled mods (VanillaPlusMegapack-README.txt). 25 options ported",
          "to LuaJIT by Goose (Controllable Hover Pack 1.8.3); they find moved game code again by byte proof (26926980 and",
          "27243501; Linux HD2 workspace, branch `indev/build-27243501-selfheal`, 4666d9b). Extracted from the shipped patches, by",
          "option folder; each file is one Lua resource named by its resource key."]),
    ]:
        dest = src / folder
        count = extract_part(part, dest)
        source_md(dest, title, notes + ["", "%d Lua resources." % count])
        report[folder] = count
    for name in ("README.md", "README.ru.md", "THIRD-PARTY-LICENSES.txt"):
        shutil.copyfile(INPUTS / "transmog" / name, src / "transmog" / name)
    shutil.copyfile(INPUTS / "megapack" / "VanillaPlusMegapack-README.txt", src / "vanilla-plus-megapack" / "VanillaPlusMegapack-README.txt")
    shutil.copyfile(src / "live-lua-loader/bingus-conversions/BetterStratagemBounce/LICENSE", src / "vanilla-plus-megapack" / "LICENSE")
    (repo / "SHA256SUMS.txt").write_text((HERE / "out" / "SHA256SUMS.txt").read_text())
    report["kept as the repo has them"] = [k for k in KEPT if (src / k).exists()]
    print(json.dumps({"repo": str(repo), "zip": receipt["zip"], "sources": report}, indent=1))


if __name__ == "__main__":
    main()
