"""Assemble the HD2 Arsenal library folder for LLL on 27243501 (same layout as LLL-R38-LuaJIT-26926980).

Two modes, taken from what build_lll_boot.py produced:
  luajit       RECEIPT-DROPIN.json + package-dropin/: the boot patch with the LuaJIT runtime and the four native
               files inside. Needs the 27243501 runtime DLL: pass it with --runtime and this script runs
               build_lll_boot.py --runtime first.
  puc-interim  RECEIPT-DROPIN-PUC.json + package-dropin-puc/: the same boot with only cffi, nativeinfo, the Steam
               service and its launcher inside. LLL runs in the game's Lua 5.1; Native/luajit-boot.enable is never
               written or changed. This is what exists while the runtime is not built.
Contents: manifest.json, icon.png, README.txt, LICENSES/, FILES-SHA256.txt and the option folder LLL-R38 with the
drop-in boot patch (checked against its receipt) plus the readable boot source as f476df93691895fa.lua (for
Arsenal's Lua scan; not part of FILES-SHA256.txt, as in the deployed folder). Always written to arsenal/<folder>/
here. --library also copies it to ~/.config/hd2arsenal/mods/<folder>: a new folder only; an existing folder with
other content is refused unless --replace (the interim is replaced by the luajit package that way). The
26926980 folder is only read (icon). hd2a_data.json is register_lll.py's job, with Arsenal closed.
  python3 -I build_arsenal_package.py [--runtime <runtime dll>] [--library] [--replace]
"""
import argparse, hashlib, json, shutil, subprocess, sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
LIBRARY = Path.home() / ".config/hd2arsenal/mods"
DEPLOYED = LIBRARY / "LLL-R38-LuaJIT-26926980"     # icon only; never written: it is the rollback
FOLDER = "LLL-R38-LuaJIT-27243501"
GUID = "a6b2d1f0-27243501-4c4c-8c50-554300000001"
OPTION, ARCHIVE = "LLL-R38", "9ba626afa44a3aa3.patch_0"
BUILD, OLD_BUILD = "27243501", "26926980"
OLD_FOLDER = "LLL-R38-LuaJIT-26926980"

README_LUAJIT = """Live Lua Loader R38 - LuaJIT (Steam build %(build)s)            package %(release)s

LINUX / PROTON ONLY. IT WILL NOT WORK ON NATIVE WINDOWS (system error 577 for the runtime and cffi DLLs).

WHAT THIS IS
LLL's boot patch hands the game's Lua 5.1 VM over to a LuaJIT 2.1 runtime at startup. The stock scripts,
LLL and your mods then run in LuaJIT with JIT, ffi and bit. The runtime serves LLL's Steam helper inside
the game, so in LuaJIT mode no helper process runs and LLL opens no cffi or nativeinfo DLL. If the runtime
declines, LLL runs in the game's own Lua 5.1 with its cffi DLL and the external Steam helper.
LLL still reports its release as %(label)s (War Journalist checks that name); only the
package and the game build are new.

INSTALL
In HD2 Arsenal disable any other Live Lua Loader, enable "%(option)s", keep it last in the
load order, then Purge / Deploy. The boot patch is read when the game starts, so it takes effect at the next start.

WHAT THE BOOT WRITES
The patch carries LLL's native files and puts them in %%LOCALAPPDATA%%\\LLL\\Helldivers2 (inside the game's
Proton prefix) when they are missing or damaged:
%(files)s
and, only if absent, Native\\luajit-boot.enable (the LuaJIT switch, naming the runtime) and
Service\\game-root.txt (the game folder, for the helper).
Coming from an earlier R38 LuaJIT package, the first start switches a luajit-boot.enable that still names
that package's runtime to the new one, once; "off", any other name and a later rollback are kept:
%(upgrades)s
Every start records the outcome in LLL\\Helldivers2\\Logs\\LLL-files.log, for example
  %(release)s files: 0 written, %(count)d in place
LuaJITBoot.log in the same folder shows "handoff complete"; Steam\\inprocess.log shows "Stock startup script
verified" (no game build pin). The first line of LiveLuaLoader.log names %(label)s.

ROLLBACK
- LuaJIT off, LLL on: replace the contents of Native\\luajit-boot.enable with the word off, and restart.
  LLL then runs in Lua 5.1 with the same mods. Deleting the file does not work: the next start writes it again.
- Remove: disable the mod in Arsenal, Purge / Deploy, then delete the files listed above.
- Game build %(old_build)s: use the %(old_folder)s package; its files stay installed side by side.

KNOWN LIMITS
- Built and tested on Steam build %(build)s (Update 8.0.1). There is no game build pin: LLL's Steam service
  checks the stock startup script, cffi checks each binding's code, the HUD font checks the code that loads
  it, and the runtime checks the code of each port. When a game update changes one of those, that part
  declines and says so in its log instead of running on unknown code.

FILES
FILES-SHA256.txt lists this folder. LICENSES/ holds the notices for LuaJIT, cffi-lua, libffi, Lua 5.1.4,
the Bingus Shared Loader helpers and this package.
"""

