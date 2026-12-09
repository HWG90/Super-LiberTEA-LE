# Goose Gadget Kit 0.5.44-released.10 (the LE build ships the Unlocks, Spawner and First Person pages)

The kit's source for Steam build 26926980 (branch `indev/gadget-kit-26926980`, commit `06405d5d75b78ef7df7ac5b1c113fa83be96d4cc`) with the Lua exactly as 0.5.44-released.10-cffi-26926980 ships.
Super LiberTEA - LE builds Gadget Kit LE from it with `package/gadget-kit-le/` (its main.lua and src/mcm.lua) and
leaves out the Gameplay page's own modules, Complete all objectives and Rapid Vent (`package/build_package.py`,
LE_DROPPED); it keeps the Unlocks page and the kit's code warm-up.
Native helpers: `native/first_person/` and `native/near_clip/` (`build*.py`); the binaries ship in the release.
