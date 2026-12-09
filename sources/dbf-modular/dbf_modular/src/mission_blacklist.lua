local CATALOG = mod.require("src/stratagems.lua")
local mission_blacklist_names = {
    [5] = "ORBITAL ILLUMINATION FLARE",
    [7] = "EXTRACTION BEACON",
    [11] = "RAISE FLAG",
    [18] = "BUG THUMPER",
    [21] = "SEISMIC PROBE",
    [31] = "SEAF Artillery",
    [32] = "DARK FLUID BACKPACK",
    [36] = "Resupply",
    [39] = "OIL RIG EXTRACT",
    [45] = "HELLBOMB",
    [52] = "DATA JACK",
    [54] = "Eagle Rearm",
    [71] = "TCS 03 THUMPER",
    [78] = "PROSPECTING DRILL",
    [80] = "CARGO CONTAINER",
    [81] = "BUG PLUG",
    [85] = "Cyborg Carry Data",
    [87] = "SHOULDER MOUNTED CAMERA",
    [88] = "Carry Data",
    [93] = "JAMMED PINATA",
    [94] = "RAISE FLAG NO CLEAR AREA",
    [95] = "REMOTE EXPLOSIVES",
    [103] = "POISON DRILL",
    [107] = "EMERGENCY EXTRACTION BEACON",
    [112] = "MOBILE COMMS RELAY",
    [113] = "Carpet Bombing Run",
    [119] = "Scrambler",
    [122] = "IMMEDIATE EXTRACTION BEACON",
    [134] = "SPIRE STERILIZER",
    [135] = "CALL IN DESTROYER",
    [136] = "Reinforce",
    [142] = "Upload Discovery",
    [143] = "DRILLING CHARGE",
    [147] = "Nuke",
    [153] = "CARGO CONTAINER",
    [163] = "SOS Beacon",
    [166] = "EXTRACTION",
}
-- Option ids keep the 26568081 kind numbers (settings/schema.lua aliases them to kind_<n>).
local LEGACY = { [5] = 5, [7] = 7, [11] = 11, [18] = 17, [21] = 19, [31] = 29, [32] = 30, [36] = 34, [39] = 37, [45] = 43, [52] = 49, [54] = 51, [71] = 67, [78] = 73, [80] = 74, [81] = 75, [85] = 79, [87] = 81, [88] = 82, [93] = 87, [94] = 88, [95] = 89, [103] = 97, [107] = 101, [112] = 105, [113] = 106, [119] = 111, [122] = 114, [134] = 125, [135] = 126, [136] = 127, [142] = 131, [143] = 132, [147] = 135, [153] = 141, [163] = 149, [166] = 152 }
-- Settings migration and persistence belong to the one Store. Availability
-- remains the original native reader's equipped-protected kind list.
local kinds = {}
for kind in pairs(mission_blacklist_names) do
    kinds[#kinds + 1] = kind
end
table.sort(kinds)
local function mission_blacklist_settings(menu, state, available)
    if state.owner ~= menu then
        state.owner = menu
        state.registered = {}
        state.enabled = {}
        state.dirty = true
        state.ready = false
    end
    local valid = type(menu) == "table"
        and menu.unified == true
        and type(menu.get) == "function"
        and type(menu.register_option) == "function"
        and type(menu.on_change) == "function"
    if valid and (state.dirty or not state.ready) then
        state.ready = true
        for _, kind in ipairs(kinds) do
            local id = "native_stratagem_radial."
                .. (kind == 163 and "hide_sos" or kind == 54 and "hide_eagle_rearm" or "mission_kind_" .. LEGACY[kind])
            if not state.registered[kind] then
                local accepted = menu.register_option(
                    id,
                    { type = "toggle", label = mission_blacklist_names[kind], default = false }
                )
                if accepted == true then
                    state.registered[kind] = menu.on_change(id, function()
                        if state.owner == menu then
                            state.dirty = true
                        end
                    end) == true
                end
            end
            local value = state.registered[kind] and menu.get(id)
            if type(value) == "boolean" then
                state.enabled[kind] = value
            else
                state.enabled[kind] = nil
            end
            if not state.registered[kind] or type(value) ~= "boolean" then
                state.ready = false
            end
        end
        state.dirty = false
    elseif not valid then
        state.ready = false
        for kind in pairs(state.enabled or {}) do
            state.enabled[kind] = nil
        end
    end
    local excluded = {}
    for _, kind in ipairs(available or {}) do
        if valid and mission_blacklist_names[kind] and state.enabled[kind] and state.registered[kind] then
            excluded[kind] = true
        end
    end
    local prior = state.excluded
    local same = prior ~= nil
    for kind in pairs(excluded) do
        if not prior or not prior[kind] then
            same = false
            break
        end
    end
    if same then
        for kind in pairs(prior) do
            if not excluded[kind] then
                same = false
                break
            end
        end
    end
    state.excluded = same and prior or excluded
    state.available_input = available
    return state.excluded
end
return { mission_blacklist_names = mission_blacklist_names, mission_blacklist_settings = mission_blacklist_settings }
