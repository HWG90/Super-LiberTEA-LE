# LuaJIT boot runtime hd2_luajit_runtime_d8a2a44547eb7bfe.dll

The Linux HD2 workspace, branch `indev/runtime-27243501`, commit `e68b2c682db8f5cccc11859b9dd48206e8fb6a9b`: the three folders the runtime is built
from. `runtime-modules/boot-27243501/build_runtime_27243501_inproc.sh` builds it (expected sha256 d8a2a44547eb7bfe340dc1b28968938ef9ef7ffa31b07ef9ebeaef28b94db073),
with LLL 11db558 embedded. LuaJIT 2.1 itself is upstream LuaJIT (MIT), linked as `libluajit.a`.
`boot-handoff/tools/lua32` is the stock Lua 5.1.4 compiler that compiles the boot chunk.
