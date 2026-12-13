"""Build LLL's boot patch for 27243501 (no game build pins): the Lua 5.1 (PUC) fallback with the LuaJIT handoff, staged only.

Derived from builds/26926980/lll/build_lll_boot.py; the toolchain check now reproduces the deployed 26926980 package.

Same composition as the deployed 26568081 package (../../26568081/lll/build_lll_boot.py): LLL
tools/build_steam_release.source() with the stock boot, the helper pipe and the native helper names,
prologue.lua in front, compiled by the 32-bit stock Lua 5.1.4 under LLL's chunk name, packed into LLL's
single-resource archive. The drop-in puts dropin_install.lua (rendered with the five native files) in front.

Toolchain check first, in work/toolchain-check/ (nothing of the old build is written):
  1. LLL commit 1cd9948 (exported with git archive from the new checkout's repository, so the check does not
     depend on the working tree) composes the deployed Lua 5.1 source (6be284a8...),
  2. it compiles to the 26568081 plain patch (36a1c1fa...),
  3. with the 26568081 native files and runtime d6c1aec3 it gives the deployed drop-in (425edeb2...), byte for
     byte equal to the patch in the Arsenal library folder LLL-R38-LuaJIT-26568081 (deployed as patch_101).
--check stops there.
Then the same steps for 26926980 from the LLL checkout with the new native files (native/, service/, launcher/).
The plain patch needs no runtime. The full drop-in embeds the LuaJIT runtime DLL, so it is built only with
--runtime <dll> (the coordinator's 26926980 runtime). Without it the drop-in is the Lua 5.1 interim: the same
boot with the four native files that exist today (cffi, nativeinfo, service, launcher) in front, and an install
block that never touches Native/luajit-boot.enable (so a staged capture DLL or an old runtime name stays; either
declines and LLL runs in Lua 5.1).
LLL's release label stays R38-26251122-luajit.1 (War Journalist gates on that exact string); the package name,
shown in LLL-files.log, is --release (default R38-26926980-luajit.1 with a runtime, R38-26926980-puc.1 without).
Output: package/ (plain patch: LLL finds its native files in LOCALAPPDATA/LLL/Helldivers2), work/, RECEIPT.json;
without a runtime package-dropin-puc/ and RECEIPT-DROPIN-PUC.json; with one package-dropin/ and RECEIPT-DROPIN.json.
  python3 -I build_lll_boot.py [--check] [--runtime <runtime dll>] [--release <name>] [--lll <checkout>]
"""
import argparse, hashlib, importlib.util, io, json, re, shutil, struct, subprocess, sys, tarfile
from pathlib import Path

HERE = Path(__file__).resolve().parent
BUILDS = HERE.parent.parent
BUILD_ID, OLD_ID = "27243501", "26926980"
OLD = BUILDS / OLD_ID
DEPS = "/home/goose/Documents/Codex/2026-10-22/a-2/work/ffi-comparison/python-deps"   # lz4 for LLL's tools
MAIN = Path("/home/goose/Documents/ChatGPT/Linux HD2/runtime-modules/boot-handoff")   # read only: lua32, prologue, original archive
LUA32 = MAIN / "tools" / "lua32"
ORIGINAL = MAIN / "original" / "9ba626afa44a3aa3.patch_0"
ORIGINAL_SHA = "8c63e0c9b8d39711c49d4c1ddd0021a6994a25ed68a458035d05db8877b25423"
PROLOGUE_SHA = "3aad53105c0c383524bc898956de5e2eb41213d178388e6f3acf2ef9eecae376"
OLD_COMMIT = "e44a94c3f4bbbbe3d0ae9ed2ad76be240bb257ad"                 # indev/lll-26926980: built the deployed package
NEW_LLL = Path("/home/goose/Worktrees/linux-hd2/lll-27243501")          # indev/lll-27243501
OLD_RUNTIME = OLD / "runtime" / "out" / "cand" / "hd2_lua_environment.dll"
DEPLOYED = Path.home() / ".config/hd2arsenal/mods/LLL-R38-LuaJIT-26926980/LLL-R38/9ba626afa44a3aa3.patch_0"
OLD_SOURCE_SHA = "8f6d3c523d779b8571f367ea19d5840bdc6ea3b9ed3abc87312774789529e29d"
OLD_PLAIN_SHA = "3f7e864df00ceb7797622f474829b1329d063f63c7541e23f21db624765e8832"
OLD_DROPIN_SHA = "466b654a824cd6c76a013d2fadb76d4261fe9bf832c50a5b70daef78efde8992"
OLD_RELEASE = "R38-26926980-luajit.1"
# The deployed 26926980 drop-in switched these once (its receipt's "upgrade" list).
OLD_UPGRADES = [("R38-26568081-luajit.1", "hd2_luajit_runtime_d6c1aec33706b30e.dll"), ("R38-26926980-puc.1", "hd2_luajit_runtime_d6c1aec33706b30e.dll")]
PUBLIC_UPGRADES = [("R38-26251122-luajit.2", "hd2_luajit_runtime_9a596e2f766ff92c.dll"),
                   ("R38-26251122-luajit.1", "hd2_luajit_runtime_8a19f22d787b667c.dll")]
