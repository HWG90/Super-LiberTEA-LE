# Live Lua Loader (LLL) R38

HWG90/LLL, branch `indev/lll-26926980` (Steam build 26926980, Update 8.0.0), commit `e44a94c3f4bbbbe3d0ae9ed2ad76be240bb257ad` (release R38-26926980-luajit.1).
The Lua 5.1 LLL in the boot patch is composed from this tree (`tools/build_steam_release.py`); the LuaJIT runtime
embeds its in-process variant (see `../luajit-runtime`). The drop-in boot patch is built by `package/lll-dropin/`
(`build_lll_boot.py`); `package/build_package.py` rebuilds it and checks it byte for byte before adding the mods.
