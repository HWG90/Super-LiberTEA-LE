-- Actual src/terminal.lua against a fake native backend over sparse memory laid out
-- like build 26926980's InteractableMinigame state. A fake game step plays the
-- shared stage tail (9E38EB) and the host's stage-report receiver.
local Support = assert(loadfile("tests/support.lua"))()
local ffi = require("ffi")
local context, globals = Support.project()
local checks = 0
local function eq(actual, expected, why)
    checks = checks + 1
    if actual ~= expected then
        error((why or "mismatch") .. ": expected " .. tostring(expected) .. ", got " .. tostring(actual), 2)
    end
end

-- Sparse memory: 4 KiB pages created on first write; reads of missing pages fail.
local pages, unreadable = {}, {}
local function page(address, create)
    local number = math.floor(address / 4096)
    if not pages[number] and create then
        pages[number] = ffi.new("uint8_t[4096]")
    end
    return pages[number], address % 4096
end
local function read(address, size)
    local out = {}
    for i = 0, size - 1 do
        local p, offset = page(address + i)
        if not p or unreadable[math.floor((address + i) / 4096)] then
            return nil
        end
        out[i + 1] = string.char(p[offset])
    end
    return table.concat(out)
end
local function write(address, bytes)
    for i = 1, #bytes do
        local p, offset = page(address + i - 1, true)
        p[offset] = bytes:byte(i)
    end
end
local function pack(ctype, value)
    local cell = ffi.new(ctype .. "[1]", value)
    return ffi.string(cell, ffi.sizeof(ctype))
end
local function put(address, ctype, value)
    write(address, pack(ctype, value))
