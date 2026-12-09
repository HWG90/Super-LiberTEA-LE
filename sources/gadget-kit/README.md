# Update 8.0.0 — 0.5.44 released 1

Port to Steam build 26926980 (Update 8.0.0), made offline from memory images of the new game. **Not run in game yet.** Both game modules were recompiled for this update, several records grew, and part of the new code is not in the capture yet. Every address and byte check in this build was found again in the new images; where that was not possible the old check stays in place, so the feature that depends on it switches itself off with a message instead of guessing.

**Unlocks follow the game.** The LAS-22 Shear is a released weapon in 8.0.0, so the kit no longer treats it as hidden: no rows, no parts and no level record are made for it, and the game's own Armory entry, parts and levels are used. It also leaves the Spawner's extra weapons list (it is an ordinary weapon now). For the two weapons still listed as unreleased (SG-8F Breaker, P-41 Verdict) the kit looks at the running game's catalogue first and adds rows only when the game has none, so nothing is registered twice. On this build that adding step is held back until the changed mission loadout record has been read in game; the message says so. Weapons, armour and stratagems the update added are picked up from the game's own catalogues, including the new equipment kinds (the catalogue grew from seven kinds to nine); the log line "Equipment catalogue kinds …" shows what was found.

Carried to this build, by byte evidence from the new images:

- Unlocks (weapons, armour, stratagems) and keeping the chosen equipment
- Passive AI
- Health hold

Waiting for a check in the running game (each one refuses with a reason, nothing is written):

- Ammo hold, no reload and Rapid Vent: the player inventory record grew from 48 to 56 bytes
- Mission timer hold, Extraction, Complete all objectives: their code changed
- Spawner, Loadout Editor, stratagem slots: their guard functions changed and the mission loadout record grew
- Adding unreleased weapons to the Armory
- True First Person, all of it: the camera, input and editor functions it hooks were recompiled, and some of them are on pages the capture does not hold

Rapid Vent's rule (hold RELOAD on a heat weapon) is unchanged. It stays off until the inventory record is read, and the released Shear's own cooling should be looked at before it is switched on again.

# LAS-22 Shear in the Armory — 0.5.42 shear 1

Lua only. With **Unlocks → Enabled** and **Weapons** on, the LAS-22 Shear now has parts to choose in the ship Armory's weapon customization screen: the five laser-rifle optics that fit its mount (2x Tube Red Dot, 1.5x Tube Red Dot, 4x Combat Scope, Holographic Sight, Reflex Sight Mk2) and its three heatsinks. Underbarrel, muzzle and paint pattern stay on the gun's own single part. Close the Armory and reopen it after switching Weapons on.

The Armory lists a weapon's parts from owned part rows stored directly under the weapon's own row; the game ships none for the Shear on build 26251122. The kit now registers them together with the weapon row and removes them the same way when Weapons is switched off. The part list is the one the mission Loadout Editor already uses. Offline: the fixture and a replay over a live catalogue dump pass. Live acceptance of the Armory screen is pending.

# True First Person smoothing — 0.5.41 smooth 3

Lua plus one rebuilt helper (near clip); every other native helper is the 0.5.40 test 1 build. A full game exit is required before installing smooth 2. The game still animates the arms, weapon and camera, and none of that is filtered. The changes are to the mod's own additions on top: the weapon offset (bob, sway, aim and sprint pose), saved placement blends, and the shared transition clock that the rig, lens and camera handoff follow.

- **Pop guard (corrected in smooth 3).** A live recording showed the guard firing 29 times in two minutes on ordinary sprint and placement rotation blends, which peak above its speed limit at their midpoint. It no longer starts while a handoff is already crossfading.
- **Pop guard.** If the weapon offset is about to move further in one frame than any authored motion does (over 1 m/s or 360°/s), it crossfades over 120 ms instead. This covers a failed read, opening or closing F8, and anything not foreseen. `NativeADSCameraTest.diagnostics()` motion state counts these as `softened`.
- **Hitches stretch, not skip.** One slow frame spends at most a third of a transition, so a stutter during an ADS or stance change no longer lands the blend in a single frame. Gaps over 250 ms still retire the transition as before.
- **One gesture, one blend.** Stance, action and zoom changes that arrive in the first half of a running blend join it. Before, each one restarted the rig, lens and placement from a standstill.
- **Aim press and release.** Walking bob and sway now fade against the aim flag over about 100 ms. They used to switch off and on in one frame.
- **After a stutter, teleport or launch.** The aim and sprint pose are kept and the remaining bob eases out. Before, everything dropped to zero and built back up. Gaps over one second still start clean.
- **Late placement changes** (after a transition has already finished) ease in. A new weapon's first placement still lands at once.