README_PUC = """Live Lua Loader R38 - Lua 5.1 interim (Steam build %(build)s)            package %(release)s

LINUX / PROTON ONLY.

WHAT THIS IS
The interim package for Steam build %(build)s: LLL's boot patch for this build WITHOUT a LuaJIT runtime
inside, because the runtime for this build is not part of it yet. LLL and your mods run in the game's own
Lua 5.1, with LLL's cffi DLL and the external Steam helper. Mods written for LuaJIT may not load until
the LuaJIT package (same folder, built with the runtime) replaces this one.
LLL still reports its release as %(label)s (War Journalist checks that name).

INSTALL
In HD2 Arsenal disable any other Live Lua Loader, enable "%(option)s", keep it last in the
load order, then Purge / Deploy. The boot patch is read when the game starts, so it takes effect at the next start.

WHAT THE BOOT WRITES
The patch carries LLL's native files and puts them in %%LOCALAPPDATA%%\\LLL\\Helldivers2 (inside the game's
Proton prefix) when they are missing or damaged:
%(files)s
and, only if absent, Service\\game-root.txt (the game folder, for the helper).
Native\\luajit-boot.enable is never written or changed by this package. The boot still reads it: if it
names a runtime DLL that is present, the boot offers the handoff to it; a runtime built for another game
build declines and LLL continues in Lua 5.1. Put the word off in the file to skip the attempt.
Every start records the outcome in LLL\\Helldivers2\\Logs\\LLL-files.log, for example
  %(release)s files: 0 written, %(count)d in place
Steam\\service.log shows "Stock startup script verified". The first line of LiveLuaLoader.log names
%(label)s.

ROLLBACK
- Remove: disable the mod in Arsenal, Purge / Deploy, then delete the files listed above.
- Game build %(old_build)s: use the %(old_folder)s package; its files stay installed side by side.

KNOWN LIMITS
- Steam build %(build)s only. LLL's Steam helper checks the game's exe and game.dll and refuses any other
  build; LLL then reports the build as unsupported.
- No LuaJIT: no JIT, and ffi is LLL's cffi DLL.

FILES
FILES-SHA256.txt lists this folder. LICENSES/ holds the notices for cffi-lua, libffi, Lua 5.1.4, the
Bingus Shared Loader helpers and this package.
"""

