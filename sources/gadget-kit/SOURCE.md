# Goose Gadget Kit 0.5.44-released.16 (the LE build ships the Unlocks, Spawner and First Person pages)

The kit's source for Steam build 27243501 (branch `indev/gadget-kit-27243501`, commit `a3e3d76f03ec71d5c50a666f0472b956a49cc6c7`) with the Lua exactly as 0.5.44-released.16-cffi-27243501 ships.
Super LiberTEA - LE builds Gadget Kit LE from it with `package/gadget-kit-le/` (its main.lua and src/mcm.lua) and
leaves out the Gameplay page's own modules, Complete all objectives and Rapid Vent (`package/build_package.py`,
LE_DROPPED); it keeps the Unlocks page and the kit's code warm-up.
Native helpers: `native/first_person/` and `native/near_clip/` (`build*.py`); the binaries ship in the release.
