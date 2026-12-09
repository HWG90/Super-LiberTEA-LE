"""Run Super LiberTEA - LE's boot install blocks (out/work/install-blocks.lua: LLL R38-26926980-luajit.1's block, then
the mods block) under Wine with LLL's Windows Lua 5.1.4 (LUA: the lua51.exe LLL's own drop-in tests use), as the game
runs them at boot.

The blocks write into the scratch prefix's own LOCALAPPDATA, from a fake game folder with a space in its path (the
real layout by name, as ../lll/test_dropin_install.py builds it). Cases: fresh install, repeat start, a missing mod
file, a file you changed, another build of a mod installed over this one, receipts lost (folders adopted), a
foreign mod folder on a fresh install, the first start after an earlier release of this package, files an earlier
release wrote and this one no longer ships (removed unless you changed them), a development shim in place of a
mod (set aside to Backups, the mod installed), a DBF installed another way beside DBF Modular (left alone, reported),
mods an earlier release wrote and this one does not ship (Diver's Best Friend R46 LE, Nova Weapon FOV: set aside to
Backups with the reason; copies installed another way are left alone), and the upgrades from the four published
releases a player can come from, each run first from that release's own install blocks (checked against its receipt,
whose zip is the published asset) and then this release's over what it left:
  1.0.4 (game build 26251122), both DBF choices: LLL's block keeps 1.0.4's LuaJIT switch, the mods block moves it to
        this release's runtime (STALE_SWITCH);
  1.0.5 (26568081, DBF Modular only) and 1.0.6 (26568081), both DBF choices: LLL's block moves the switch.
  1.1.0 (26926980, same LLL release; kept in out/released/1.1.0): only Gadget Kit LE changes, le.1 -> le.2 with the
        Unlocks page and its modules; nothing removed, set aside or left alone.
Every mod follows, files the old release wrote and this one does not ship leave the mod folders, and R46 LE and Nova
Weapon FOV go to Backups with the reason in the log; with R46 LE picked, DBF Modular is installed in its place.
  /usr/bin/python3 -I test_install.py --prefix <scratch WINEPREFIX> --scratch <scratch dir>
"""
import argparse, hashlib, json, os, re, shutil, subprocess, zipfile, zlib
from pathlib import Path