LUAJIT_NOTICES = """LLL R38 LUAJIT - CONTENTS AND PROVENANCE

The boot patch carries five Windows-format binaries, written to LOCALAPPDATA/LLL/Helldivers2 at boot: the
LuaJIT VM runtime, the cffi and nativeinfo DLLs, LLL's Steam service and its launcher.

The LuaJIT VM runtime (Native/%(marker)s) statically links LuaJIT 2.1
(commit a4c064539ea931274d407e1249b4bb575424a0f4, the library LuaJIT Live 1 used), MIT licence: see
LuaJIT-COPYRIGHT.txt. It compiles in LLL's native/steam_inproc.c, steam_pointer.c and steam_keyboard.c
(the in-process Steam service). Its own C source is not part of the LLL repository.

For exact-byte translation of the game's stock Lua 5.1 bytecode into LuaJIT, the runtime embeds stock
startup chunks of Steam build %(build)s (original bytecode plus recovered Lua source) and LLL's LuaJIT
build. The boot patch preserves the stock startup script (resource f476df93691895fa, SHA256 with its
envelope %(stock)s) as LLL's Steam builds do. This
required preservation is disclosed; no claim of a licence grant over the game's code or assets is made.

The cffi DLL (hd2_cffi_<hash>.dll) is built from cffi-lua, libffi and Lua 5.1.4 headers: see cffi-lua.txt,
libffi.txt and lua-5.1.4.txt. The native helpers are built from the LLL repository's native/ tree.
LLL itself: see LLL-CONTENTS-NOTICES.txt. No repository-wide open-source licence has been selected.
"""

PUC_NOTICES = """LLL R38 LUA 5.1 INTERIM - CONTENTS AND PROVENANCE

The boot patch carries four Windows-format binaries, written to LOCALAPPDATA/LLL/Helldivers2 at boot: the
cffi and nativeinfo DLLs, LLL's Steam service and its launcher. It carries no LuaJIT runtime.

The boot patch preserves the stock startup script (resource f476df93691895fa, SHA256 with its envelope
%(stock)s) as LLL's Steam builds do. This required
preservation is disclosed; no claim of a licence grant over the game's code or assets is made.

The cffi DLL (hd2_cffi_<hash>.dll) is built from cffi-lua, libffi and Lua 5.1.4 headers: see cffi-lua.txt,
libffi.txt and lua-5.1.4.txt. The native helpers are built from the LLL repository's native/ tree.
LLL itself: see LLL-CONTENTS-NOTICES.txt. No repository-wide open-source licence has been selected.
"""

LLL_NOTICES = """CONTENTS AND PROVENANCE
Live Lua Loader for Steam build %(build)s. Original LLL code by Goose; shared runtime helpers adapted from
CowboyBingus under the included 0BSD notices (BSL-V20-*.txt, BSL-HELPERS-LICENSE.txt). MCM UI primitives
come from this project.
The startup patch preserves the supported game startup bytecode in its wrapper; original envelope SHA256:
%(stock)s. No game executable, game DLL, font
asset, personal setting, log or third-party mod is included.
The Steam service and launcher are Windows-format x64 programs used through Proton.
No repository-wide open-source license has been selected. Source is available at https://github.com/HWG90/LLL.
"""

ROLES = (("hd2_luajit_runtime_", "the LuaJIT runtime, with LLL's Steam service inside"), ("hd2_cffi_", "cffi, for LLL in Lua 5.1"),
         ("hd2_nativeinfo_", "native HUD font helper, for LLL in Lua 5.1"), ("lll_steam_service_", "LLL's Steam helper, for LLL in Lua 5.1"),
         ("lll_steam_launcher_", "starts the helper, for LLL in Lua 5.1"))
