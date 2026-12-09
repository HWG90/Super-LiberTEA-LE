# LuaJIT boot runtime hd2_luajit_runtime_3b1e2752f6a3140f.dll

The Linux HD2 workspace, branch `indev/runtime-26926980`, commit `f736e02e46390ba916b6610c7382811461eb385d`: the three folders the runtime is built
from. `runtime-modules/boot-26926980/build_runtime_26926980_inproc.sh` builds it (expected sha256 3b1e2752f6a3140f1c21ef08cf0fa8a11f487126bb7e2cea414622fed29d2e76),
with LLL e44a94c embedded. LuaJIT 2.1 itself is upstream LuaJIT (MIT), linked as `libluajit.a`.
`boot-handoff/tools/lua32` is the stock Lua 5.1.4 compiler that compiles the boot chunk.
