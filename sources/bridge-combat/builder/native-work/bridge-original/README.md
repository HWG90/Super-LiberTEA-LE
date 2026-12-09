# Bridge Combat, original design, on game 26251122

The user's Bridge Combat 0.1.17 (Windows, LLL, game 6AB3B43F; GooseGadgets `Bridge Combat/terminal-0.1.14`,
released 2026-10-19) rebuilt for Steam build 26251122 with the two support weapons added since. Nothing of the
LuaJIT-era redesign is in it: no admission helper, no aim/fire patches, no startup gate, no per-frame input-owner
checks, no "complete contract" code reads before every call. One module is new, because of what 7.2.0 changed.

## What 7.2.0 changed

The pre-7.2.0 exe (`helldivers2.exe.backup`, 2026-10-18, stamp 6AB382E4, 14.9 MB) is WinLicense-protected
(`.winlice`, `.vm_sec` sections) and its code is readable once loaded. The 7.2.0 exe (26088801 and 26251122,
28.7 MB) imports `preloader.dll`, which maps `bin/runtime.dll`; that runtime keeps each game.dll/exe code page
encrypted (PAGE_NOACCESS) until the first time the game executes it. The original reads a function's prologue
before calling it, so on the ship, before any mission, it cannot check or call: the weapon wheel (six pages), the
support drop (`+0x9c0300`), the ammo pickup page, the stamina bar constructor.

`src/code_warmup.lua` + `src/code_warmup_sites.lua`: for every game.dll page any witness of this tree or of the
DLL sits on (46 pages), one one-byte `ret` on that page, found in the decrypted capture by following the code
from real call and jump targets, with the eight bytes at the site. Once the runtime has observed the ship actor,
`main.lua` steps the warm-up one page per frame: a still-unreadable page is VirtualQuery-checked (committed,
PAGE_NOACCESS, image or mapped), logged, then gets one FFI call to its `ret`; the game's own handler decrypts
the page; the eight bytes are read back and must match. The hotkey waits for the warm-up. No game memory is
written. Checked live 2026-10-30 03:04 through LLtM, on the ship inside a frame: page `+0x9c0000` went from
protection 1 to 0x20 and read back as the capture. Build `.1` ran the whole table inside the loader's enable at
boot and the process ended there three times (no dump, no shutdown line); `.2` is the stepped form.

## How the port was made

| Step | Tool | Evidence |
|---|---|---|
| Lua addresses | `unport.py` | every address line of the original matched (addresses masked) to the proven LuaJIT port, literals copied in order; 283 lines; the rest listed |
| Hand-finished lines | `assemble.py` `HAND`, `HAND_ONLY`, `KEEP` | each names the line, the old literal, the new one and where it comes from |
| Witnesses | `maps/bridge/witnesses.py` (verify) | every located witness of the assembled tree is `same` against the 26251122 capture (`out/verify-original-lua.json`); the DLL source likewise (`out/verify-original-dll.json`) |
| Weapon menu DLL | `unport_cpp.py`, `build_dll.py` | the release `weapon_menu.cpp` with health/stamina bars; 32 shared ABI rows from the two recorded maps (6AB3B43F→26088801 probe mappings ∘ 26088801→26251122 literals-wm), which equal the ported rows; the four vitals functions at −0x17EDB0 with prologues from the capture; Zig 0.14.1, x86_64-windows-gnu |
| DLL fixture | `build_dll.py` | the release fixture moved the same way; every mode under Wine (`dll/build-receipt.json`) |
| Lua fixtures | `port_fixtures.py`, `run_lua_fixtures.py` | the release fixtures given the sources' own build-constant substitutions; run with LuaJIT (`out/lua-fixture-results.json`) |

Decisions that are not address swaps:
- `support_catalogue.lua`, `terminal_icons.lua`: the port's files (LAS-44 Nova, AMW-20 Apex, icons 34 and 35).
- `backend.lua`: 412 base locomotion definitions (408 on 6AB3B43F); the control-word readability window starts at `pc+0xFD8` (the row moved by 8 bytes; the port read it 8 bytes late, harmless but wrong).
- `animation_blend.lua`, `animation_controller.lua`: the port's files. On 26088801 and later the blend-pair definition table is not loaded, so `supported=false` and the controller skips that step. `blend_pairs_fixture.lua` is therefore not run.
- `runtime.lua` `photo_state`: the current War Journalist publishes `DBF_PHOTO_MODE_OWNER`; that branch is added ahead of the original discovery.
- `main.lua`: the warm-up runs once in `start()` before the runtime is built; `start_off` behaviour (0.1.16+) is kept.
- Not run: `ffi_binding_cache_fixture.lua`, `runtime_registry_fixture.lua` (older compat trees the package does not ship).