- **Near clip (smooth 2).** The clip distance used to switch in one frame between hip, normal aim and full ADS, so clipped arm and weapon geometry popped. It now eases (about 150 ms, same at any frame rate) and lands exactly; full ADS still ends on the game's own distance. For the first tenth of a second of an ADS entry the custom clip is therefore still fading out.

Not changed: native ADS entry and exit, the FOV blend and the normal-camera correction keep their existing timing.

# SDK-only First Person input candidate — 0.5.40 test 1

Zoom normalization is **disabled by default** in this experimental combined build. An explicitly requested timed trial selects the extra SDK pointer callback. It uses private camera look gains, with no inline patch, camera pin, independent look integrator, or changes to saved sensitivity/placement. Native camera, lens and animations remain authoritative.

Offline checks cover the native pointer lifecycle, actual Windows calling convention, protected atomic cleanup, captured game math and private preset copies. Nonzero-steering ordering, abnormal incomplete cleanup, in-game motion and FPS remain unqualified. This is a trial candidate, not an accepted replacement for the 0.5.38/39 baseline. See `docs/first-person-zoom-input.md` and `docs/first-person-zoom-input-validation.json`.

A full game exit is required before installation. Ordinary F11 uses the legacy four-slot path until the opt-in is selected. UI appearance and personal settings are unchanged by this candidate.

# First Person polish correction — 0.5.39

Restores the original non-HellForge F8 appearance while retaining the working arms/gun placement, cancel and family-default behavior. The0.5.35 visual restyle was outside this mod's UI scope. The restored draw commands match the actual pre-restyle editor at three resolutions; original colours now come from scoped tokens.

Qualified temporary native owner-data read failures now reach the bounded recovery policy. Camera/FOV/blur cleanup must acknowledge retirement before a paced retry, with fresh same-player/on-foot/foreign-camera proof. Invalid pages, semantic mismatches, signatures and unknown faults remain unsafe. A separate visibility fix preserves foreign-mask history when a weapon attachment changes.

The native camera and animations remain authoritative. The accepted0.5.38 performance changes, placement and settings are retained; healthy camera read counts are unchanged. Native helpers change, so a full game exit is required. Live39 appearance, motion and FPS acceptance remain pending. See `docs/first-person-native-read-recovery.md` and `docs/first-person-editor-appearance-restore.md`.

# First Person performance follow-up — 0.5.38

The reported 107 FPS with F11 off and 85 with it on persists after profiling is removed. This update reduces repeated Lua work while preserving the natural native camera and animation baseline. It adds a guarded, read-only steady visibility observation and coalesces identical shared transition packets within one Update. Any observed renderer or ownership change immediately uses the original full checks; all writes retain their existing guards.

Native DLLs, placement, settings and bindings are unchanged. Restart the retained combined Kit to load the update. Live FPS acceptance remains pending; see `docs/first-person-performance.md` for measured offline reductions and limits.

# First Person performance correction — 0.5.36

This update preserves the natural, stable0.5.35 camera and rig. It removes seven redundant full snapshots per healthy recovery Update, allows unrelated global animation rotations to run without the FP policy lock, and uses direct byte arithmetic for mesh pass bits. Actual policy mutations and retries retain fresh ownership checks. Existing placement, motion and aim-marker preferences are preserved.

The editor DLL changes; restart is required. Synthetic contention and real-orchestrator tests pass. Live FPS improvement must still be measured in the same scene; no fixed speedup is claimed. See `docs/first-person-performance.md`.

# Combined First Person improvements — 0.5.35

True First Person remains part of Goose Gadget Kit. F11 toggles it and F8 edits the complete arms/weapon rig. Existing placements, aim-marker preferences, keybinds and motion sliders are preserved.

