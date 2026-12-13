# Live Lua Loader (LLL) R38

HWG90/LLL, branch `indev/lll-27243501` (Steam build 27243501, Update 8.0.1), commit `11db5589f003a7584922631da336aa5032524312` (release R38-27243501-luajit.1).
The Lua 5.1 LLL in the boot patch is composed from this tree (`tools/build_steam_release.py`); the LuaJIT runtime
embeds its in-process variant (see `../luajit-runtime`). The drop-in boot patch is built by `package/lll-dropin/`
(`build_lll_boot.py`); `package/build_package.py` rebuilds it and checks it byte for byte before adding the mods.