MODES = {
    "luajit": dict(receipt="RECEIPT-DROPIN.json", package="package-dropin", readme=README_LUAJIT, extra=2,
                   name="Live Lua Loader R38 - LuaJIT (%s)" % BUILD, option="LuaJIT VM + Live Lua Loader",
                   description="Live Lua Loader with the LuaJIT VM for Steam build %s, Linux/Proton only. "
                               "Writes its native files to %%LOCALAPPDATA%%\\LLL\\Helldivers2 at boot. See README.txt." % BUILD,
                   option_description="Required. LLL's boot patch with its native files; hands off to the LuaJIT "
                                      "runtime, or runs LLL in Lua 5.1 if the runtime declines.",
                   waits=[]),
    "puc-interim": dict(receipt="RECEIPT-DROPIN-PUC.json", package="package-dropin-puc", readme=README_PUC, extra=1,
                        name="Live Lua Loader R38 - Lua 5.1 interim (%s)" % BUILD, option="Live Lua Loader (Lua 5.1 interim)",
                        description="Live Lua Loader for Steam build %s in the game's Lua 5.1, Linux/Proton only: the interim "
                                    "without a LuaJIT runtime. Writes its native files to %%LOCALAPPDATA%%\\LLL\\Helldivers2 at "
                                    "boot. See README.txt." % BUILD,
                        option_description="Required. LLL's boot patch with its cffi, nativeinfo and Steam helper files; "
                                           "LLL runs in Lua 5.1. No LuaJIT runtime inside.",
                        waits=["the 27243501 LuaJIT runtime DLL: rebuild with --runtime <dll> --library --replace; that puts the "
                               "runtime in the boot patch, writes Native/luajit-boot.enable and makes this the LuaJIT package "
                               "(R38-27243501-luajit.1)"]),
}


def sha(b):
    return hashlib.sha256(b).hexdigest()