- The camera helper is rebuilt from the pre-pin on-foot path. Native first-person position, rotation and look remain authoritative. The later action/vehicle pin and independent raw-look integrator are removed. Native rig additions and FOV retain their shared transition phase for interrupted ADS and verified same-weapon handoffs.
- Temporary native read failures use bounded, paced recovery after cleanup and fresh same-player validation. Clean optional-policy failures degrade that feature instead of switching off the whole camera. Ownership/build/signature failures are never blindly retried.
- Native on-foot ADS remains supported. Actions and vehicles use their native cameras; they are no longer forced into an eye-camera view.
- First Person has opt-in **weapon-family placement defaults** and **Custom / Comfort / Natural** motion presets. Custom retains your sliders. Saved per-weapon and global custom placements take priority; family values are conservative starting points awaiting visual calibration.
- **Near clipping for this weapon** stores separate hip and normal-aim distances; reset restores global settings. Full native ADS retains the game's near plane.
- F8 uses HD2 UI Style tokens and supports resetting its preview to the chosen weapon-family baseline. Cancel restores your saved placement.
- `NativeADSCameraTest.diagnostics()` returns bounded copied presentation history and counters; `recovery_status()` reports feature health. `clear_diagnostics()` clears only history. Published phase counters do not claim atomic consumption across separate renderer callbacks.

The helper keeps the pre-pin normal-view fallback needed for firearm gaps and ADS handoff; removing the whole helper is not the intended implementation. Native camera6 is forwarded without camera-only bob, kick or quaternion smoothing.

Removing the camera pin also removes its independent hip-look calculation. Zoom-dependent native sensitivity remains unresolved; this build does not claim that requirement is fixed.

This is an LLL Lua/CFFI build, not a HellForge plugin. A restart is required to replace retained native helpers. The helper passed54 native camera groups and14 correction groups plus an actual DLL ABI smoke check. Source benchmarks reduce protected-read calls during firing and fallback; idle/ADS has stronger history checks and no universal FPS gain is claimed. The 0.5.35 visual acceptance matrix is in `docs/first-person-live-acceptance.md`; those checks remain pending. The renderer investigation is in `docs/first-person-rendering-capabilities.md`: no qualified viewmodel-only depth/projection API was established, so no unproven rendering switch is exposed.

---

# Goose Gadget Kit

**Hidden weapons on build 26251122 (0.5.25).** LAS-22 Shear and SG-8F Punisher Fire of Liberty use Primary. P-41 Ombudsman uses Secondary. Choose them by name in the mission Loadout Editor, or use **Spawner → Weapon → Equip in hands** in a solo hosted mission. On the ship, turn on **Unlocks → Enabled** and **Weapons**, close the Armory, then reopen it. The kit registers missing native weapon entries and initializes missing presets from each gun's own defaults. To disable while using one, equip another primary or sidearm first and close the Armory.

Steam build 26926980; game.dll 6B071448, helldivers2.exe 6B06E80F; Lua 5.1/CFFI and DBF-MCM. (Ported from 26568081 on 2026-12-08, offline: both modules were relinked in Update 8.0.0; addresses, witnesses and the struct offsets with evidence remapped, the rest left closed. Evidence: Linux HD2 Mods builds/26926980/maps/gadget-kit.) Earlier: (Ported from 26251122 on 2026-11-11: game.dll code above 0x988000 moved +0x30/+0x160, exe code +0x30..+0xE0; addresses and witnesses remapped. Evidence: Linux HD2 Mods builds/26568081/maps/gadget-kit.) Earlier: (Ported from 26088801 on 2026-10-29: game.dll code and data did not move; exe addresses and witnesses remapped. Evidence: Linux HD2 Mods builds/26251122/maps/gadget-kit.)

**Unlocks** contains local equipment access and category switches. **Gameplay** includes **Passive AI**, which toggles the local Player no aggro flag (bit 25), plus independent mission timer, health, loaded-ammunition and reserve-ammunition holds. These controls default off and require local host ownership. Health holds do not prevent instant death or limb damage. Empty weapons need reloading before loaded rounds can be held. Switching off releases owned changes without writing stale values into recycled records.