PUC_RELEASE = "R38-26926980-puc.1"                                      # the 26926980 interim (only its upgrade line is rendered)
PIPE = "lll_steam_05052a2fb04dbddc81b8070f45f2ae53"
LABEL = "R38-26251122-luajit.1"
ARCHIVE = "9ba626afa44a3aa3.patch_0"
CHUNK_NAME = "@native-font-repair"
BOOT, LUA = 0xf476df93691895fa, 0xa14e8dfa2cd117e2
UPGRADE = ("    -- %(old)s named its runtime here; this release's first start after it names %(new)s instead.\n"
           "    if slurp(base..'Native/luajit-boot.enable')=='%(marker)s\\n' and (slurp(base..'Logs/LLL-files.log') or '')"
           ":find(' %(old)s files: ',1,true) then os.remove(base..'Native/luajit-boot.enable') end\n")
# The interim never writes the switch: a name it leaves behind is the 26568081 runtime's.
UPGRADE_INTERIM = UPGRADE.replace("%(old)s named its runtime here; this release's first start after it names %(new)s instead.",
                                  "%(old)s (Lua 5.1 interim) left the 26568081 runtime's name here; the first start after it names %(new)s instead.")
assert UPGRADE_INTERIM != UPGRADE and UPGRADE_INTERIM.count("\n") == UPGRADE.count("\n")
MARKER_LINE = ("@UPGRADE@    if exists(base..'Native/luajit-boot.enable') then kept=kept+1 else "
               "put('Native/luajit-boot.enable','@RUNTIME@\\n') end\n")
PUC_LINE = "    -- This package carries no LuaJIT runtime: Native/luajit-boot.enable is left exactly as it is.\n"
DUMP = ("local src,name,out=...\nlocal f=assert(io.open(src,'rb'));local s=f:read('*a');f:close()\n"
        "local fn=assert(loadstring(s,name))\nlocal o=assert(io.open(out,'wb'));o:write(string.dump(fn));o:close()\n")


def sha(b):
    return hashlib.sha256(b).hexdigest()


def export(repo, commit, target):
    """git archive <commit> of the LLL tree into target (tools/, src/, steam-build.json only)."""
    shutil.rmtree(target, ignore_errors=True)
    target.mkdir(parents=True)
    data = subprocess.run(["git", "-C", str(repo), "archive", commit, "tools", "src", "steam-build.json"], check=True, capture_output=True).stdout
    with tarfile.open(fileobj=io.BytesIO(data)) as tar:
        tar.extractall(target, filter="data")
    return target