def tree(root):
    return {str(p.relative_to(root)): sha(p.read_bytes()) for p in sorted(root.rglob("*")) if p.is_file()}


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--runtime", type=Path, help="the 27243501 LuaJIT runtime DLL: build the luajit drop-in first")
    parser.add_argument("--library", action="store_true")
    parser.add_argument("--replace", action="store_true")
    args = parser.parse_args()
    if args.runtime:
        subprocess.run([sys.executable, "-I", str(HERE / "build_lll_boot.py"), "--runtime", str(args.runtime.resolve())],
                       check=True, stdout=subprocess.DEVNULL)
    present = [m for m, v in MODES.items() if (HERE / v["receipt"]).exists()]
    assert len(present) == 1, "run build_lll_boot.py first (exactly one drop-in receipt expected, found %s)" % present
    mode = present[0]
    spec = MODES[mode]
    receipt = json.loads((HERE / "RECEIPT.json").read_text())
    dropin = json.loads((HERE / spec["receipt"]).read_text())
    assert dropin["mode"] == mode and (dropin["marker"] is not None) == (mode == "luajit")
    assert not args.runtime or dropin["runtime_source"] == str(args.runtime.resolve())
    patch = (HERE / spec["package"] / ARCHIVE).read_bytes()
    assert sha(patch) == dropin["patch_sha256"] and dropin["same_lll_and_prologue_as"] == receipt["patch_sha256"]
    assert dropin["lll_source_sha256"] == receipt["lll_source_sha256"] and receipt["lll_checkout_clean"], "LLL checkout was not clean"
    source = (HERE / "work" / "boot-source.lua").read_bytes()
    assert sha(source[-receipt["lll_source_bytes"]:]) == receipt["lll_source_sha256"], "work/boot-source.lua is not this build's"
    lll = Path(receipt["lll_checkout"])
    roles = [(p, r) for p, r in ROLES if any(n.split("/")[1].startswith(p) for n in dropin["files"])]
    names = [n.replace("/", "\\") for prefix, _ in roles for n in dropin["files"] if n.split("/")[1].startswith(prefix)]
    assert len(names) == len(dropin["files"]) == (5 if mode == "luajit" else 4)
    width = max(map(len, names)) + 3
    upgrades = dropin["upgrade"]
    assert bool(upgrades) == (mode == "luajit")
    values = dict(build=BUILD, old_build=OLD_BUILD, old_folder=OLD_FOLDER, release=dropin["release"], label=dropin["release_label"],
                  marker=dropin["marker"], option=spec["option"], count=len(names) + spec["extra"],
                  old_releases=" or ".join(("the Lua 5.1 interim " if u["from_release"].endswith("-puc.1") else "") + u["from_release"] for u in upgrades),
                  upgrades="\n".join("  %s -> %s" % (u["from_release"], u["from_marker"]) for u in upgrades),
                  stock=receipt["stock_startup_sha256"],
                  files="\n".join("  " + n.ljust(width) + role for n, (_, role) in zip(names, roles)))
    readme = spec["readme"] % values
    manifest = {"Version": 1, "Guid": GUID, "Name": spec["name"], "Description": spec["description"], "IconPath": "icon.png",
                "Options": [{"Name": spec["option"], "Include": [OPTION], "Description": spec["option_description"]}]}
    vendor = lll / "native/cffi/vendor"
    files = {"manifest.json": (json.dumps(manifest, indent=2) + "\n").encode(), "icon.png": (DEPLOYED / "icon.png").read_bytes(),
             "README.txt": readme.encode(),
             "LICENSES/cffi-lua.txt": (vendor / "cffi-lua/COPYING.md").read_bytes(),
             "LICENSES/libffi.txt": (vendor / "libffi/LICENSE").read_bytes(),
             "LICENSES/lua-5.1.4.txt": (vendor / "lua-5.1.4/COPYRIGHT").read_bytes(),
             "LICENSES/LLL-CONTENTS-NOTICES.txt": (LLL_NOTICES % values).encode(),
             OPTION + "/" + ARCHIVE: patch, OPTION + "/" + ARCHIVE + ".gpu_resources": b"", OPTION + "/" + ARCHIVE + ".stream": b""}
    if mode == "luajit":
        files["LICENSES/LuaJIT-COPYRIGHT.txt"] = (lll / "docs/LUAJIT-COPYRIGHT.txt").read_bytes()
        files["LICENSES/LLL-R38-LUAJIT-NOTICES.txt"] = (LUAJIT_NOTICES % values).encode()
    else:
        files["LICENSES/LLL-R38-LUA51-INTERIM-NOTICES.txt"] = (PUC_NOTICES % values).encode()
    for name in ("BSL-V20-LICENSE.txt", "BSL-HELPERS-LICENSE.txt", "BSL-V20-PROVENANCE.txt"):
        files["LICENSES/" + name] = (lll / "docs" / name).read_bytes()
    # The old build is named only where it is meant: the old package, its runtime and the rollback line.
    rest = readme.replace(OLD_FOLDER, "").replace("build %s:" % OLD_BUILD, "").replace("the %s runtime" % OLD_BUILD, "")
    for u in upgrades:
        rest = rest.replace(u["from_release"], "")
    assert OLD_BUILD not in rest and "None" not in readme and "%(" not in readme
    files["FILES-SHA256.txt"] = "".join("%s  %s\n" % (sha(v), k) for k, v in sorted(files.items())).encode()
    files[OPTION + "/f476df93691895fa.lua"] = source
    out = HERE / "arsenal" / FOLDER
    shutil.rmtree(out, ignore_errors=True)
    for name, data in files.items():
        (out / name).parent.mkdir(parents=True, exist_ok=True)
        (out / name).write_bytes(data)
    result = {"folder": FOLDER, "mode": mode, "staged": str(out), "manifest_guid": GUID, "manifest_name": spec["name"],
              "option": spec["option"], "release": dropin["release"], "lll_release_label": dropin["release_label"],
              "patch_sha256": dropin["patch_sha256"], "patch_bytes": dropin["patch_bytes"], "marker": dropin["marker"],
              "native_files": dropin["files"], "lll_commit": receipt["lll_commit"], "waits_for": spec["waits"],
              "files": tree(out), "library": None}
    if args.library:
        target = LIBRARY / FOLDER
        assert target.name == FOLDER and target != DEPLOYED
        if target.exists() and tree(target) != tree(out):
            assert args.replace, "%s exists with other content; --replace to overwrite it" % target
            shutil.rmtree(target)
        if not target.exists():
            shutil.copytree(out, target)
        assert tree(target) == tree(out)
        result["library"] = str(target)
    (HERE / "ARSENAL-PACKAGE.json").write_text(json.dumps(result, indent=1) + "\n")
    print(json.dumps(result, indent=1))


if __name__ == "__main__":
    main()