**Loadout Editor** shows Primary, Secondary, Support, Backpack and the four equipped stratagems in a solo hosted mission. Select a replacement while on foot. Editing the weapon in hand equips its replacement directly. The editor confirms the new weapon in hand and removes the displaced one. Primary and Secondary are saved in the mission's reinforcement loadout. The editor restores Support and Backpack to empty slots when your next diver lands. Primary attachment dropdowns appear to the right of the weapon, or below it on compact screens. Each dropdown lists compatible parts. Changing a part on a picked-up primary with a different weapon ID starts from that weapon's factory configuration. Changes last for this mission. The Spawner toggle is independent.

**First Person** uses the native first-person rig. **F11 toggles True First Person**, using the native first-person camera; **Enable True First Person** provides the same view from the menu. F8 edits arms and weapon placement, including when Shift is held. Fird Person controls and its head-camera shortcut are commented out. **Show aim markers** controls the crosshair and aiming circle. **True First Person: native ADS** selects the game's native sights and zoom while aiming. Keys remain configurable. Equip a firearm and return to normal on-foot gameplay before enabling. Photo Mode ownership, weapon swaps and cleanup retain their existing guards. First person works independently of the Unlocks master switch.

This integrates the Windows Native ADS Camera Test 0.1.49 source into the kit's single MCM registration and lifecycle. Placement settings are stored under `first_person`; menu preferences use `first_person_` keys. Existing equipment/gameplay preferences are preserved. Native policy binaries use unique names derived from source hashes and remain resident until game exit.

Original integration validation, before Fird Person 0.5.13: all five cross-compiled native helpers passed their fixtures (198 cases plus alignment lifecycle checks); all 23 migrated upstream Lua suites passed with real CFFI under Lua 5.1. Shared-menu/settings/cleanup integration and existing kit tests passed. Live read-only validation passed for camera/player/weapon ownership, pose, FOV, blur, head camera, animation and renderer contracts. A bounded live activation entered native camera 6, applied pose/FOV/head/DoF policies and restored the native camera successfully. These older checks do not establish live acceptance of the revived Fird Person mode.

Build helpers with `python3 tools/build_first_person.py`. Run Lua fixtures with `python3 tools/test_first_person.py`; run integration with `lua5.1 tests/first_person_integration.lua`. Package the explicit payload allowlist with `python3 tools/package.py`. Native builders and migration tools document this workstation's evidence/toolchain paths. Packages exclude tests, logs, captured game data and private research.

Gameplay hold performance: protected scalar reads, roster checks, hash probes,
and exact game-module validation use the bundled read-only guarded_reads helper.
It uses ReadProcessMemory and retains the Lua reader as a fallback. Identical
byte reads may be reused within one synchronous freeze update; writes and native
health notifications discard that snapshot. No data survives into the next frame.
Catalogue audits check one entry every 62.5 ms instead of four every 250 ms.
Build and validate the helper with `python3 tools/build_memory.py`.

Hotkey compatibility: current MCM uses LLL's shared input service instead of the legacy camera_input export. The kit reads idle F11/F8 keys through the engine keyboard and acquires a separate token only while the placement editor is open. Focus, menu conflicts and held-key suppression are retained.

Unlocks in a joined squad: the unlock catalogue is the local player's own account, so it stays on as a squad guest and is reacquired after each session change. Hidden weapons register in a joined squad too. Gameplay holds and remembered equipment still need the local host. Regression: `luajit tests/unlock_guest_session.lua`.

Unlock persistence: while Unlocks Enabled remains on, the kit repairs its own unlock overrides after in-place catalogue refreshes, also watches rows that were already unlocked at startup, and reacquires the catalogue after session/world reloads. Saved MCM Enabled and category settings restore on mod/game startup. This maintains local equipment access while the kit runs; it does not grant permanent account ownership. Turning Enabled off still restores owned overrides. Regression: `lua5.1 tests/unlock_persistence.lua`.