def compose(root, stock, params):
    """root's tools/build_steam_release.source(), with that checkout's own tool modules."""
    sys.path[:0] = [str(root / "tools"), DEPS]
    try:
        for name in [n for n in list(sys.modules) if n in ("build", "build_steam_release", "build_steam_probe", "steam_resources", "archive", "steam_launcher", "lua51_chunk")]:
            del sys.modules[name]
        spec = importlib.util.spec_from_file_location("build_steam_release", root / "tools" / "build_steam_release.py")
        module = importlib.util.module_from_spec(spec)
        spec.loader.exec_module(module)
        return module.source(b"\0" * 8 + stock, PIPE, **params)
    finally:
        del sys.path[:2]


def dump(source, out):
    """string.dump under the 32-bit stock Lua 5.1.4 (same script as boot-handoff/build_boot_patch.dump)."""
    script = out.parent / "dump.lua"
    script.write_text(DUMP)
    subprocess.run([str(LUA32), str(script), str(source), CHUNK_NAME, str(out)], check=True)
    return out.read_bytes()


def archive(original, chunk):
    """boot-handoff/build_boot_patch.archive: LLL's single-resource archive with only the body and sizes changed."""
    magic, types, count = struct.unpack_from("<III", original)
    assert magic == 0xf0000011 and types == 1 and count == 1
    e = list(struct.unpack_from("<7Q6I", original, 104))
    assert e[0] == BOOT and e[1] == LUA and e[2] == 0xc0
    length, kind = struct.unpack_from("<II", original, e[2])
    assert kind == 1 and length == e[7] - 8 and struct.unpack_from("<I", original, 32)[0] == len(original)
    assert chunk[:12] == original[e[2] + 8:e[2] + 20], "bytecode header differs from the game ABI"
    body = struct.pack("<II", len(chunk), kind) + chunk
    total = e[2] + len(body)
    total += (-total) % 16
    out = bytearray(original[:e[2]])
    struct.pack_into("<I", out, 32, total)
    e[7] = len(body)
    struct.pack_into("<7Q6I", out, 104, *e)
    out += body
    return bytes(out) + b"\0" * (total - len(out))


def literal(data):
    # Same encoding as LLL tools/build_steam_release.literal().
    return '"' + "".join("\\%03d" % value for value in data) + '"'


def hashed(prefix, data, suffix):
    return "%s_%s%s" % (prefix, sha(data)[:16], suffix)


def native_set(root, runtime=None):
    """The native files as LOCALAPPDATA/LLL/Helldivers2-relative names; every name carries its own hash.
    Four without a runtime (cffi, nativeinfo, service, launcher), five with it."""
    files = {}
    for sub in ("Native", "Service"):
        for path in sorted((root / sub).iterdir()):
            data = path.read_bytes()
            assert path.stem.split("_")[-1] == sha(data)[:16], path.name
            files["%s/%s" % (sub, path.name)] = data
    marker = None
    if runtime is not None:
        data = runtime.read_bytes()
        marker = hashed("hd2_luajit_runtime", data, ".dll")
        files["Native/" + marker] = data
    assert len(files) == (5 if runtime is not None else 4), sorted(files)
    return dict(sorted(files.items())), marker


def params_for(files):
    pick = lambda prefix: next(n.split("/")[1] for n in files if n.split("/")[1].startswith(prefix))  # noqa: E731
    return dict(release_label=LABEL, cffi_name=pick("hd2_cffi_"), launcher_name=pick("lll_steam_launcher_"), nativeinfo_name=pick("hd2_nativeinfo_"))


def render(template, files, marker, release, upgrades):
    """dropin_install.lua with the files in place. upgrades: (release, marker) pairs whose marker is switched once.
    Without a runtime (marker None) the line that writes the LuaJIT switch is taken out and nothing is upgraded."""
    lines = "\n".join("    place(%s,%s)" % (json.dumps(name), literal(data)) for name, data in files.items())
    assert template.count(MARKER_LINE) == 1
    if marker is None:
        template, upgrade, marker = template.replace(MARKER_LINE, PUC_LINE), "", ""
        assert "@RUNTIME@" not in template and "@UPGRADE@" not in template
    else:
        upgrade = "".join((UPGRADE_INTERIM if old == PUC_RELEASE else UPGRADE) % dict(old=old, marker=name, new=marker) for old, name in upgrades)
    out = template.replace("@FILES@", lines).replace("@UPGRADE@", upgrade).replace("@LABEL@", release).replace("@RUNTIME@", marker)
    assert "@" not in out.replace("@native", ""), "unrendered placeholder"
    return out.encode()


