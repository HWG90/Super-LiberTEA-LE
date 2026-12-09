-- Auto Terminal Complete (build 26926980). Objective terminals run arrow codes
-- as InteractableMinigame stages of type 13 (9E77A0) or 28 (9E7E50, shorter codes
-- with the timers at +0x24/+0x28). The stage record a terminal works on is
-- resolved per instance (9E20E0): definition+index*0x350, or for a definition
-- stage of type 1 a record drawn from a pool and cached at instance+0x410+i*8
-- (9E1980); the overlay copied onto it (9E1E50) never writes the type or the
-- code length. On the host, the stage
-- update copies local progress into the synced record every frame and
-- ends the stage once progress reaches the definition's code length, so one
-- compare-and-write of the progress counter completes the code (live test,
-- 2026-10-25). A client reports progress to the host only when the stage update
-- itself sees an arrow (C70F40 -> E095A8BA), so a client enters each arrow the way
-- input.lua enters stratagem codes: set the controls byte that update reads,
-- run the update once (dt 0), restore the byte. A byte set from Lua alone is
-- never seen by the game's own update (live 2026-10-29: 3 of 3 presses untaken).
-- Terminal input "Enter arrows" does the same as host, paced by the stratagem
-- input interval.
-- Every other puzzle stage finishes through the path all stages share: after a
-- stage's own update, the tail at 9E38EB reports a stage in state 2 to the host
-- (86A0897B with the synced stage index), and only that report's receiver
-- advances a stage, as host or client. So a puzzle is marked done (state 2).
-- A puzzle whose own update rewrites its state while unsolved never reaches the
-- tail with 2; after PUZZLE_WAIT the same report goes out through the game's
-- send stub C687A0. Countdowns and steps that wait on something outside the
-- terminal run normally. Puzzle code stays packed until a terminal runs it, so
-- the stage types are told apart by the jump table, not by each puzzle's code.
local GUARDS = mod.require("src/terminal_guards.lua")
local STAGE_GUARDS = mod.require("src/terminal_stage_guards.lua")
local MANAGER, REGISTRY, INVALID_ID = 0x2ec4b30, 0x2ec7478, 0x302302c
local GAME_STATE, PLAYER_MANAGER = 0x2ec4730, 0x2ec4898
local CONTROLS, ARROW_INPUT = 0x300bd88, 0x3fcc
local ARROW_ACTION = { 3, 2, 4, 1 } -- code direction (1 up, 2 right, 3 down, 4 left) -> controls action
local PRESS_MISSES = 3
local INSTANCE_SIZE, STATE_BASE, STATE_SIZE = 0x1630, 0x490, 0x118
local DEFINITION_SIZE, STAGE_SIZE = 0x36f0, 0x350
local POOLED_STAGE, POOL_CACHE = 1, 0x410
local MAX_INSTANCES, MAX_STAGES = 64, 16
local STAGE_STATE, RECORD_SIZE, STAGE_COMPLETE = 0x110, 0x30, 0xc687a0
local PUZZLE_WAIT, PUZZLE_SENDS = 1, 3
-- The two arrow-code updates: (manager, state, &length, entity, dt, local
-- interactor); the third argument is only ever read as the code length.
-- Progress at state+0, the code at state+4.., error timer and input gate as given.
local ARROWS = {
    [13] = { update = 0x9e77a0, length = 0xd8, error = 0x30, gate = 0x34, max = 62 },
    [28] = { update = 0x9e7e50, length = 0x108, error = 0x24, gate = 0x28, max = 8, group = "variant" },
}
-- Stage types by what finishes them (update jump table 9E3B9C, types 2..32);
-- every other type in 2..32 is a puzzle the local player works through (its
-- handler calls a per-type update with the stage block, as types 3..8 do;
-- 29..32 are new in 26926980 and have that shape too).
local STAGE_CLASS = {
    [2] = "interaction", -- state 2 once the local player interacts
    [12] = "interaction",
    [9] = "wait", -- latches an outside flag
    [11] = "wait", -- countdown
    [18] = "wait", -- objective condition
    [21] = "wait", -- held at 1; advanced from outside
    [22] = "wait", -- copies another component's progress
    [23] = "wait",
    [24] = "wait",
    [13] = "arrows",
    [28] = "arrows",
}
local ZERO8 = string.rep("\0", 8)