Remembered equipment (0.5.3): the kit now saves the last stable primary, sidearm, grenade, helmet, cape and armor IDs in the loader-owned `last_equipment` configuration. After a restart it waits for local-host unlocks and a stable ship profile, then restores those selections through the native player appearance/profile route without opening the Armory. Startup defaults never replace a pending saved loadout. Selection changes are saved after 1.5 seconds of stable ship reads. Disabled unlock categories are not restored. Existing selections lost before installing this version cannot be recovered: reselect them once, then leave Unlocks Enabled on. This does not persist mission stratagem selections, weapon attachments or arbitrary carried pickups.

Validation: saved-selection restart/readiness fixtures pass. Live native cape-change roundtrip passed and restored all six original selection IDs; no test loadout was retained. A full user-driven game restart remains the final acceptance check.

Timer guard fix (0.5.4): gameplay features now validate their own manager witnesses independently, accepting any verified equivalent reference. Cold/encrypted code for another feature no longer blocks the timer. Timer state, mission ownership, director relationship and countdown bounds remain guarded.

Startup restoration (0.5.5): unopened Armory code can remain packed even after the ship avatar exists. Startup restoration no longer fingerprints or calls that entry point. It restores the three weapon profile IDs and dirty marker directly and applies armor through the player appearance commit used during ship initialization. An already-open Armory still uses its own synchronized candidate/commit path. Regression: `luajit tests/equipment_startup.lua` simulates the Armory entry point being unavailable. Cold-start visual acceptance must be checked before opening the Armory.

Instant Extraction (0.5.6): Gameplay has an off-by-default `Instant Extraction` toggle. While local host in a mission, it shortens the native Extract (152) arrival timer to 0.1 seconds, once per extraction record. Native state transitions, flight and landing proceed normally. It does not target ordinary stratagem timers or mission time. Host/world ownership, code witnesses, component bounds, live descriptors and row identity are checked before the write. Unit and menu integration tests pass; live countdown completion is not yet verified.

Spawner (0.5.7): a **Spawner** MCM page equips a chosen support weapon into your hands during a mission: it replaces the current support weapon, applies the weapon's default attachments (the game's own default builder, e.g. the LAS-44 Nova's scope), selects it, and adds the matching backpack for two-part weapons. Off by default; local host, solo mission, normal on-foot gameplay, MCM and chat closed. The request path is Bridge Combat's `support_weapons.lua`, vendored under `src/spawner/` with only a scene option (4 = mission), its own request journal and kit wording; its 36 code guards, fingerprinted native calls and no-replay journal are unchanged. The 38-row catalogue (`src/spawner/catalogue.lua`) is generated from the live armory by `python3 -I tools/generate_spawner_catalogue.py`: Bridge Combat's 33 rows (all still valid on 6AD7C05D), the LAS-44 Nova and four live support items not yet named (listed by item id); each row has an authored pickup definition and a loadout package. Stratagem call-ins are not included yet. The kit's observer adds one mission fallback: the ship-only loadout-definition row Bridge Combat's backend requires is absent in missions, so the view is rebuilt from the player manager row with the same descriptor checks. Read-only live checks in a solo mission: the observer accepts the actor (state 4, context 2), and all 36 code guards and 12 native fingerprints match. Regression: `luajit tests/spawner.lua`. The Pickup component count owner guard (game 0x4D4190) covers ground-pickup zones, which inventory delivery never uses; it is checked once readable and may stay packed after a restart (seen 2026-10-25: 47/48 guards readable). Live delivery accepted 2026-10-25: LAS-44 Nova equipped directly in a solo mission with 1 default attachment (its scope). Code changes apply with `LiveLuaLoader.reload('live/goose_temporary_unlocks')`; no game restart is needed.

**Fifth stratagem (spawner.1).** On the Spawner page, enable the spawner, expand Eagles, Orbitals, Weapons, Backpacks, Turrets, or Deployables, choose a stratagem, then use **Add to mission**. You can add one extra call-in per solo mission and use its normal code. Deployables includes mines, manned emplacements, vehicles and exosuits. The 102 choices cover the loadout-screen entries and retain the earlier picker's alternate strikes. The spawner waits for required equipment and call-in packages before appending the slot. The catalogue is generated with `python3 tools/generate_spawner_stratagems.py` from the build 26251122 definitions and English labels. Run `luajit tests/spawner.lua` for the catalogue, menu routing and package checks.