def build(work, lll, stock, prologue, original, files, marker, release, upgrades, template):
    """Returns the composed LLL source, the plain patch and the drop-in patch (the Lua 5.1 interim when marker is None)."""
    work.mkdir(parents=True, exist_ok=True)
    source = compose(lll, stock, params_for(files))
    (work / "lll-source.lua").write_bytes(source)
    (work / "boot-source.lua").write_bytes(prologue + source)
    chunk = dump(work / "boot-source.lua", work / "boot.luac")
    result = dict(source=source, chunk=chunk, plain=archive(original, chunk))
    install = render(template, files, marker, release, upgrades)
    (work / "dropin-install.lua").write_bytes(install)
    (work / "dropin-boot-source.lua").write_bytes(install + prologue + source)
    dropin_chunk = dump(work / "dropin-boot-source.lua", work / "dropin-boot.luac")
    for name, data in files.items():
        assert dropin_chunk.count(data) == 1, "%s not embedded once in the chunk" % name
    result.update(install=install, dropin_chunk=dropin_chunk, dropin=archive(original, dropin_chunk))
    return result


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--check", action="store_true", help="toolchain check only: reproduce the deployed 26568081 patch")
    parser.add_argument("--runtime", type=Path, help="the 26926980 LuaJIT runtime DLL; without it only the plain patch is built")
    parser.add_argument("--release", help="package name in LLL-files.log (default: R38-26926980-luajit.1, or %s without a runtime)" % PUC_RELEASE)
    parser.add_argument("--lll", type=Path, default=NEW_LLL)
    args = parser.parse_args()
    args.release = args.release or ("R38-27243501-luajit.1" if args.runtime else "R38-27243501-puc.1")
    assert re.fullmatch(r"[A-Za-z0-9][A-Za-z0-9._-]{0,95}", args.release)
    assert args.runtime or args.release != "R38-27243501-luajit.1", "the luajit release name needs --runtime"
    new_build = json.loads((HERE.parent / "BUILD.json").read_text())
    old_build = json.loads((OLD / "BUILD.json").read_text())
    assert new_build["build_id"] == BUILD_ID and old_build["build_id"] == OLD_ID
    extracted = (HERE.parent / "stock" / "startup-f476df93691895fa.bin").read_bytes()
    assert sha(extracted) == new_build["extra_pins"]["stock_startup_sha256"] == old_build["extra_pins"]["stock_startup_sha256"], \
        "the stock startup changed: the embedded stock boot must be re-extracted"
    stock = extracted[8:]   # the resource body after its 8-byte header, as LLL embeds it
    original = ORIGINAL.read_bytes()
    assert sha(original) == ORIGINAL_SHA
    prologue = (MAIN / "prologue.lua").read_bytes()
    assert sha(prologue) == PROLOGUE_SHA, "prologue.lua changed since the live build"
    old_template = (OLD / "lll" / "dropin_install.lua").read_text()
    template = (HERE / "dropin_install.lua").read_text()
    assert template == old_template, "dropin_install.lua differs from the deployed release's"

    # 1. Toolchain: LLL e44a94c and the 26926980 inputs give the deployed patches byte for byte.
    check = HERE / "work" / "toolchain-check"
    old_lll = export(args.lll, OLD_COMMIT, check / ("lll-" + OLD_COMMIT[:7]))
    old_files, old_marker = native_set(OLD / "lll" / "native", OLD_RUNTIME)
    old = build(check, old_lll, stock, prologue, original, old_files, old_marker, OLD_RELEASE, OLD_UPGRADES, old_template)
    assert sha(old["source"]) == OLD_SOURCE_SHA, "LLL %s no longer composes the deployed LLL source" % OLD_COMMIT[:7]
    assert sha(old["plain"]) == OLD_PLAIN_SHA == sha((OLD / "lll" / "package" / ARCHIVE).read_bytes()), "26568081 plain patch not reproduced"
    assert old["dropin"] == DEPLOYED.read_bytes() and sha(old["dropin"]) == OLD_DROPIN_SHA, "deployed drop-in patch not reproduced"
    toolchain = {"lll_commit": OLD_COMMIT, "lll_export": str(old_lll), "lll_source_reproduced": OLD_SOURCE_SHA,
                 "plain_patch_reproduced": OLD_PLAIN_SHA, "deployed_dropin_patch_reproduced": OLD_DROPIN_SHA,
                 "deployed_patch": str(DEPLOYED), "old_runtime": old_marker, "lua32_sha256": sha(LUA32.read_bytes())}
    if args.check:
        (HERE / "TOOLCHAIN-CHECK.json").write_text(json.dumps(toolchain, indent=1) + "\n")
        print(json.dumps(toolchain, indent=1))
        return

    # 2. 27243501.
    for sub, src in (("Service", HERE / "service" / (HERE / "service" / "service.txt").read_text().strip()),
                     ("Service", HERE / "launcher" / (HERE / "launcher" / "launcher.txt").read_text().strip())):
        target = HERE / "native" / sub / src.name
        if not target.exists() or target.read_bytes() != src.read_bytes():
            target.parent.mkdir(parents=True, exist_ok=True)
            target.write_bytes(src.read_bytes())
    files, marker = native_set(HERE / "native", args.runtime)
    launcher = json.loads((HERE / "launcher" / "launcher-build.json").read_text())
    service = next(n for n in files if n.startswith("Service/lll_steam_service_"))
    assert launcher["helper_sha256"] == sha(files[service]) and "Service/" + launcher["launcher"] in files, "launcher was built for another service"
    exe_sha, game_sha = (new_build["binaries"][k]["sha256"] for k in ("bin/helldivers2.exe", "data/game/game.dll"))
    if marker:
        runtime = files["Native/" + marker]
        assert LABEL.encode() in runtime, "runtime does not embed LLL %s" % LABEL
        # No build pin in the runtime: no game file hash of either build; its service proves the stock startup.
        for b in (new_build, old_build):
            for k in ("bin/helldivers2.exe", "data/game/game.dll"):
                assert b["binaries"][k]["sha256"].encode() not in runtime, "runtime carries the %s %s hash" % (b["build_id"], k)
        assert new_build["extra_pins"]["stock_startup_sha256"].encode() in runtime, "runtime's service lacks the stock startup proof"
    # A luajit-boot.enable that still names the 26568081 runtime is switched once, whether the last start was the
    # 26568081 package or this build's Lua 5.1 interim (LLL-files.log is rewritten at every start).
    # The public releases on GitHub (HWG90/LLL) are 26251122's luajit.1 and luajit.2: a player coming from either goes
    # straight to this package, so their markers are switched the same way (each only after its own files log line).
    upgrades = [(OLD_RELEASE, old_marker)] + OLD_UPGRADES + PUBLIC_UPGRADES
    new = build(HERE / "work", args.lll, stock, prologue, original, files, marker, args.release, upgrades, template)
    source = new["source"]
    game = new_build["binaries"]["data/game/game.dll"]
    old_game = old_build["binaries"]["data/game/game.dll"]
    gone = [old_build["binaries"][k]["sha256"] for k in ("bin/helldivers2.exe", "data/game/game.dll")]
    gone += [old_game["timestamp"], old_game["checksum"], old_game["size_of_image"]]
    gone += [n.split("/")[1] for n in old_files if "runtime" not in n]
    for value in gone:
        assert value.encode() not in source, "26568081 value left in the composed source: %s" % value
    # No build pin: neither build's file hashes or game.dll header values are in the source.
    for value in (exe_sha, game_sha, game["timestamp"], game["checksum"]):
        assert value.encode() not in source and value[2:].upper().encode() not in source, "build pin in the composed source: %s" % value
    assert b"not pinned (checked on 27243501)" in source
    assert source.count(('release="%s"' % LABEL).encode()) == 1, "release label not in the composed source"
    dropin_folder, dropin_receipt = ("package-dropin", "RECEIPT-DROPIN.json") if marker else ("package-dropin-puc", "RECEIPT-DROPIN-PUC.json")
    outputs = [("package", new["plain"]), (dropin_folder, new["dropin"])]
    for folder, patch in outputs:
        (HERE / folder).mkdir(exist_ok=True)
        (HERE / folder / ARCHIVE).write_bytes(patch)
        for suffix in (".gpu_resources", ".stream"):
            (HERE / folder / (ARCHIVE + suffix)).write_bytes(b"")
    commit = subprocess.run(["git", "-C", str(args.lll), "rev-parse", "HEAD"], check=True, capture_output=True, text=True).stdout.strip()
    dirty = subprocess.run(["git", "-C", str(args.lll), "status", "--porcelain"], check=True, capture_output=True, text=True).stdout.strip()
    natives = {n.split("/")[1]: sha(d) for n, d in files.items() if marker is None or n != "Native/" + marker}
    receipt = {"purpose": "LLL on PUC for 27243501 (no game build pins) with the LuaJIT handoff in front, staged only", "release_label": LABEL,
               "toolchain_check": toolchain,
               "lll_checkout": str(args.lll), "lll_commit": commit, "lll_checkout_clean": not dirty,
               "lll_source_sha256": sha(source), "lll_source_bytes": len(source), "prologue_sha256": sha(prologue),
               "boot_chunk_sha256": sha(new["chunk"]), "patch_sha256": sha(new["plain"]), "patch_bytes": len(new["plain"]),
               "native": natives, "pipe": PIPE, "stock_startup_sha256": sha(extracted)}
    (HERE / "RECEIPT.json").write_text(json.dumps(receipt, indent=1) + "\n")
    dropin = {"release": args.release, "mode": "luajit" if marker else "puc-interim",
              "purpose": "Arsenal drop-in: the plain boot patch (%s) with the native files in front" % sha(new["plain"])[:16]
                         + ("" if marker else "; Lua 5.1 interim, no LuaJIT runtime inside"),
              "release_label": LABEL, "install_block_sha256": sha(new["install"]), "prologue_sha256": sha(prologue),
              "lll_source_sha256": sha(source), "boot_chunk_sha256": sha(new["dropin_chunk"]), "patch_sha256": sha(new["dropin"]),
              "patch_bytes": len(new["dropin"]), "files": {n: sha(d) for n, d in files.items()}, "marker": marker,
              "runtime_source": str(args.runtime) if marker else None, "same_lll_and_prologue_as": sha(new["plain"]),
              "upgrade": [{"from_release": old, "from_marker": name} for old, name in upgrades] if marker else []}
    (HERE / dropin_receipt).write_text(json.dumps(dropin, indent=1) + "\n")
    if marker:
        # The full drop-in replaces the interim: one package folder, one receipt that build_arsenal_package.py reads.
        (HERE / "RECEIPT-DROPIN-PUC.json").unlink(missing_ok=True)
        shutil.rmtree(HERE / "package-dropin-puc", ignore_errors=True)
    else:
        (HERE / "RECEIPT-DROPIN.json").unlink(missing_ok=True)     # a full receipt from an earlier run no longer matches
        shutil.rmtree(HERE / "package-dropin", ignore_errors=True)
    print(json.dumps({"RECEIPT": receipt, dropin_receipt[:-5]: dropin}, indent=1))


if __name__ == "__main__":
    main()