## Armory weapon swap (.11)

Four crashes (2026-10-31 23:51, 23:54, 11-01 00:08 on .6; 14:53 on .9) are one engine fatal check, `movl $0x7ed,0`
at helldivers2.exe+0x635b43 in the ResourceManager release, reached from the swap's own package unload. It fires when a
resource's refcount reaches 0 while the manager's live-unit hold map (manager+0x350) still lists units spawned from it.
Each time the resource was a magazine attachment unit (`equipment/attachment/magazine/...`), not an animation clip;
the .8 to .10 HUD pause was built on the clip reading. Ship combat leaves units of the equipped weapon's packages in the
world (stock HD2 never reloads on the ship), and a magazine attachment is a one-unit package of its own that Bridge's
animation package lease never held.

`equipment_hold.lua` (shipped as `src/equipment_hold.lua`): while combat is on, every loaded package of
`equipment_packages.lua` carries one counted Bridge reference through the game's own wrapper (game+0x11912f0, the
support and animation package journals' route), taken before combat controls arm and refreshed once a second. A
reference is returned (game+0x1191480) only when it is the last one in the game's ledger and no in-use slot of the hold
map carries the name of any unit resource in that loaded package; it is otherwise kept, for the process at most. The
journal lives in `GOOSE_BRIDGE_EQUIPMENT_HOLDS_V1`. The HUD pause stays, as the animation's re-initialization for the
new loadout.

`equipment_packages.lua` is generated by `equipment_catalog.py` from `equipment-packages-26251122.txt`, a listing of
the game's data directory made with Linux HD2 Mods `builds/26251122/maps/bridge/pkgscan.go` (filediver's reader): the
317 loadout and customization attachment packages. Regenerate both on a game update. Tests: `equipment_hold_fixture.lua`
(13 contracts on synthetic ledger, loader and hold-map memory) and `equipment_runtime_tests.lua` (appended to
`runtime_fixture.lua` by `port_fixtures.py`; the gate test fails on .10). The read-only live watch of both ledgers is
Linux HD2 Mods `builds/26251122/maps/bridge/holds_probe.py`.

## Files

- `out/goose_bridge_combat/`: the assembled package; `out/goose_bridge_combat-RECEIPT.json` its hashes and counts.
- `dll/`: moved DLL source and fixture, `BridgeCombatWeaponMenu-<sha12>.dll`, `build-receipt.json`.
- Stage and install: `builds/26251122/mods/bridge-combat/stage_original.py`, `install-original.sh [--revert]` (game closed).

## Game 26568081

`port-26568081/` is this package moved to Steam build 26568081 (`0.1.17-experimental-26568081.1`): the assembled
`out/goose_bridge_combat` and `dll/` rewritten by Linux HD2 Mods `builds/26568081/maps/bridge/port.py` (asserted
literal and witness rewrite, new warm-up sites, rebuilt DLL, 110 DLL fixture modes, 35 Lua fixtures). The generator
chain above still produces the 26251122 state; rerun `port.py` after changing it. Maps, evidence and README:
`builds/26568081/maps/bridge/`. Stage and install: `builds/26568081/mods/bridge-combat/`.
`0.1.17-experimental-26568081.2` (2026-11-12) is the same tree with two Lua lines changed in `port.py` itself: while
the observation cannot start (Photo Mode, a fixed pose, a ship menu) the animation status and the UI assets status carry
the observation's own reason, where `.1` logged the lease wait ("Waiting for acknowledged bridge controls") and "Waiting
for solo bridge gameplay". The `.1` DLL is kept (`--keep`); the tests (`photo_reason_tests.lua`, `ui_reason_tests.lua`
beside `port.py`) are appended to the runtime and UI assets fixtures by `port.py`.
