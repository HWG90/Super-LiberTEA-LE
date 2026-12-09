-- Equipped-slot shortcut on build 26926980: the payload sources are appended in
-- a run-time order, so the equipped four are the non-mission-table entries.
local Support = assert(loadfile("tests/support.lua"))()
local context = Support.project()
local Input = context.require("src/input.lua")
local checks = 0
local function eq(actual, expected, why)
    checks = checks + 1
    if actual ~= expected then
        error((why or "mismatch") .. ": expected " .. tostring(expected) .. ", got " .. tostring(actual), 2)
    end
end
local shared = { [16] = true, [77] = true, [15] = true, [138] = true }
-- In the ship (live 2026-12-08): only the four equipped entries.
local slots = Input.equipped_slots({ 3, 151, 70, 127 }, shared)
eq(#slots, 4, "ship payload")
eq(slots[1], 3, "slot 1")
eq(slots[4], 127, "slot 4")
-- Mission entries first (the 26568081 order) or after the loadout: the same four.
slots = Input.equipped_slots({ 16, 77, 15, 138, 3, 151, 70, 127 }, shared)
eq(slots[1] .. "," .. slots[2] .. "," .. slots[3] .. "," .. slots[4], "3,151,70,127", "mission first")
slots = Input.equipped_slots({ 3, 151, 70, 127, 16, 77, 15, 138 }, shared)
eq(slots[1] .. "," .. slots[2] .. "," .. slots[3] .. "," .. slots[4], "3,151,70,127", "loadout first")
-- Any other count of non-mission entries is refused.
for _, kinds in ipairs({ { 16, 77, 3, 151, 70 }, { 16, 3, 151, 70, 127, 99 } }) do
    local ok, why = pcall(Input.equipped_slots, kinds, shared)
    eq(ok, false, "refused " .. #kinds)
    eq(tostring(why):find("Equipped stratagem slots unavailable", 1, true) ~= nil, true, "refusal message")
end
print("Equipped slots: " .. checks .. " checks")
