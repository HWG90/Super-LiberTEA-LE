Super LiberTEA - LE (Linux Edition) 1.1.3                     Helldivers 2 Steam build 27243501 (Update 8.0.1)

LINUX / PROTON ONLY. IT WILL NOT WORK ON NATIVE WINDOWS (system error 577 for the LuaJIT runtime and cffi DLLs).
One HD2 Arsenal mod. Import it, deploy it, play.

WHAT IS INSIDE
  Live Lua Loader R38 (LuaJIT)       R38-27243501-luajit.1: hands the game's Lua over to LuaJIT and runs the mods below
  Mod Configuration Menu (DBF-MCM)   0.1.74-luajit.10: the in-game settings menu the other mods use
  DBF Modular 0.1.0-dev.33           Diver's Best Friend R46 with the Bracket HUD
  Vanilla Plus Megapack v42          all 25 of its mods, LuaJIT self-healing port (includes Mod Options Menu, Mod Bindings
                                     Menu and Controllable Hover Pack 1.8.3)
  Goose Bridge Combat                0.1.17-experimental-27243501.7 (experimental)
  War Journalist (Proton) 1.4.0      Photo Mode with bone posing and saved poses (build 20261213.1834-b11d0b9), with the
                                     1.2.0 assets
  Goose Gadget Kit LE                @GADGET@ with the Unlocks, Spawner (and its loadout editor) and First Person
                                     pages (no Gameplay page)
  DiverKit 8.14.31 r16               loadout presets, randomizer, Transmog support
  HD2 Transmog Foundation 0.2.4      armor, helmet and cape looks with independent stats
  Smarter Guard Dogs & Sentries 5.2.0 (range.3, names.1)

INSTALL (game closed)
1. In HD2 Arsenal disable any other Live Lua Loader, Bingus Shared Loader, Boot Mod Loader or Chef Shared
   Loader, and any separate copy of the mods above (LLL runs their loaders itself).
2. Import this ZIP. Every option is on; pick the sub-options you want (Transmog, Guard Dogs).
3. Keep it LAST in the load order (with first-mod priority on, keep it FIRST), then Purge / Deploy.
4. Start the game. The Mod Configuration Menu holds the settings of every mod.

WHAT THE FIRST START WRITES
Everything goes to %LOCALAPPDATA%\LLL\Helldivers2 inside the game's Proton prefix, i.e.
  steamapps/compatdata/553850/pfx/drive_c/users/steamuser/AppData/Local/LLL/Helldivers2
- LLL's own files, exactly as LLL R38-27243501-luajit.1 writes them: the LuaJIT runtime, cffi, nativeinfo,
  the Steam helper and launcher, Native\luajit-boot.enable and Service\game-root.txt.
  Logs\LLL-files.log: "R38-27243501-luajit.1 files: 0 written, 7 in place" on later starts.
  Coming from any earlier release, the first start switches a Native\luajit-boot.enable that names that release's
  runtime to the new one, once; "off" and any other name are kept. The old build's files stay beside the new ones.
- The LLL mods, into Mods\dbf_mcm, Mods\dbf_modular, Mods\goose_bridge_combat, Mods\dbf_freecam and
  Mods\goose_temporary_unlocks. A mod folder is installed when it has no manifest.json, and kept up to date
  while it holds what this package wrote. If you installed another build of one of these mods yourself, that
  folder is left alone, and so is any file you changed. A folder that holds only a development shim (a main.lua
  that loads the mod from a file elsewhere by drive path) is moved to Backups\<mod>-shim-<time> as it is, and the
  mod installed. SuperLiberTEA\<mod>.txt records what was written; a file an earlier release wrote and this one
  no longer ships is removed, unless you changed it. Diver's Best Friend R46 LE (the other DBF choice of 1.0.4 and
  1.0.6) and Nova Weapon FOV are not in this release: when this package installed them they move to
  Backups\<mod>-superlibertea-<time> and the log says why; if you had picked Diver's Best Friend R46 LE, DBF
  Modular is installed in its place. A Diver's Best Friend you installed yourself is left alone and reported (turn
  one off in LLL.cfg: only one DBF can run).
  Logs\SuperLiberTEA-files.log: "Super LiberTEA - LE 1.1.3 mods: 0 written, N in place" on later starts,
  followed by "set aside: ..." or "left alone: ..." when it moved or skipped something.