HERE = Path(__file__).resolve().parent
# LLL R38's Windows Lua 5.1.4 build (sha256 checked), kept with the 26251122 LLL drop-in tests.
LUA = Path("/home/goose/Projects/Linux HD2 Mods/.claude/worktrees/democracy-overlord-arsenal-0a3429/builds/26251122/lll/work/wine-lua/lua51.exe")
LUA_SHA256 = "0a46e19a53547442867a1048d2cbb1435d068a069e2bcb4deb89bf0113b304d6"
# The published releases an upgrade can start from. 1.0.4: the 26251122 line's builder (its out/work install blocks and
# out/stage). 1.0.5 and 1.0.6: the 26568081 line's builder, which kept 1.0.5's install block and stage in
# out/released/1.0.5 and holds 1.0.6's in out/work and out/stage, beside the published zips and PUBLISHED.json.
LINE_104 = Path("/home/goose/Projects/Linux HD2 Mods/.claude/worktrees/democracy-overlord-arsenal-0a3429/builds/26251122/super-libertea")
LINE_106 = Path("/home/goose/Projects/Linux HD2 Mods/.claude/worktrees/libertea-mods-build-update-17f8f8/builds/26568081/super-libertea")
# The published 1.1.0 (v1.1.0, 6c194c9): its full zip.
PUBLISHED_110 = "7705b1ef06643a17b4be574dfdfb3d250fcbc792bd69529ec562cda3dab0e5db"


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--prefix", required=True, type=Path)
    parser.add_argument("--scratch", required=True, type=Path)
    args = parser.parse_args()
    receipt = json.loads((HERE / "RECEIPT.json").read_text())
    version = receipt["version"]
    stage = HERE / "out" / "stage"
    every = {m: {p.relative_to(stage / m).as_posix(): p.read_bytes() for p in sorted((stage / m).rglob("*")) if p.is_file()}
             for m in receipt["mods"]}
    tools = args.scratch / "superlibertea-tools"
    shutil.rmtree(tools, ignore_errors=True)
    tools.mkdir(parents=True)
    assert hashlib.sha256(LUA.read_bytes()).hexdigest() == LUA_SHA256, LUA
    shutil.copyfile(LUA, tools / "lua51.exe")
    shutil.copyfile(HERE / "out" / "work" / "install-blocks.lua", tools / "blocks.lua")
    (variant,) = receipt["variants"].values()
    boot = variant["boot"]
    mods = {m: every[m] for m in variant["mods"]}
    total = sum(len(f) for f in mods.values())
    lll_release, marker = boot["lll_release"], boot["marker"]
    blocks_now = (HERE / "out" / "work" / "install-blocks.lua").read_bytes()
    game = args.scratch / "Steam Library" / "Helldivers 2"
    shutil.rmtree(game.parent, ignore_errors=True)
    (game / "data" / "game").mkdir(parents=True)
    (game / "data" / "9ba626afa44a3aa3.patch_0").write_bytes(b"")
    (game / "data" / "game" / "game.dll").write_bytes(b"")
    (game / "bin").mkdir()
    (game / "bin" / "helldivers2.exe").write_bytes(b"")
    env = dict(os.environ, WINEPREFIX=str(args.prefix), WINEDEBUG="-all")
    user = os.environ.get("USER", "steamuser")
    home = args.prefix / "drive_c" / "users" / user / "AppData" / "Local" / "LLL" / "Helldivers2"

    def start():
        run = subprocess.run(["wine", str(tools / "lua51.exe"), str(tools / "blocks.lua")], cwd=game, env=env,
                             capture_output=True, text=True, timeout=600)
        assert run.returncode == 0, run.stderr[-2000:]
        leftovers = sorted(str(p.relative_to(home)) for p in home.rglob("*.tmp"))
        assert not leftovers, leftovers
        lll = (home / "Logs" / "LLL-files.log").read_text().split(" ", 2)[2].strip()
        line = (home / "Logs" / "SuperLiberTEA-files.log").read_text().split(" ", 2)[2].strip()
        return lll, line

    def check(case, line, want):
        ok = want in line
        print("%-40s %s\n%40s %s" % (case, "PASS" if ok else "FAIL", "", line[:400]))
        assert ok, "%s: wanted %s" % (case, want)

    reasons = receipt["retired"]
    assert list(reasons) == variant["sets_aside"] == ["divers_best_friend", "goose_nova_weapon_fov"]

    def aside_text(m):
        return "%s (not in this release: %s; now Backups/%s-superlibertea-" % (m, reasons[m], m)

    def same(skip=()):
        for mod, files in mods.items():
            for name, data in files.items():
                if (mod, name) not in skip:
                    assert (home / "Mods" / mod / name).read_bytes() == data, (mod, name)

    shutil.rmtree(home.parent, ignore_errors=True)
    lll, line = start()
    check("fresh install: LLL's files", lll, "%s files: 7 written, 0 in place" % lll_release)
    check("fresh install: the mods", line, "Super LiberTEA - LE %s mods: %d written, 0 in place" % (version, total))
    assert "left alone" not in line and "problems" not in line
    same()
    for mod, files in mods.items():
        text = (home / "SuperLiberTEA" / (mod + ".txt")).read_text()
        assert text.startswith("release\t%s\n" % version) and text.count("\n") == len(files) + 1, mod
    print("%40s every mod file byte-identical; %d receipts" % ("", len(mods)))
    lll, line = start()
    check("repeat start", line, "mods: 0 written, %d in place" % total)
    check("repeat start: LLL", lll, "files: 0 written, 7 in place")

    (home / "Mods/dbf_mcm/src/core.lua").unlink()
    _, line = start()
    check("a missing mod file", line, "mods: 1 written, %d in place" % (total - 1))
    same()

    (home / "Mods/goose_bridge_combat/config/defaults.cfg").write_bytes(b'{"mine":true}\n')
    _, line = start()
    check("a file you changed", line, "left alone: goose_bridge_combat/config/defaults.cfg (changed since this package wrote it)")
    assert (home / "Mods/goose_bridge_combat/config/defaults.cfg").read_bytes() == b'{"mine":true}\n'
    _, line = start()
    check("... still yours next start", line, "left alone: goose_bridge_combat/config/defaults.cfg")
    (home / "Mods/goose_bridge_combat/config/defaults.cfg").write_bytes(mods["goose_bridge_combat"]["config/defaults.cfg"])

    wj = home / "Mods/dbf_freecam"
    other = json.loads(mods["dbf_freecam"]["manifest.json"])
    other["version"] = "1.3.4-proton-dev"
    (wj / "manifest.json").write_text(json.dumps(other, indent=2) + "\n")
    (wj / "main.lua").write_bytes(b"-- another build\n")
    (wj / "src/look.lua").unlink()
    _, line = start()
    check("another build of a mod installed", line, "left alone: dbf_freecam (another build is installed)")
    assert (wj / "main.lua").read_bytes() == b"-- another build\n" and not (wj / "src/look.lua").exists()
    shutil.rmtree(wj)

    _, line = start()
    check("its folder removed: installed again", line, "mods: %d written" % len(mods["dbf_freecam"]))
    same()

    shutil.rmtree(home / "SuperLiberTEA")
    _, line = start()
    check("receipts lost: folders adopted", line, "mods: 0 written, %d in place" % total)
    assert len(list((home / "SuperLiberTEA").iterdir())) == len(mods)

    # The first start after an earlier release: its receipt names the earlier bytes, which are on disk.
    old = b"-- Super LiberTEA - LE 0.9 copy of this module\n"
    gadget = home / "Mods/goose_temporary_unlocks"
    (gadget / "src/spawner.lua").write_bytes(old)
    old_manifest = re.sub(rb"-le\.\d+", b"-le.0", mods["goose_temporary_unlocks"]["manifest.json"])
    assert old_manifest != mods["goose_temporary_unlocks"]["manifest.json"]
    (gadget / "manifest.json").write_bytes(old_manifest)
    record = (home / "SuperLiberTEA/goose_temporary_unlocks.txt").read_text().splitlines()
    patched = []
    for row in record:
        name = row.split("\t")[-1]
        if name == "src/spawner.lua":
            row = "%d\t%d\t%s" % (len(old), zlib.adler32(old), name)
        if name == "manifest.json":
            row = "%d\t%d\t%s" % (len(old_manifest), zlib.adler32(old_manifest), name)
        patched.append(row)
    (home / "SuperLiberTEA/goose_temporary_unlocks.txt").write_text("release\t0.9.0\n" + "\n".join(patched[1:]) + "\n")
    _, line = start()
    check("first start after an earlier release", line, "mods: 2 written, %d in place" % (total - 2))
    same()
    assert (home / "SuperLiberTEA/goose_temporary_unlocks.txt").read_text().startswith("release\t%s\n" % version)

    # An earlier release shipped two files this one does not (1.0.1's ASS carried DBF-HUD's weapon readout): the one
    # still as it wrote it is removed, the one you changed stays.
    dbf = home / "Mods/goose_bridge_combat"
    gone, kept = b"-- a module as an earlier release wrote it\n", b"-- another one as it wrote it\n"
    (dbf / "src/retired_a.lua").write_bytes(gone)
    (dbf / "src/retired_b.lua").write_bytes(b"-- your edit\n")
    with (home / "SuperLiberTEA/goose_bridge_combat.txt").open("a") as f:
        for name, data in (("src/retired_a.lua", gone), ("src/retired_b.lua", kept)):
            f.write("%d\t%d\t%s\n" % (len(data), zlib.adler32(data), name))
    _, line = start()
    check("files an earlier release no longer ships", line, "mods: 0 written, %d in place, 1 removed; left alone: "
          "goose_bridge_combat/src/retired_b.lua (changed since an earlier release wrote it; no longer part of this mod)" % total)
    assert not (dbf / "src/retired_a.lua").exists() and (dbf / "src/retired_b.lua").read_bytes() == b"-- your edit\n"
    _, line = start()
    check("... next start", line, "mods: 0 written, %d in place" % total)
    assert "removed" not in line and "left alone" not in line
    same()

    shutil.rmtree(home.parent, ignore_errors=True)
    (home / "Mods/dbf_freecam").mkdir(parents=True)
    (home / "Mods/dbf_freecam/manifest.json").write_bytes(b'{"id":"dbf_freecam","version":"own"}\n')
    _, line = start()
    check("fresh install beside your own WJ", line, "mods: %d written, 0 in place; left alone: dbf_freecam (another build is installed)"
          % (total - len(mods["dbf_freecam"])))

    # A development shim in place of a mod, as on the porting machine: the mod's manifest beside a main.lua that
    # loads it from an Arsenal folder by drive path. It is not a build: its folder goes to Backups as it is.
    shutil.rmtree(home.parent, ignore_errors=True)
    dbf = home / "Mods/dbf_modular"
    (dbf / "config").mkdir(parents=True)
    (dbf / "manifest.json").write_bytes(b'{"id":"dbf_modular","version":"dev"}\n')
    shim = (b"-- Exact archive-code acceptance through LLL's supported lifecycle.\n"
            b"local f=assert(io.open('Z:/home/goose/.config/hd2arsenal/mods/DBF-Modular-26926980/Addon/63ab3b8f046c401d.lua','rb'));"
            b"local data=f:read('*a');f:close()\n"
            b"return assert(loadstring(data,'@DBF-current-archive'))()\n")
    (dbf / "main.lua").write_bytes(shim)
    _, line = start()
    check("a development shim in place of DBF Modular", line, "mods: %d written, 0 in place; set aside: dbf_modular "
          "(development shim, now Backups/dbf_modular-shim-" % total)
    assert "left alone" not in line and "problems" not in line
    same()
    backups = list((home / "Backups").glob("dbf_modular-shim-*"))
    assert len(backups) == 1 and (backups[0] / "main.lua").read_bytes() == shim and (backups[0] / "config").is_dir(), backups
    _, line = start()
    check("... next start", line, "mods: 0 written, %d in place" % total)
    assert "set aside" not in line

    # A DBF installed another way beside DBF Modular: left alone and reported, never moved.
    shutil.rmtree(home.parent, ignore_errors=True)
    (home / "Mods/divers_best_friend").mkdir(parents=True)
    (home / "Mods/divers_best_friend/manifest.json").write_bytes(b'{"id":"divers_best_friend","version":"own"}\n')
    (home / "Mods/goose_nova_weapon_fov").mkdir(parents=True)
    (home / "Mods/goose_nova_weapon_fov/manifest.json").write_bytes(b'{"id":"goose_nova_weapon_fov","version":"own"}\n')
    _, line = start()
    check("a DBF you installed beside DBF Modular", line, "mods: %d written, 0 in place; left alone: divers_best_friend "
          "(another DBF provider is installed; set one to false in LLL.cfg)" % total)
    assert "goose_nova_weapon_fov" not in line, "your own Nova Weapon FOV is left alone without a word"
    assert (home / "Mods/divers_best_friend/manifest.json").read_bytes() == b'{"id":"divers_best_friend","version":"own"}\n'
    assert (home / "Mods/goose_nova_weapon_fov/manifest.json").read_bytes() == b'{"id":"goose_nova_weapon_fov","version":"own"}\n'

    # Mods an earlier release wrote and this one does not ship: Diver's Best Friend R46 LE (the other DBF choice) and
    # Nova Weapon FOV with their receipts. Both leave Mods for Backups as they are, with the reason in the log.
    shutil.rmtree(home.parent, ignore_errors=True)
    start()
    (home / "SuperLiberTEA").mkdir(exist_ok=True)
    gone = {}
    for mod_id, mod_version in (("divers_best_friend", "R46-luajit.2-26251122-le.2"), ("goose_nova_weapon_fov", "0.1.0-26251122")):
        files = {"manifest.json": json.dumps({"id": mod_id, "version": mod_version}).encode() + b"\n", "main.lua": b"-- 1.0.4\n"}
        for name, data in files.items():
            (home / "Mods" / mod_id / name).parent.mkdir(parents=True, exist_ok=True)
            (home / "Mods" / mod_id / name).write_bytes(data)
        rows = ["%d\t%d\t%s" % (len(files[n]), zlib.adler32(files[n]), n) for n in ("main.lua", "manifest.json")]
        (home / "SuperLiberTEA" / (mod_id + ".txt")).write_text("release\t1.0.4\n" + "\n".join(rows) + "\n")
        gone[mod_id] = files
    _, line = start()
    check("mods this release no longer ships", line, "mods: 0 written, %d in place; set aside: %s" % (total, aside_text("divers_best_friend")))
    assert aside_text("goose_nova_weapon_fov") in line, line
    assert "left alone" not in line and "problems" not in line
    for mod_id, files in gone.items():
        assert not (home / "Mods" / mod_id).exists() and not (home / "SuperLiberTEA" / (mod_id + ".txt")).exists(), mod_id
        backup = list((home / "Backups").glob(mod_id + "-superlibertea-*"))
        assert len(backup) == 1 and all((backup[0] / n).read_bytes() == d for n, d in files.items()), backup
    same()
    _, line = start()
    check("... next start", line, "mods: 0 written, %d in place" % total)
    assert "set aside" not in line and "left alone" not in line

    def published(blocks, old, choice):
        """The blocks are that release's own: LLL's install block, then its mods block, by the hashes in its receipt."""
        b = old["variants"][choice]["boot"]
        cut = blocks.index(("do -- Super LiberTEA - LE %s:" % old["version"]).encode())
        assert hashlib.sha256(blocks[:cut]).hexdigest() == b["lll_install_block_sha256"], old["version"]
        assert hashlib.sha256(blocks[cut:]).hexdigest() == b["mods_block_sha256"], "not %s's published mods block (%s)" % (old["version"], choice)

    def released_zips(old, folder):
        """Each mod of the stage equals its folder in the release's published separate zip (sha256 in PUBLISHED.json)."""
        assets = next(r for r in json.loads((LINE_106 / "PUBLISHED.json").read_text())["releases"] if r["version"] == old["version"])["assets"]
        assert assets["Super-LiberTEA-LE-%s-%s.zip" % (old["version"], old["game_build"])]["sha256"] == old["zip_sha256"], "receipt is not the published build"
        for name, row in old["separate"].items():
            assert assets[name]["sha256"] == row["sha256"] and hashlib.sha256((folder / name).read_bytes()).hexdigest() == row["sha256"], name
        seen = set()
        for name in old["separate"]:
            with zipfile.ZipFile(folder / name) as z:
                for info in z.infolist():
                    mod, _, rel = info.filename.partition("/")
                    if rel and mod in old["mods"]:
                        seen.add(mod)
                        yield mod, rel, z.read(info)
        assert seen == set(old["mods"]), seen ^ set(old["mods"])

    def upgrade(label, blocks, old, choice, old_stage):
        """A start of an earlier published release (DBF choice) from its own install blocks, then this release's."""
        v = old["variants"][choice]
        shutil.rmtree(home.parent, ignore_errors=True)
        (tools / "blocks.lua").write_bytes(blocks)
        lll, line = start()
        before = {m: {p.relative_to(old_stage / m).as_posix() for p in (old_stage / m).rglob("*") if p.is_file()} for m in v["mods"]}
        check("%s: its own start" % label, line, "Super LiberTEA - LE %s mods: %d written, 0 in place" % (old["version"], sum(map(len, before.values()))))
        check("%s: LLL" % label, lll, "%s files: 7 written, 0 in place" % v["boot"]["lll_release"])
        assert "set aside" not in line and "left alone" not in line and "problems" not in line
        assert (home / "Native/luajit-boot.enable").read_bytes() == (v["boot"]["marker"] + "\n").encode()
        for m, names in before.items():
            on_disk = {p.relative_to(home / "Mods" / m).as_posix() for p in (home / "Mods" / m).rglob("*") if p.is_file()}
            assert on_disk == names and all((home / "Mods" / m / n).read_bytes() == (old_stage / m / n).read_bytes() for n in names), m
        (tools / "blocks.lua").write_bytes(blocks_now)
        lll, line = start()
        label = "upgrade from %s" % label
        stale = [s for s in boot["stale_switch"] if s["from_marker"] == v["boot"]["marker"]]
        if stale:
            # LLL's block writes the five new files and keeps the switch and the game folder note; the mods block
            # then names this release's runtime.
            check("%s: LLL" % label, lll, "%s files: 5 written, 2 in place" % lll_release)
            assert "luajit-boot.enable" not in lll
        else:
            # LLL's block moves the switch itself: the five new files and the switch; the game folder note stays.
            check("%s: LLL" % label, lll, "%s files: 6 written, 1 in place" % lll_release)
            assert "Native/luajit-boot.enable" in lll
        assert "problems" not in lll and (home / "Native" / v["boot"]["marker"]).is_file(), "the old runtime stays beside the new one"
        assert (home / "Native/luajit-boot.enable").read_bytes() == (marker + "\n").encode(), "LuaJIT does not name this release's runtime"
        shared = [m for m in mods if m in before]
        unchanged = sum(1 for m in shared for n, d in mods[m].items() if n in before[m] and (old_stage / m / n).read_bytes() == d)
        gone = sum(len(before[m] - set(mods[m])) for m in shared)
        aside = [m for m in variant["sets_aside"] if m in before]
        want = "Super LiberTEA - LE %s mods: %d written, %d in place" % (version, total - unchanged, unchanged)
        want += ", %d removed" % gone if gone else ""
        want += "; set aside: " + aside_text(aside[0]) if aside else ""
        check("%s: the mods" % label, line, want)
        for m in aside:
            assert aside_text(m) in line, (m, line)
        if stale:
            assert line.endswith("; LuaJIT switch: %s runtime -> %s" % (stale[0]["from_release"], marker)), line
        else:
            assert "LuaJIT switch" not in line
        assert "left alone" not in line and "problems" not in line and (gone or "removed" not in line)
        same()
        for m in shared:
            left = {p.relative_to(home / "Mods" / m).as_posix() for p in (home / "Mods" / m).rglob("*") if p.is_file()}
            assert left == set(mods[m]), (m, sorted(left ^ set(mods[m]))[:5])
        for m in aside:
            assert not (home / "Mods" / m).exists() and not (home / "SuperLiberTEA" / (m + ".txt")).exists()
            (backup,) = (home / "Backups").glob(m + "-superlibertea-*")
            assert {p.relative_to(backup).as_posix() for p in backup.rglob("*") if p.is_file()} == before[m]
        for m in mods:
            assert (home / "SuperLiberTEA" / (m + ".txt")).read_text().startswith("release\t%s\n" % version), m
        lll, line = start()
        check("... next start", line, "mods: 0 written, %d in place" % total)
        check("... next start: LLL", lll, "files: 0 written, 7 in place")
        assert "set aside" not in line and "left alone" not in line and "removed" not in line and "LuaJIT switch" not in line

    # From the published 1.0.4 (game build 26251122), with each of its DBF choices.
    old = json.loads((LINE_104 / "RECEIPT.json").read_text())
    assert old["version"] == "1.0.4" and old["game_build"] == "26251122" and list(old["variants"]) == ["modular", "r46"]
    for choice in old["variants"]:
        blocks = (LINE_104 / "out" / "work" / ("install-blocks-%s.lua" % choice)).read_bytes()
        published(blocks, old, choice)
        upgrade("1.0.4 (%s)" % choice, blocks, old, choice, LINE_104 / "out" / "stage")

    # From the published 1.0.5 (26568081, DBF Modular only) and 1.0.6 (26568081, both DBF choices): their receipts'
    # zips are the published assets, and each staged mod is its published separate zip's folder, byte for byte.
    for old_version, receipt_file, folder, stage_dir, blocks_dir in (
            ("1.0.5", "RECEIPT-1.0.5.json", LINE_106 / "out", LINE_106 / "out" / "released" / "1.0.5" / "stage", LINE_106 / "out" / "released" / "1.0.5"),
            ("1.0.6", "RECEIPT.json", LINE_106 / "out", LINE_106 / "out" / "stage", LINE_106 / "out" / "work")):
        old = json.loads((LINE_106 / receipt_file).read_text())
        assert old["version"] == old_version and old["game_build"] == "26568081"
        checked = 0
        for mod, rel, data in released_zips(old, folder):
            assert (stage_dir / mod / rel).read_bytes() == data, (old_version, mod, rel)
            checked += 1
        for mod, row in old["mods"].items():
            assert len([q for q in (stage_dir / mod).rglob("*") if q.is_file()]) == row["files"], (old_version, mod)
        assert checked == sum(r["files"] for r in old["mods"].values()), (old_version, checked)
        print("%40s %s: %d staged files = the published zips" % ("", old_version, checked))
        for choice in old["variants"]:
            blocks = (blocks_dir / ("install-blocks-%s.lua" % choice)).read_bytes()
            published(blocks, old, choice)
            upgrade("%s (%s)" % (old_version, choice), blocks, old, choice, stage_dir)
    # From the published 1.1.0 (26926980, the same LLL release; Gadget Kit LE le.1 without the Unlocks page): its
    # receipt, zips, staged mods and install blocks were kept in out/released/1.1.0 before this release was built.
    rel = HERE / "out" / "released" / "1.1.0"
    old = json.loads((rel / "RECEIPT.json").read_text())
    assert old["version"] == "1.1.0" and old["game_build"] == "26926980" and list(old["variants"]) == ["modular"]
    sums = dict(reversed(line.split(None, 1)) for line in (rel / "SHA256SUMS.txt").read_text().splitlines())
    assert sums["Super-LiberTEA-LE-1.1.0-26926980.zip"] == old["zip_sha256"] == PUBLISHED_110, "not the published 1.1.0"
    checked = 0
    for name, row in old["separate"].items():
        assert hashlib.sha256((rel / name).read_bytes()).hexdigest() == row["sha256"] == sums[name], name
        with zipfile.ZipFile(rel / name) as z:
            for info in z.infolist():
                mod, _, path = info.filename.partition("/")
                if path and mod in old["mods"] and not info.is_dir():
                    assert (rel / "stage" / mod / path).read_bytes() == z.read(info), (mod, path)
                    checked += 1
    assert checked == sum(r["files"] for r in old["mods"].values()), checked
    print("%40s 1.1.0: %d staged files = the published zips" % ("", checked))
    blocks = (rel / "install-blocks.lua").read_bytes()
    published(blocks, old, "modular")
    old_stage = rel / "stage"
    gadget_old = json.loads((old_stage / "goose_temporary_unlocks/manifest.json").read_text())
    assert gadget_old["version"].endswith("-le.1") and old["mods"]["goose_temporary_unlocks"]["version"] == gadget_old["version"]
    shutil.rmtree(home.parent, ignore_errors=True)
    (tools / "blocks.lua").write_bytes(blocks)
    lll, line = start()
    before = {m: {p.relative_to(old_stage / m).as_posix() for p in (old_stage / m).rglob("*") if p.is_file()} for m in old["variants"]["modular"]["mods"]}
    check("1.1.0: its own start", line, "Super LiberTEA - LE 1.1.0 mods: %d written, 0 in place" % sum(map(len, before.values())))
    assert "set aside" not in line and "left alone" not in line and "problems" not in line
    (tools / "blocks.lua").write_bytes(blocks_now)
    lll, line = start()
    check("upgrade from 1.1.0: LLL", lll, "%s files: 0 written, 7 in place" % lll_release)
    # Only Gadget Kit LE changes: le.1 -> le.2 (its main.lua, mcm.lua and manifest, and the Unlocks page's modules).
    changed = {m: sorted(n for n, d in mods[m].items() if n not in before.get(m, ()) or (old_stage / m / n).read_bytes() != d) for m in mods}
    assert set(m for m, names in changed.items() if names) == {"goose_temporary_unlocks"}, {m: n for m, n in changed.items() if n}
    added = sorted(set(mods["goose_temporary_unlocks"]) - before["goose_temporary_unlocks"])
    assert added == sorted(["src/core.lua", "src/controller.lua", "src/freezes.lua", "src/passive_ai.lua", "src/extraction.lua",
                            "src/equipment.lua", "src/equipment_backend.lua"]), added
    assert {"main.lua", "src/mcm.lua", "manifest.json"} <= set(changed["goose_temporary_unlocks"])
    assert not before["goose_temporary_unlocks"] - set(mods["goose_temporary_unlocks"]), "le.2 keeps every le.1 file"
    n = len(changed["goose_temporary_unlocks"])
    check("upgrade from 1.1.0: the mods", line, "Super LiberTEA - LE %s mods: %d written, %d in place" % (version, n, total - n))
    assert "removed" not in line and "set aside" not in line and "left alone" not in line and "LuaJIT switch" not in line and "problems" not in line
    same()
    manifest = json.loads((home / "Mods/goose_temporary_unlocks/manifest.json").read_text())
    assert manifest["version"].endswith("-le.2") and "src/controller.lua" in manifest["lll"]["modules"], manifest["version"]
    for m in mods:
        assert (home / "SuperLiberTEA" / (m + ".txt")).read_text().startswith("release\t%s\n" % version), m
    lll, line = start()
    check("... next start", line, "mods: 0 written, %d in place" % total)
    assert "set aside" not in line and "left alone" not in line and "removed" not in line
    # A LuaJIT switch set by hand after 1.0.4 ("off", or another runtime name) is never moved.
    for hand in (b"off\n", b"hd2_luajit_runtime_capture.dll\n"):
        shutil.rmtree(home.parent, ignore_errors=True)
        (tools / "blocks.lua").write_bytes((LINE_104 / "out" / "work" / "install-blocks-modular.lua").read_bytes())
        start()
        (home / "Native/luajit-boot.enable").write_bytes(hand)
        (tools / "blocks.lua").write_bytes(blocks_now)
        _, line = start()
        check("1.0.4 with the switch set to %s" % hand.decode().strip(), line, "Super LiberTEA - LE %s mods:" % version)
        assert "LuaJIT switch" not in line and (home / "Native/luajit-boot.enable").read_bytes() == hand, line
    print("all cases pass")


if __name__ == "__main__":
    main()