local M = {}
function M.new(factories)
    local ffi = require("ffi")
    local self = { status = "waiting_native" }
    local b, checked, stage_checked
    local group_checked = {}
    local clock, next_poll = 0, 0
    local misses, given_up = 0, nil
    -- attempt: the puzzle stage being finished; seen: the last stage logged.
    local attempt, seen
    -- 9E77A0/9E7E50(manager, stage state, &code length, entity, dt, local interactor),
    -- the arguments their callers 9E3061/9E3087 pass. Cast on first use.
    local arrow_updates = {}
    local arrow_update = factories.terminal_arrow_update -- offline checks substitute it
    -- The callers pass the length in their own copy of the stage record; this
    -- cell stands in for it and lives as long as the module.
    local length_cell = ffi.new("uint32_t[1]")
    -- C687A0(unused, entity key, stage index): the stage report the tail sends.
    local stage_complete = factories.terminal_stage_complete
    -- Per update: whether to press arrows as host, and the delay between them.
    local entering, interval_ms, randomize = false, 70, false
    local stage_delay = {}
    local events = {}
    local float_buffer = ffi.new("float[1]")
    local function publish()
        local api = rawget(_G, "DiversBestFriend")
        if api then
            api.terminal_status = self.status
            api.terminal_reason = self.reason
        end
    end
    local function event(message)
        local dated, stamp = pcall(os.date, "%H:%M:%S ")
        events[#events + 1] = (dated and stamp or "") .. message
        if #events > 8 then
            table.remove(events, 1)
        end
        pcall(function()
            local loader = rawget(_G, "CowboyBingusModLoader")
            local file = loader and loader.open_log and loader.open_log("DiversBestFriend-terminal.log")
            if file then
                file:write(table.concat(events, "\n") .. "\n")
                file:close()
            end
        end)
    end
    local function u32(p)
        local value = b.read_u32(p)
        if value == nil then
            error(string.format("Terminal memory unavailable at 0x%x", p))
        end
        return value
    end
    -- Object pointers are checked for 8-byte alignment; tables give their own
    -- (the resource definition table is not even 4-byte aligned on 26926980:
    -- live 2026-12-08, the game reads it with a plain mov at 5299A0).
    local function ptr(p, alignment)
        local value = b.read_u64(p)
        if not value or value < 65536 or value >= 2 ^ 47 or value % (alignment or 8) ~= 0 then
            error(string.format("Terminal pointer invalid at 0x%x (%s)", p,
                value and string.format("0x%x", value) or "unreadable"))
        end
        return value
    end
    local function u8(p)
        local value = b.read_u8(p)
        if value == nil then
            error(string.format("Terminal memory unavailable at 0x%x", p))
        end
        return value
    end
    local function float(p)
        local bytes = b.read(p, 4)
        if not bytes then
            error(string.format("Terminal memory unavailable at 0x%x", p))
        end
        ffi.copy(float_buffer, bytes, 4)
        return float_buffer[0]
    end
    local function le32(v)
        return string.char(
            v % 256,
            math.floor(v / 256) % 256,
            math.floor(v / 65536) % 256,
            math.floor(v / 16777216) % 256
        )
    end
    -- Open-addressed id map: data, capacity, empty key, seed (as in input.lua).
    local function find(owner, offset, key)
        local cap = u32(owner + offset + 8)
        if cap == 0 then
            return nil
        end
        local power = 1
        while power < cap do
            power = power * 2
        end
        assert(cap <= 65536 and power == cap, "Invalid terminal map capacity")
        local empty, seed = u32(owner + offset + 12), u32(owner + offset + 16)
        local hash = (key % 65536 * seed + (math.floor(key / 65536) * seed % 65536) * 65536) % 4294967296
        local data = ptr(owner + offset, 4)
        for probe = 0, cap - 1 do
            local slot = data + ((hash + probe) % cap) * 8
            local found = u32(slot)
            if found == key then
                return u32(slot + 4)
            end
            if found == empty then
                return nil
            end
        end
    end
    local function local_key(base)
        local pm = ptr(base + PLAYER_MANAGER)
        assert(u32(pm + 0x88) > 0, "No local player")
        local network = u32(pm + 0x3a8)
        assert(network < 0x7fff, "Local network index unavailable")
        local registry = ptr(base + REGISTRY)
        local index = find(registry, 0xf89888, network)
        assert(index and index < 65536, "Local ownership mapping unavailable")
        return u32(registry + 0xf998e0 + 24 * index)
    end
    -- 529DC0: a per-entity override first, else the resource's definition.
    local function definition(base, manager, entity)
        local id = u32(entity + 8)
        if id ~= u32(base + INVALID_ID) then
            local index = find(manager, 0x80, id)
            if index and index ~= 0xffffffff then
                return ptr(manager + 0xc0) + index * DEFINITION_SIZE
            end
        end
        -- 5299A0: 154 buckets of {uint64 resource, uint32 index}, probed linearly.
        local key = b.read(entity, 8)
        if not key or key == ZERO8 then
            return nil
        end
        local table_ = ptr(ptr(base + REGISTRY) + 0xf79160, 1)
        local bucket = (b.u32(key, 4) % 154 * 4 + b.u32(key, 0) % 154) % 154 -- 2^32 % 154 == 4
        for _ = 1, 154 do
            local slot = table_ + bucket * 16
            local found = b.read(slot, 8)
            if not found then
                error(string.format("Terminal memory unavailable at 0x%x", slot))
            end
            if found == key then
                return table_ + 0x9a0 + u32(slot + 8) * DEFINITION_SIZE
            end
            if found == ZERO8 then
                return nil
            end
            bucket = bucket == 153 and 0 or bucket + 1
        end
    end
    -- Code pages can stay unreadable until the game first runs them, so the
    -- witnesses are checked when a stage that needs them is actually live.
    local function verify(base, list)
        for _, guard in ipairs(list) do
            local bytes = b.read(base + guard.rva, #guard.bytes)
            if bytes == nil then
                return false, guard.name
            end
            if bytes ~= guard.bytes then
                self.disabled = "Terminal code changed: " .. guard.name
                error(self.disabled)
            end
        end
        return true
    end
    local function guards_ready(base)
        if not checked then
            local ready, page = verify(base, GUARDS)
            if not ready then
                return false, page
            end
            checked = true
        end
        return true
    end
    local function stage_guards_ready(base)
        local ready, page = guards_ready(base)
        if ready and not stage_checked then
            ready, page = verify(base, STAGE_GUARDS.required)
            stage_checked = ready
        end
        return ready, page
    end
    -- A group of stage witnesses checked only once a stage that needs it is live.
    local function group_ready(base, group)
        local ready, page = stage_guards_ready(base)
        if ready and not group_checked[group] then
            ready, page = verify(base, STAGE_GUARDS[group])
            group_checked[group] = ready
        end
        return ready, page
    end
    -- Seconds after each entered arrow: the input interval when entering arrows
    -- (a random 70-240 ms per stage if randomized), none for a client on Instant.
    local function pace(stage_key)
        if not entering then
            return 0
        end
        if not randomize then
            return interval_ms / 1000
        end
        if stage_delay.key ~= stage_key then
            stage_delay = { key = stage_key, ms = math.random(70, 240) }
        end
        return stage_delay.ms / 1000
    end
    -- Enter the next arrow: set the controls byte the update reads (9E78B4..9E796A),
    -- run the stage update once, restore the byte (always, as input.lua does), then
    -- check that progress moved. Never while the player holds an arrow.
    local function enter_arrow(base, manager, entity, arrows, kind, state, progress, length, label, stage_key, host)
        local inputs = ptr(base + CONTROLS) + ARROW_INPUT
        for action = 1, 4 do
            if u8(inputs + 32 * action) ~= 0 then
                self.status = "Arrow key held; waiting"
                return
            end
        end
        local address = inputs + 32 * ARROW_ACTION[u32(state + 4 + 4 * progress)]
        local who = host and "" or "Client: "
        local update = arrow_update or arrow_updates[kind]
        if not update then
            -- Logged before the first call, so a crash leaves it as the last line.
            event(who .. string.format("First terminal arrow through %X (stage %s)", arrows.update, label))
            update = ffi.cast("void (*)(uintptr_t, uintptr_t, uintptr_t, uintptr_t, float, uint8_t)", base + arrows.update)
            arrow_updates[kind] = update
        end
        length_cell[0] = length
        -- Terminal witnesses passed in complete(); writes are verified.
        local ok, why = pcall(function()
            b.pulse_byte(address, 1, true)
            update(manager, state, ffi.cast("uintptr_t", length_cell), entity, 0, 1)
        end)
        local restored, restore_error = pcall(b.pulse_byte, address, 0, true)
        assert(restored, "Arrow restoration failed: " .. tostring(restore_error))
        assert(ok, why)
        self.injecting, self.pace = true, pace(stage_key)
        local now = u32(state)
        if now == progress then
            misses = misses + 1
            self.status = who .. "Entering terminal code " .. label .. " (arrow not taken)"
            if misses >= PRESS_MISSES then
                misses = 0
                self.status = who .. "The terminal did not take the arrows"
                event(self.status .. " (stage " .. label .. ")")
                given_up = { key = stage_key, status = self.status }
            end
        elseif now == 0xffffffff then
            -- The terminal read a different arrow than the code: stop, never loop.
            misses = 0
            self.status = who .. "The terminal rejected an arrow"
            event(self.status .. " (stage " .. label .. ")")
            given_up = { key = stage_key, status = self.status }
        else
            misses = 0
            self.status = who .. "Entering terminal code " .. label .. " (" .. now .. "/" .. length .. ")"
            if now == length then
                self.status = who .. "Entered terminal code stage " .. label .. " (" .. length .. " arrows)"
                event(self.status)
            end
        end
    end
    -- A puzzle stage: mark it done; if the terminal has not moved on after
    -- PUZZLE_WAIT, send the stage report itself, up to PUZZLE_SENDS times.
    local function finish_puzzle(base, manager, index, instance, entity, stage, stages, kind)
        local label = (stage + 1) .. "/" .. stages
        local key = instance .. ":" .. stage
        if given_up and given_up.key == key then
            self.status = given_up.status
            return
        end
        local ready, page = stage_guards_ready(base)
        if not ready then
            self.status = "Waiting for terminal code page " .. page
            return
        end
        -- The game works on the synced stage (record+4); act only while it is this one.
        if u32(ptr(manager + 0x70) + index * RECORD_SIZE + 4) ~= stage then
            self.status = "Terminal stage " .. label .. " is changing"
            return
        end
        -- 0 and 1 both mean unsolved: some puzzles (type 13) keep 0 until they
        -- write their own finish (live 2026-11-12); 2 is done; anything else is left.
        local state = instance + STATE_BASE + stage * STATE_SIZE + STAGE_STATE
        local current = u32(state)
        if current > 2 then
            self.status = "Terminal stage " .. label .. " has state " .. current .. "; left alone"
            return
        end
        -- Mark it again whenever the puzzle's own update has written its state back.
        if current ~= 2 and not b.replace_bytes(state, le32(current), le32(2), true) then
            self.status = "Terminal state changed; retrying"
            return
        end
        if not attempt or attempt.key ~= key then
            attempt = { key = key, instance = instance, stage = stage, label = label, kind = kind, at = clock, sends = 0 }
            self.status = "Completing terminal puzzle " .. label .. " (type " .. kind .. ")"
            event(self.status)
            return
        end
        if clock - attempt.at < PUZZLE_WAIT then
            self.status = "Completing terminal puzzle " .. label .. "; waiting for the terminal"
            return
        end
        if attempt.sends >= PUZZLE_SENDS then
            self.status = "The terminal did not finish puzzle " .. label .. " (type " .. kind .. ")"
            event(self.status)
            given_up = { key = key, status = self.status }
            return
        end
        if not stage_complete then
            local sendable, name = verify(base, STAGE_GUARDS.send)
            if not sendable then
                self.status = "Completing terminal puzzle " .. label .. "; waiting for code page " .. name
                return
            end
            -- Logged before the first call, so a crash leaves it as the last line.
            event("First stage report through C687A0 (stage " .. label .. ", type " .. kind .. ")")
            stage_complete = ffi.cast("void (*)(uintptr_t, uint32_t, uint32_t)", base + STAGE_COMPLETE)
        end
        stage_complete(0, u32(entity + 8), stage)
        attempt.sends, attempt.at = attempt.sends + 1, clock
        self.status = "Completing terminal puzzle " .. label .. "; reported it (" .. attempt.sends .. "/" .. PUZZLE_SENDS .. ")"
    end
    -- The attempt's terminal moved past its stage: the puzzle is done.
    local function puzzle_done()
        event("Completed terminal puzzle " .. attempt.label .. " (type " .. attempt.kind
            .. (attempt.sends > 0 and ", reported " .. attempt.sends .. "x" or "") .. ")")
        attempt = nil
    end
    local function complete(base, manager, index, instance, entity)
        local stage, stages = u32(instance + 0x404), u32(instance + 0x40c)
        assert(stages <= MAX_STAGES and stage <= stages, "Invalid terminal stages")
        if attempt and attempt.instance == instance and stage > attempt.stage then
            puzzle_done()
        end
        if stage == stages then
            self.status = "Terminal finished"
            return
        end
        local def = assert(definition(base, manager, entity), "Terminal definition unavailable")
        local record = def + stage * STAGE_SIZE
        local kind = u32(record)
        if kind == POOLED_STAGE then
            -- 9E1980: the record drawn for this stage is cached per instance.
            local ready, page = group_ready(base, "pooled")
            if not ready then
                self.status = "Waiting for terminal code page " .. page
                return
            end
            local pooled = b.read_u64(instance + POOL_CACHE + stage * 8)
            if not pooled or pooled == 0 then
                self.status = "Terminal stage " .. (stage + 1) .. "/" .. stages .. " is not drawn yet"
                return
            end
            record = ptr(instance + POOL_CACHE + stage * 8)
            kind = u32(record)
        end
        -- A pool that drew nothing leaves type 1, which no handler takes: unknown.
        local class = STAGE_CLASS[kind] or (kind >= 2 and kind <= 32 and "puzzle") or "unknown"
        if class ~= "arrows" and seen ~= instance .. ":" .. stage then
            seen = instance .. ":" .. stage
            event("Terminal stage " .. (stage + 1) .. "/" .. stages .. ": type " .. kind .. " (" .. class .. ")")
        end
        if class == "puzzle" then
            return finish_puzzle(base, manager, index, instance, entity, stage, stages, kind)
        end
        if class ~= "arrows" then
            self.status = "Terminal stage " .. (stage + 1) .. "/" .. stages .. " is "
                .. (class == "wait" and "a countdown or outside step" or class == "interaction"
                    and "finished by interacting" or "of unknown type " .. kind)
            return
        end
        local arrows = ARROWS[kind]
        local ready, page
        if arrows.group then
            ready, page = group_ready(base, arrows.group)
        else
            ready, page = guards_ready(base)
        end
        if not ready then
            self.status = "Waiting for terminal code page " .. page
            return
        end
        local length = u32(record + arrows.length)
        assert(length >= 1 and length <= arrows.max, "Invalid terminal code length")
        local state = instance + STATE_BASE + stage * STATE_SIZE
        for i = 1, length do
            local d = u32(state + 4 * i)
            assert(d >= 1 and d <= 4, "Invalid terminal direction")
        end
        local progress = u32(state)
        -- A wrong arrow sets progress to -1 and starts the reset timer.
        if progress == 0xffffffff or float(state + arrows.error) > 0 then
            self.status = "Wrong arrow; waiting for the terminal to reset"
            return
        end
        if float(state + arrows.gate) > 0 then
            self.status = "Terminal not accepting input yet"
            return
        end
        if progress >= length then
            self.status = "Code entered; waiting for the terminal"
            return
        end
        local label = (stage + 1) .. "/" .. stages
        local host = u32(entity + 0x14) % 2 == 1
        if entering or not host then
            local stage_key = instance .. ":" .. stage
            if given_up and given_up.key == stage_key then
                self.status = given_up.status
                return
            end
            return enter_arrow(base, manager, entity, arrows, kind, state, progress, length, label, stage_key, host)
        end
        if not b.replace_bytes(state, le32(progress), le32(length), true) then
            self.status = "Terminal progress changed; retrying"
            return
        end
        self.status = "Completed terminal code stage " .. label .. " (" .. length .. " arrows)"
        event(self.status .. "; terminal " .. index)
    end
    local function poll()
        local base = b.base
        self.injecting, self.detail = false, nil
        if u32(ptr(base + GAME_STATE) + 0xae30c) ~= 4 then
            self.status = "Not in gameplay"
            return
        end
        local manager = b.pointer(base + MANAGER)
        if not manager then
            self.status = "No terminals"
            return
        end
        local count = u32(manager + 0x30)
        if count == 0 then
            self.status = "No terminals"
            return
        end
        assert(count <= MAX_INSTANCES, "Invalid terminal count")
        local key = local_key(base)
        local instances, entities = ptr(manager + 0x68), ptr(manager + 0x58)
        -- A finished puzzle can release the player before it is seen in use again.
        if attempt and attempt.instance >= instances and attempt.instance < instances + count * INSTANCE_SIZE
            and u32(attempt.instance + 0x404) > attempt.stage then
            puzzle_done()
        end
        local busy, last = {}, nil
        for index = 0, count - 1 do
            local instance = instances + index * INSTANCE_SIZE
            local who, used = u32(instance + 0x161c), b.read_u8(instance + 0x1620)
            if who == key and used == 1 then
                return complete(base, manager, index, instance, ptr(entities + 8 * index))
            end
            -- A closed terminal keeps its last interactor's key with in-use 0.
            if (used or 0) ~= 0 and #busy < 4 then
                busy[#busy + 1] = string.format("#%d by %s (in use %s)", index,
                    who == key and "local key" or string.format("0x%x", who), tostring(used))
            elseif who == key and not last then
                last = string.format(" (#%d last used by the local player)", index)
            end
        end
        -- Say why: no terminal open (the usual case), one open under another key,
        -- or one under the local key whose in-use byte is not 1.
        self.status = "Waiting for a terminal"
        self.detail = string.format("%d terminal%s, local key 0x%x; ", count, count == 1 and "" or "s", key)
            .. (#busy == 0 and "none open" .. (last or "") or "open: " .. table.concat(busy, ", "))
        if #busy > 0 and self.detail ~= self.logged_detail then
            self.logged_detail = self.detail
            event("Terminal open but not taken: " .. self.detail)
        end
    end
    function self.update(dt)
        clock = clock + (type(dt) == "number" and math.max(0, math.min(dt, 1)) or 1 / 60)
        if clock < next_poll then
            return
        end
        next_poll = clock + 0.1
        local api = rawget(_G, "DiversBestFriend")
        local function setting(key)
            local menu = type(dbf_options_menu) == "function" and dbf_options_menu() or nil
            local value = menu and menu.get("native_stratagem_radial." .. key)
            if value == nil then
                value = api and api[key]
            end
            if value == nil then
                value = (mod.config.preferences or {})[key]
            end
            return value
        end
        local enabled = setting("auto_terminal_complete") == true
        entering, randomize = setting("terminal_input") == 2, setting("randomize_input_delay") == true
        interval_ms = setting("input_interval_ms")
        if type(interval_ms) ~= "number" or interval_ms ~= interval_ms or interval_ms < 0 or interval_ms > 250 then
            interval_ms = 70
        end
        if self.disabled then
            self.status = "refused"
            self.reason = self.disabled
            publish()
            return
        end
        if not enabled or (api and api.enabled == false) then
            self.status = "off"
            publish()
            return
        end
        if not b then
            local ok, value = pcall(factories.native_backend)
            if not ok then
                self.status = "waiting_native"
                self.reason = tostring(value)
                next_poll = clock + 1
                publish()
                return
            end
            b = value
        end
        local ok, why = pcall(poll)
        if ok then
            self.reason = self.detail
        else
            self.status = "refused"
            self.reason = tostring(why)
            next_poll = clock + 1
        end
        -- While entering: the next arrow after the pace (0 = next frame).
        if ok and self.injecting then
            next_poll = clock + self.pace
        end
        publish()
    end
    return self
end
return M