Settings live in LLL\Helldivers2\Settings and are never touched.

TURNING THINGS OFF
- Arsenal options (Megapack mods, Guard Dogs parts, Transmog parts, DiverKit, the WJ assets):
  untick them in Arsenal, then Purge / Deploy. Keep "Live Lua Loader R38 (LuaJIT) + LLL mods" on.
- One LLL mod: set it to false in LLL\Helldivers2\LLL.cfg, for example ["goose_bridge_combat"] = false,
  inside the "enabled" table. LLL then skips that folder.
- LuaJIT off, LLL on: write the word off into Native\luajit-boot.enable and restart (deleting the file does not
  work: the next start writes it again). LLL then runs in the game's Lua 5.1.

REMOVE
Disable the mod in Arsenal and Purge / Deploy. To clear the files too, delete LLL\Helldivers2\SuperLiberTEA and
the Mods folders above, and LLL's files listed in LLL's README.

KNOWN LIMITS
- Made and tested on Steam build 27243501 (Update 8.0.1). LLL, the runtime and the mods no longer lock to one game
  build: they check the game's code itself and find code a small update moved. After a bigger update a mod or a
  feature that cannot check its code switches itself off (or waits, one line in its log) until it is updated.
- Not in this release, because they have no build for 8.0.x yet: Diver's Best Friend (ASS) R46 LE and
  HudPlusPlus. Both were in 1.0.6 (game build 26568081).
- Bridge Combat is experimental. Gadget Kit's Spawner works as local host in a solo mission.
- Gadget Kit LE's Unlocks are local and last while Enabled is on; turning it off restores what it changed. On this
  game build it adds no extra Armory weapons yet (its status line says so).
- War Journalist captures screenshots with its Linux host worker; Wine's capture API is a stub.

CHANGES
1.1.3  The Megapack's Mod Bindings Menu and Mod Options Menu work on 8.0.1 again: in 1.1.2 every mod keybind
       (DBF List Select among them) did nothing and Mod Options Menu did not work. Bridge Combat 27243501.7:
       support weapons from the terminal arrive again. Everything else is as in 1.1.2.
1.1.2  For Helldivers 2 Update 8.0.1 (Steam build 27243501). LLL R38-27243501-luajit.1 and every mod that needed it
       updated: DBF Modular dev.33 (the stratagem menu no longer crashes the game), Bridge Combat 27243501.5 (your
       first weapon key on a fresh ship is no longer lost), War Journalist 1.4.0 (Proton) b11d0b9 (HUD hiding
       and the game font work again), Gadget Kit LE on @GADGET@ (on as soon as the ship loads), DiverKit r16 (no long frames in the Armory or deployment), Transmog
       heal.1, and the Megapack's 25 mods, with Better Lobby Management (incl. Lobby Region and Cancel SOS) and Ship
       Station Hotkeys working on the new build. Nothing locks to one game build any more: each mod checks the
       game's code and finds what a small update moved. DBF-MCM, Smarter Guard Dogs and the War Journalist assets
       are as in 1.1.1.
1.1.1  Gadget Kit LE gets the kit's Unlocks page: local weapons, armor, helmets, capes and stratagems while Enabled is
       on, in your own squad or one you joined, with the equipped weapons and armor remembered and restored on the
       ship after a restart. For weapons the game already offers, the LAS-22 Shear among them, it adds nothing of its
       own: their Armory entry, parts and levels are the game's. The Gameplay page (holds, Passive AI, Instant Extraction, Rapid Vent, Complete all objectives) stays out. Only
       Gadget Kit LE changes; everything else is as in 1.1.0.