Complete all objectives (0.5.9): the **Gameplay** page has a **Complete all objectives** button. As local host in a mission it completes every unfinished objective, side objectives and undiscovered ones included, through the game's own completion step (game 0x5E1720, the routine about 170 objective types call when they finish): progress goes to its target, the objective is marked completed and discovered for every player, and the game then plays its normal completion handling. Objectives already completed or failed are left alone, and so is any objective the host does not own. The button queues one request; the next update checks the host session, the mission, the ObjectiveComponent manager bounds, each objective's map row and seven code witnesses, then completes them. The status line shows how many objectives are complete. Regression: `luajit tests/objectives.lua`. Read-only live check 2026-11-01 in a hosted bot mission: 7 objectives, every witness readable and matching, host authority on all rows.

Near clip (0.5.10): the **First Person** page has **Near clip distance (cm)** (default 15; 5 is the game's own distance, which turns it off) and **Near clip while aiming** (default off). In first person, anything closer to the camera than that distance is not drawn, so armor edges and gear sitting at the lens stop covering the view. The game sets the gameplay camera's near distance to 0.05 m on every camera update (game.dll 0x110DCAB, through the Camera API near setter at slot +0x68, from the .rdata constant at 0x2245EEC), so a Lua `Camera.set_near_range` is overwritten before the frame renders (measured live: 174 of 180 frames reset, no visible clip). A separate native helper (`native/near_clip`, `native_ads_near_26251122_*.dll`) swaps only that slot while first person runs and substitutes the configured distance for that one call, for the owned camera, while the first-person camera request (kind 6) is current and full ADS is released. Normal aim uses the aim value, which is the game's distance unless the toggle is on. Every other caller and camera passes through unchanged; a replaced camera or retired avatar row disarms it; End restores only its own pointer. It makes no executable writes or protection changes, and the game writes its own value again on the next update after End. Build and fixture: `python3 native/near_clip/build_near.py` (13 cases under wine); Lua: `tests/first_person/near_clip.lua`. Live check 2026-10-31: with that call muted, a 4 m near distance removed the gun and nearby ground from captured frames. The trial itself awaits in-game acceptance.

<!-- Archived Fird Person instructions; controls are commented out in0.5.31.
Fird Person (0.5.29 preview): **F11 toggles the eye camera directly**, keeping the game's native third-person arms, weapon, fingers, twist bones and attached parts together. The native focused-locomotion flag keeps movement aligned with the view, including backpedaling. The native third-person animations supply weapon motion. The game owns their placement, recoil, sway, walking, firing and reload animations. Weapon changes require no first-person calibration transition.

The head and separate torso renderers are hidden while shoulder pads, backpacks and limbs remain. A combined torso/arm renderer stays visible. The current scene FOV is retained during the owned normal view. **ADS behavior** offers **Third-person aim at the eye camera** and **Native first-person ADS**; existing preferences are preserved. Shift+F8 edits the eye camera. Weapon placement editing is unavailable in natural Fird Person.

-->

Depth of field suppression remains monitored during the owned view and is reapplied after weapon/zoom resets. The actual environment vignette is disabled throughout the owned view, including configurations without a renderer vignette switch. Component values restore when the view ends. **Show aim markers** is always available on the First Person page. It controls the crosshair and aiming circle throughout the owned view, including while aim is released. Existing per-weapon preferences remain in effect until this checkbox is changed. Hit markers and scope markings retain their normal behavior.

<!-- Archived Fird Person implementation/release notes.
The existing camera/FOV helpers are reused unchanged. The inline zoom-selection hook remains disabled and excluded. Saved placements and sensitivity settings remain stored. Offline checks cover zero animation-pose writes/publications in natural mode, direct F11 entry without calibration, view-aligned native locomotion, weapon swaps, ADS and Photo Mode handoffs, deadlines and cleanup. Live visual acceptance remains separate. Apply a supported loader reload after installing, or restart if cleanup is unavailable.

0.5.26 adds the native held-aim carry animation as the default Fird stance, following a live trial accepted by the user. It requests the verified native animation states once and lets the game animate the full assembly. Aiming, sprinting, reloading, weapon changes and other camera owners yield through conditional cleanup; ordinary frames do not restart the animation. The five-second trial verified entry and restoration. Sustained movement and action acceptance of the installed version remain to be checked.

0.5.27 recognizes the observed native firing interval before restoring aimed carry. Firing and reloading keep the game’s own animation until the action finishes, then the stance is restored once in a later qualified update. An already-active native aiming-adjustment layer is reused during F11 entry instead of being restarted. Unknown animation changes still yield; a blocked stance no longer alternates its status every frame.

0.5.28 keeps shouldered firing through a body-owned animation-event filter. It omits the same hipfire start and end events that the game omits during normal held aim, then lets native recoil, hand, weapon and attachment animation continue. It changes one verified writable SDK dispatch slot; game instructions and page protections are unchanged. The filter pauses for native aim/ADS, reload, other cameras and lost ownership, and is removed when F11 stops. It does not force gameplay aim flags.

-->

0.5.29 restores explicit True First Person access alongside Fird. Its existing first-person placement helper now accepts signed native optic offsets and chooses the widest authored lens regardless of zoom-list order. This prevents the correction dropping out across the captured3.5/2.5/1 optic. Persistent first-person entry applies saved placement to the first fresh gun pose, so a weapon swap does not restart an extra150ms placement ramp. Native draw/reload/recoil and native ADS blending remain the inputs. No new dispatch slot, inline hook or executable patch is added. The user confirmed smoother zoom and weapon-switch transitions in the live0.5.29 check. The existing scope-dependent input-sensitivity behavior is still under investigation.

0.5.30 adds **True First Person: native ADS** on the First Person page. When enabled, aiming uses the game's native sights and zoom, and release returns to the polished first-person hip view. It temporarily selects the game's native aim mode and restores the previous preference when turned off. First-person rig meshes, arm clothing, the held weapon and its linked parts no longer cast shadows; the normal character body shadow remains. Model transforms and animations are unchanged. The environment vignette fix was visually confirmed in a live trial; the shadow pass roundtrip disabled58 first-person meshes and restored every original mask. A restart loads the installed update.

Native ADS activation was confirmed live, but the user reported an abrupt handoff. This candidate adds a180ms zoom transition; that new blend needs a restart and visual check. Existing weapon placement still eases through its native ADS transition.

0.5.31 routes F11 and the shared toggle API to True First Person. The Fird enable button, Fird ADS dropdown and Shift+F8 head-camera shortcut are commented out. Existing native ADS, aim markers, model placement, effect suppression and user preferences remain available. Restart the game to load this menu update.

0.5.32 smooths the arms-and-weapon handoff for native ADS. Entering ADS keeps the placement already reached while aiming, avoiding a brief move back toward idle. Leaving ADS fades the saved placement back in for the same firearm. Added sway and rotation ease over150ms; native recoil, reload and weapon-part animation remain fresh. Initial activation and weapon changes retain their existing placement behavior. F11 remains True First Person. The existing native helpers are unchanged; restart to load this candidate. Live visual verification is pending.

Historical 0.5.33 (camera pin removed in 0.5.35) kept the first-person camera active through actions, interactions and vehicle camera requests. The camera follows the player's eye position while preserving current movement and native look. Native ADS remains available, and F11 turns the complete feature off. Head visibility and blur suppression follow the owned first-person view even while the firearm rig is unavailable. The camera helper proves the actual camera parent before converting positions, and binds again when the local body or render camera changes. Native weapon animation and firearm-entry rules remain unchanged. This candidate passed61 native Wine cases and48 Lua/CFFI fixture suites; interactions and vehicles still require live verification after restart.

Historical 0.5.34 (camera pin removed in 0.5.35) kept the pinned camera under your look control through vehicle entry and actions. Hip look reads the player's input before scripted camera additions and action pitch vetoes; it uses cached normal hip gains, without scope-zoom scaling. Native ADS keeps its exact camera behavior and hands the current heading back on release. Mouse focus, visible menus and F8 editing retain input capture. Camera kick remains a separate bounded presentation effect. **Show aim markers** off hides both the fixed crosshair and moving circle **while aiming**; hip markers keep their normal visibility. The same choice covers pinned action/vehicle views and the ship HUD. This candidate passed71 native Wine cases,7 captured-instruction math cases and48 Lua/CFFI suites; restart/live verification is pending.