end
local function get(address, ctype)
    local bytes = assert(read(address, ffi.sizeof(ctype)), "test read")
    local cell = ffi.new(ctype .. "[1]")
    ffi.copy(cell, bytes, #bytes)
    return cell[0]
end
local function u32le(bytes, offset)
    local a, b, c, d = bytes:byte(offset + 1, offset + 4)
    return a + b * 256 + c * 65536 + d * 16777216
end

local BASE = 0x7ff600000000
local backend = {
    base = BASE,
    read = function(address, size)
        return read(address, size)
    end,
    u32 = function(bytes, offset)
        return bytes and #bytes >= offset + 4 and u32le(bytes, offset) or nil
    end,
    read_u32 = function(address)
        local bytes = read(address, 4)
        return bytes and u32le(bytes, 0)
    end,
    read_u64 = function(address)
        local bytes = read(address, 8)
        return bytes and u32le(bytes, 0) + u32le(bytes, 4) * 4294967296
    end,
    read_u8 = function(address)
        local bytes = read(address, 1)
        return bytes and bytes:byte(1)
    end,
    pointer = function(address)
        local bytes = read(address, 8)
        local value = bytes and u32le(bytes, 0) + u32le(bytes, 4) * 4294967296
        if not value or value < 65536 or value >= 2 ^ 47 or value % 8 ~= 0 then
            return nil
        end
        return value
    end,
    pulse_byte = function(address, value, verified)
        assert(verified, "terminal writes pass their own witnesses")
        write(address, string.char(value))
    end,
    replace_bytes = function(address, expected, replacement, verified)
        assert(verified, "terminal writes pass their own witnesses")
        assert(#expected == 4 and #replacement == 4)
        if read(address, 4) ~= expected then
            return false
        end
        write(address, replacement)
        return true
    end,
}

local GUARDS = context.require("src/terminal_guards.lua")
local STAGE_GUARDS = context.require("src/terminal_stage_guards.lua")
for _, list in ipairs({ GUARDS, STAGE_GUARDS.required, STAGE_GUARDS.pooled, STAGE_GUARDS.variant, STAGE_GUARDS.send }) do
    for _, guard in ipairs(list) do
        write(BASE + guard.rva, guard.bytes)
    end
end

-- Heap objects at fixed fake addresses.
local HEAP = 0x100000000
local function at(n)
    return HEAP + n * 0x100000
end
local state_obj, pm, registry, manager = at(1), at(2), at(3), at(20)
local instances, entities, records, resources, controls = at(21), at(22), at(23), at(24), at(25)
-- The resource definition table is only 2-byte aligned on 26926980 (live 2026-12-08).
resources = resources + 2
local entity, map = at(26), at(27)
local KEY, NETWORK = 0x400169, 7
put(BASE + 0x2ec4730, "uint64_t", state_obj)
put(state_obj + 0xae30c, "uint32_t", 4)
put(BASE + 0x2ec4898, "uint64_t", pm)
put(pm + 0x88, "uint32_t", 1)
put(pm + 0x3a8, "uint32_t", NETWORK)
put(BASE + 0x2ec7478, "uint64_t", registry)
-- Network index -> ownership row: capacity 8, empty 0, seed 3.
put(registry + 0xf89888, "uint64_t", map)
put(registry + 0xf89888 + 8, "uint32_t", 8)
put(registry + 0xf89888 + 12, "uint32_t", 0)
put(registry + 0xf89888 + 16, "uint32_t", 3)
put(map + (NETWORK * 3 % 8) * 8, "uint32_t", NETWORK)
put(map + (NETWORK * 3 % 8) * 8 + 4, "uint32_t", 2)
put(registry + 0xf998e0 + 24 * 2, "uint32_t", KEY)
put(BASE + 0x302302c, "uint32_t", 0xffffffff)
put(BASE + 0x300bd88, "uint64_t", controls)
-- One terminal whose definition comes from the resource table (override map empty).
put(BASE + 0x2ec4b30, "uint64_t", manager)
put(manager + 0x30, "uint32_t", 1)
put(manager + 0x58, "uint64_t", entities)
put(manager + 0x68, "uint64_t", instances)
put(manager + 0x70, "uint64_t", records)
put(manager + 0x88, "uint32_t", 0)
put(entities, "uint64_t", entity)
local RESOURCE = 0x0000123400005678ULL
put(entity, "uint64_t", RESOURCE)
put(entity + 8, "uint32_t", 0x40008d)
put(registry + 0xf79160, "uint64_t", resources)
local bucket = tonumber(RESOURCE % 154ULL)
put(resources + bucket * 16, "uint64_t", RESOURCE)
put(resources + bucket * 16 + 8, "uint32_t", 0)
local def = resources + 0x9a0
local instance = instances
local function state(stage)
    return instance + 0x490 + stage * 0x118
end

-- Fake game: the stage tail plus the host receiver, and puzzles that rewrite
-- their own state while unsolved (overwrite) or ignore every report (deaf).
local game = { overwrite = false, deaf = false, reports = {} }
local function terminal(types, stage, host)
    for s = 0, 15 do
        put(def + s * 0x350, "uint32_t", types[s + 1] or 0)
        put(instance + 0x410 + s * 8, "uint64_t", 0)
        for i = 0, 0x118 - 1, 4 do
            put(state(s) + i, "uint32_t", 0)
        end
    end
    put(instance + 0x404, "uint32_t", stage)
    put(instance + 0x40c, "uint32_t", #types)
    put(instance + 0x161c, "uint32_t", KEY)
    put(instance + 0x1620, "uint8_t", 1)
    put(records + 4, "uint32_t", stage)
    put(state(stage) + 0x110, "uint32_t", 1)
    put(entity + 0x14, "uint32_t", host == false and 0 or 1)
    game.overwrite, game.deaf, game.reports = false, false, {}
end
local function advance()
    local stage = get(instance + 0x404, "uint32_t")
    put(state(stage) + 0x110, "uint32_t", 2)
    put(records + 4, "uint32_t", stage + 1)
    put(instance + 0x404, "uint32_t", stage + 1)
    if stage + 1 < get(instance + 0x40c, "uint32_t") then
        put(state(stage + 1) + 0x110, "uint32_t", 1)
    end
end
local function game_frame()
    local stage = get(instance + 0x404, "uint32_t")
    if stage >= get(instance + 0x40c, "uint32_t") then
        return
    end
    if game.overwrite and get(state(stage) + 0x110, "uint32_t") == 2 then
        put(state(stage) + 0x110, "uint32_t", 1)
    end
    if get(state(stage) + 0x110, "uint32_t") == 2 and not game.deaf then
        advance()
    end
end
local function stage_report(unused, key, stage)
    game.reports[#game.reports + 1] = { unused = unused, key = key, stage = stage }
    if not game.deaf then
        advance()
    end
end

local settings = { auto_terminal_complete = true, terminal_input = 1 }
globals.dbf_options_menu = function()
    return {
        get = function(id)
            return settings[id:match("^native_stratagem_radial%.(.+)$")]
        end,
    }
end
local log = {}
globals.CowboyBingusModLoader = {
    open_log = function()
        return {
            write = function(_, text)
                log[#log + 1] = text
            end,
            close = function() end,
        }
    end,
}
local Terminal = context.require("src/terminal.lua")
eq(Terminal.held, nil, "not held on 26926980")
local function no_arrow_update()
    error("arrow update not expected")
end
local function new(with_report, arrow_update)
    return Terminal.new({
        native_backend = function()
            return backend
        end,
        terminal_arrow_update = arrow_update or no_arrow_update,
        terminal_stage_complete = with_report ~= false and stage_report or nil,
    })
end
local function run(t, seconds)
    for _ = 1, math.floor(seconds * 10 + 0.5) do
        t.update(0.1)
        game_frame()
    end
end
local function last_log()
    return log[#log] or ""
end

-- A puzzle the tail reports as soon as its state reads 2.
terminal({ 12, 4, 13, 22 }, 1)
local t = new()
run(t, 0.1)
eq(get(state(1) + 0x110, "uint32_t"), 2, "puzzle marked done")
eq(get(instance + 0x404, "uint32_t"), 2, "the tail reported it and the stage advanced")
eq(#game.reports, 0, "no stage report needed")
run(t, 0.1)
eq(last_log():find("Completed terminal puzzle 2/4 (type 4)", 1, true) ~= nil, true, "success logged")

-- A puzzle whose own update writes its state back while unsolved: report after 1 s.
terminal({ 15, 10 }, 0)
game.overwrite = true
t = new()
run(t, 0.9)
eq(get(instance + 0x404, "uint32_t"), 0, "not advanced by the tail")
eq(#game.reports, 0, "no report before the wait")
run(t, 0.3)
eq(#game.reports, 1, "one stage report")
eq(game.reports[1].unused, 0, "unused first argument")
eq(game.reports[1].key, 0x40008d, "entity key (entity+8)")
eq(game.reports[1].stage, 0, "synced stage index")
eq(get(instance + 0x404, "uint32_t"), 1, "the receiver advanced the stage")
run(t, 0.1)
eq(last_log():find("reported 1x", 1, true) ~= nil, true, "success logged with the report")
run(t, 2)
eq(#game.reports, 2, "the next puzzle (type 10) needed a report too")

-- A terminal that never moves on: three reports, then it stops.
terminal({ 6 }, 0)
game.overwrite, game.deaf = true, true
t = new()
run(t, 6)
eq(#game.reports, 3, "three reports, no more")
eq(t.status, "The terminal did not finish puzzle 1/1 (type 6)", "gave up")
run(t, 3)
eq(#game.reports, 3, "stays given up")

-- As a client the same path runs (the host flag is not consulted for puzzles).
terminal({ 27 }, 0, false)
t = new()
run(t, 0.2)
eq(get(instance + 0x404, "uint32_t"), 1, "client puzzle advanced through the tail")

-- Countdowns, outside waits, interaction steps and unknown types are left alone.
for _, kind in ipairs({ 2, 9, 11, 12, 18, 21, 22, 23, 24, 33, 99 }) do
    terminal({ kind }, 0)
    t = new()
    run(t, 2)
    eq(get(state(0) + 0x110, "uint32_t"), 1, "type " .. kind .. " state untouched")
    eq(#game.reports, 0, "type " .. kind .. " not reported")
end
eq(t.status, "Terminal stage 1/1 is of unknown type 99", "unknown type status")
terminal({ 22 }, 0)
t = new()
run(t, 0.1)
eq(t.status, "Terminal stage 1/1 is a countdown or outside step", "wait status")

-- State 0 is unsolved too (type 14 keeps 0 until solved, live 2026-11-12 as type 13).
terminal({ 14, 4 }, 0)
put(state(0) + 0x110, "uint32_t", 0)
t = new()
run(t, 0.1)
eq(get(instance + 0x404, "uint32_t"), 1, "state-0 puzzle marked and advanced")
-- Any other state value is left alone; so is a stage whose synced index differs.
terminal({ 4 }, 0)
put(state(0) + 0x110, "uint32_t", 3)
t = new()
run(t, 2)
eq(get(state(0) + 0x110, "uint32_t"), 3, "state 3 untouched")
eq(#game.reports, 0, "state 3 not reported")
eq(t.status, "Terminal stage 1/1 has state 3; left alone", "unexpected state status")
terminal({ 4, 4 }, 0)
put(records + 4, "uint32_t", 1)
t = new()
t.update(0.1)
eq(get(state(0) + 0x110, "uint32_t"), 1, "not marked while the synced stage differs")
eq(t.status, "Terminal stage 1/2 is changing", "changing status")

-- The option off: nothing happens.
settings.auto_terminal_complete = false
terminal({ 4 }, 0)
t = new()
run(t, 1)
eq(get(state(0) + 0x110, "uint32_t"), 1, "off leaves the puzzle")
settings.auto_terminal_complete = true

-- Arrow codes keep their own path: as host on Instant the progress is written.
terminal({ 13 }, 0)
put(def + 0xd8, "uint32_t", 4)
for i, d in ipairs({ 1, 2, 3, 4 }) do
    put(state(0) + 4 * i, "uint32_t", d)
end
t = new()
t.update(0.1)
eq(get(state(0), "uint32_t"), 4, "arrow progress written as host")

-- The send stub is checked right before its first use; unreadable means wait, never call.
terminal({ 15 }, 0)
game.overwrite, game.deaf = true, true
local send_page = math.floor((BASE + STAGE_GUARDS.send[1].rva) / 4096)
unreadable[send_page] = true
t = new(false)
run(t, 3)
eq(t.status, "Completing terminal puzzle 1/1; waiting for code page minigame_stage_complete_send", "send page unread")
unreadable[send_page] = nil

-- A changed stage witness switches the terminal feature off.
terminal({ 4 }, 0)
local tail
for _, guard in ipairs(STAGE_GUARDS.required) do
    if guard.name == "minigame_stage_tail" then
        tail = guard
    end
end
write(BASE + tail.rva, "\204")
t = new()
t.update(0.1)
eq(t.disabled, "Terminal code changed: " .. tail.name, "witness mismatch disables")
eq(get(state(0) + 0x110, "uint32_t"), 1, "nothing written after a mismatch")
write(BASE + tail.rva, tail.bytes)

-- Types 29..32 (new in 26926980) are puzzles like 3..8.
for _, kind in ipairs({ 29, 30, 31, 32 }) do
    terminal({ kind }, 0)
    t = new()
    run(t, 0.2)
    eq(get(instance + 0x404, "uint32_t"), 1, "type " .. kind .. " finished as a puzzle")
end

-- A definition stage of type 1 draws its record from a pool (cached at instance+0x410+i*8).
local POOL = at(40)
terminal({ 1, 1 }, 0)
t = new()
run(t, 0.2)
eq(t.status, "Terminal stage 1/2 is not drawn yet", "pooled stage waits for the draw")
eq(get(state(0) + 0x110, "uint32_t"), 1, "undrawn pooled stage untouched")
put(POOL, "uint32_t", 5)
put(instance + 0x410, "uint64_t", POOL)
run(t, 0.2)
eq(get(instance + 0x404, "uint32_t"), 1, "pooled puzzle (type 5) finished")
eq(last_log():find("Completed terminal puzzle 1/2 (type 5)", 1, true) ~= nil, true, "pooled type logged")
-- A pooled arrow code: length at the drawn record's +0xD8, not the definition's.
put(POOL + 0x350, "uint32_t", 13)
put(POOL + 0x350 + 0xd8, "uint32_t", 3)
put(def + 0x350 + 0xd8, "uint32_t", 9)
for i, d in ipairs({ 4, 3, 2 }) do
    put(state(1) + 4 * i, "uint32_t", d)
end
put(instance + 0x418, "uint64_t", POOL + 0x350)
t.update(0.1)
eq(get(state(1), "uint32_t"), 3, "pooled arrow progress written from the drawn length")
-- A pool that drew a type-1 record again is unknown and left alone.
terminal({ 1 }, 0)
put(POOL + 0x6a0, "uint32_t", 1)
put(instance + 0x410, "uint64_t", POOL + 0x6a0)
t = new()
run(t, 1)
eq(t.status, "Terminal stage 1/1 is of unknown type 1", "type 1 after the draw is unknown")

-- Type 28: the second arrow code, length at +0x108, timers at +0x24/+0x28, at most 8 arrows.
terminal({ 28 }, 0)
put(def + 0x108, "uint32_t", 5)
for i, d in ipairs({ 1, 1, 2, 3, 4 }) do
    put(state(0) + 4 * i, "uint32_t", d)
end
t = new()
t.update(0.1)
eq(get(state(0), "uint32_t"), 5, "variant arrow progress written as host")
terminal({ 28 }, 0)
put(def + 0x108, "uint32_t", 5)
for i, d in ipairs({ 1, 1, 2, 3, 4 }) do
    put(state(0) + 4 * i, "uint32_t", d)
end
put(state(0) + 0x24, "float", 0.5)
t = new()
t.update(0.1)
eq(t.status, "Wrong arrow; waiting for the terminal to reset", "variant error timer at +0x24")
put(state(0) + 0x24, "float", 0)
put(state(0) + 0x28, "float", 0.5)
t.update(0.2)
eq(t.status, "Terminal not accepting input yet", "variant input gate at +0x28")
terminal({ 28 }, 0)
put(def + 0x108, "uint32_t", 9)
t = new()
t.update(0.1)
eq(tostring(t.reason):find("Invalid terminal code length", 1, true) ~= nil, true, "variant codes longer than 8 refused")

-- A client enters each arrow through the update, which reads the length through its third argument.
local calls = {}
local function fake_update(kind)
    return function(m, st, length_ptr, ent, dt, loc)
        local length = ffi.cast("uint32_t *", length_ptr)[0]
        local progress = get(st, "uint32_t")
        local want = get(st + 4 + 4 * progress, "uint32_t")
        local action = ({ 3, 2, 4, 1 })[want]
        calls[#calls + 1] = { m = m, st = st, length = length, ent = ent, dt = dt, loc = loc, kind = kind }
        if get(controls + 0x3fcc + 32 * action, "uint8_t") == 1 and progress < length then
            put(st, "uint32_t", progress + 1)
        end
    end
end
for action = 1, 4 do
    put(controls + 0x3fcc + 32 * action, "uint8_t", 0)
end
for _, kind in ipairs({ 13, 28 }) do
    terminal({ kind }, 0, false)
    local spec = kind == 13 and 0xd8 or 0x108
    put(def + spec, "uint32_t", 3)
    for i, d in ipairs({ 2, 4, 1 }) do
        put(state(0) + 4 * i, "uint32_t", d)
    end
    calls = {}
    t = new(true, fake_update(kind))
    for _ = 1, 3 do
        t.update(0.1)
    end
    eq(get(state(0), "uint32_t"), 3, "type " .. kind .. " client entered three arrows " .. tostring(t.status) .. " " .. tostring(t.reason))
    eq(#calls, 3, "type " .. kind .. " three update calls")
    eq(calls[1].length, 3, "type " .. kind .. " length passed by pointer")
    eq(calls[1].m, manager, "manager argument")
    eq(calls[1].st, state(0), "state argument")
    eq(calls[1].ent, entity, "entity argument")
    eq(calls[1].loc, 1, "local interactor argument")
    for action = 1, 4 do
        eq(get(controls + 0x3fcc + 32 * action, "uint8_t"), 0, "controls restored")
    end
end

-- A changed pooled or variant witness switches the feature off when that stage type is first live.
for _, group in ipairs({ "pooled", "variant" }) do
    local guard = STAGE_GUARDS[group][1]
    terminal({ group == "pooled" and 1 or 28 }, 0)
    put(instance + 0x410, "uint64_t", POOL)
    put(def + 0x108, "uint32_t", 2)
    write(BASE + guard.rva, "\204")
    t = new()
    t.update(0.1)
    eq(t.disabled, "Terminal code changed: " .. guard.name, group .. " witness mismatch disables")
    write(BASE + guard.rva, guard.bytes)
end

-- No terminal open: still waiting, and the reason says none is open (harness run
-- 2026-12-08 23:35 never opened it; the status alone could not tell).
terminal({ 4 }, 0)
put(instance + 0x161c, "uint32_t", 0)
put(instance + 0x1620, "uint8_t", 0)
t = new()
t.update(0.1)
eq(t.status, "Waiting for a terminal", "closed terminal waits")
eq(t.reason, "1 terminal, local key 0x400169; none open", "closed terminal reason")
-- Closed, with the last interactor's key left behind: still "none open".
put(instance + 0x161c, "uint32_t", 0x266)
t.update(0.2)
eq(t.reason, "1 terminal, local key 0x400169; none open", "stale interactor ignored")
-- Local key with an in-use byte other than 1: named, so a moved flag shows.
put(instance + 0x161c, "uint32_t", KEY)
put(instance + 0x1620, "uint8_t", 2)
t.update(0.2)
eq(t.status, "Waiting for a terminal", "local key, odd in-use byte waits")
eq(t.reason, "1 terminal, local key 0x400169; open: #0 by local key (in use 2)", "local key, odd in-use byte named")
-- Local key with in-use 0: closed after the local player used it.
put(instance + 0x1620, "uint8_t", 0)
t.update(0.2)
eq(t.reason, "1 terminal, local key 0x400169; none open (#0 last used by the local player)", "closed local terminal")
put(instance + 0x161c, "uint32_t", 0x266)
-- Open under another key: waiting, named in the reason and logged once.
put(instance + 0x161c, "uint32_t", 0x266)
put(instance + 0x1620, "uint8_t", 1)
local logged = #log
t.update(0.2)
eq(t.status, "Waiting for a terminal", "foreign terminal waits")
eq(t.reason, "1 terminal, local key 0x400169; open: #0 by 0x266 (in use 1)", "foreign terminal reason")
eq(last_log():find("Terminal open but not taken: 1 terminal", 1, true) ~= nil, true, "foreign terminal logged")
t.update(0.2)
eq(#log, logged + 1, "logged once")
-- Opened by the local player: taken, reason cleared.
put(instance + 0x161c, "uint32_t", KEY)
t.update(0.2)
eq(t.status ~= "Waiting for a terminal", true, "local terminal taken")
eq(t.reason, nil, "reason cleared once taken: " .. tostring(t.status))

print("Terminal: " .. checks .. " checks")