1.1.0  For Helldivers 2 Update 8.0.0 (Steam build 26926980): every item is its 26926980 port. LLL
       R38-26926980-luajit.1, DBF-MCM luajit.10, DBF Modular dev.31 (Auto Terminal Complete says why it waits, the
       right icon next to the heat percentage), Bridge Combat 26926980.2, War Journalist 1.4.0 (Proton) aff6ea4 (the
       8.0.0 diver rig, utility slot held in Freeze), Gadget Kit LE on @GADGET@ (the 8.0.0 code warm-up,
       stratagem kinds by name), DiverKit r15 (no long frames in deployment), Smarter Guard Dogs range.3 names.1,
       the Megapack's 25 mods incl. Controllable Hover Pack 1.8.3, Transmog. DBF Modular is the one DBF again:
       Diver's Best Friend R46 LE and HudPlusPlus have no 8.0.0 build yet, so there is no DBF choice; an R46 LE this
       package installed moves to Backups and DBF Modular takes its place. Nova Weapon FOV is gone (the Nova needs
       no FOV change any more) and moves to Backups too. Coming straight from 1.0.4, LuaJIT is switched to the new
       runtime as from 1.0.5 and 1.0.6.
1.0.6  Diver's Best Friend R46 LE is back, ported to Steam build 26568081: pick your DBF in Arsenal again, DBF
       Modular (the default) or Diver's Best Friend R46 LE; switching moves the other one to Backups. HudPlusPlus
       Modular for build 26568081, as a separate download.
1.0.5  For Steam build 26568081 (the game update of 2026-11-11). Live Lua Loader R38-26568081-luajit.1 and every
       mod re-ported to the new build: DBF-MCM luajit.8, DBF Modular dev.25, Bridge Combat 26568081.1, War
       Journalist (Proton) 1.4.0, Nova Weapon FOV, DiverKit r11, Transmog, Smarter Guard Dogs & Sentries and the
       Megapack's 25 mods. Gadget Kit LE on 0.5.42-shear.1: smoother True First Person (weapon offset pop guard, hitch-proof
       transitions, eased aim gait). DBF Modular is the one DBF: Diver's Best Friend R46 LE and HudPlusPlus are not
       in this release (no build for the new game version yet); a Diver's Best Friend that 1.0.4 installed moves
       to Backups.
1.0.4  Pick your DBF in Arsenal: DBF Modular (new, the default) or Diver's Best Friend R46 LE; switching moves the
       other one to Backups. War Journalist 1.4.0 (Proton). Gadget Kit LE on 0.5.38 (the rebuilt first-person
       camera). Nova Weapon FOV, new. DBF-MCM luajit.7 (faster menus). DiverKit r10 and Transmog: loadouts prepare
       weapon and stratagem selection before Apply. Diver's Best Friend R46: HUD+ stratagem handoff fixes. Know Your
       Constellation: the forecast panel keeps the player card and bottom prompts clear. HudPlusPlus Modular.
1.0.3  HudPlusPlus, HD2 HUD Plus 0.2.9 rebuilt for build 26251122, as a separate download. Gadget Kit LE's spawner:
       a support weapon that cannot be delivered ends its request instead of holding every later one, and a refused
       request shows its reason instead of "Action completed".
1.0.2  War Journalist 1.3.4 (Proton) with bone posing: pose a diver bone by bone in the Subject tab and keep up to
       99 poses. Bridge Combat .12: Armory weapon swaps no longer crash, and combat starts in multiplayer sessions.
       Diver's Best Friend no longer starts DBF-HUD's weapon readout (published R46 never had it); the first start
       removes its six files from your Mods folder. Gadget Kit LE's First Person starts again (four of its modules
       were left out of the LE manifest since 1.0.0). LLL Compat Test (loader test mods) is gone. Each item is also
       a separate download on the release page.
1.0.1  The Megapack no longer names a folder on the packaging machine (a helper DLL path its code never used).
       A Mods folder that holds only a development shim is moved to Backups and the mod installed: on the
       packaging machine, Diver's Best Friend failed to load from such a shim.
1.0.0  First release.

SEPARATE DOWNLOADS
The release page also has each item on its own: Live Lua Loader and the Arsenal mods as Arsenal zips, the LLL mods
(DBF-MCM, DBF Modular, Bridge Combat, War Journalist, Gadget Kit LE) as folders for LLL\Helldivers2\Mods.
Use either this package or the separate downloads, not both.

CREDITS AND SOURCE
CREDITS.txt names every author. LICENSES\ holds the licence notices. FILES-SHA256.txt lists this archive.
Source of every item: https://github.com/HWG90/Super-LiberTEA-LE
