-- Goose Gadget Kit LE (Super LiberTEA - LE): the full kit's main.lua (0.5.44-released.10) without the Gameplay page's
-- modules: Complete all objectives (objectives.lua) and Rapid Vent (rapid_vent.lua) never start. Everything else runs
-- as in the full kit: the catalogue preflight, the Unlocks controller with its Armory weapon registration (released
-- weapons are the game's own), remembered equipment, the Spawner with its loadout editor, First Person, the code
-- warm-up and the per-frame read cache. The controller still creates the kit's holds (freezes.lua); with no Gameplay
-- page they are never set, so they read nothing and Passive AI / Instant Extraction are never loaded.
local controller, menu, backend, first_person, equipment, spawner, warm
local stopping = false
local warm_wait
local function log(message) mod.log(tostring(message)) end
local function shutdown(qualified_poll)
    if backend and backend.mem.begin_frame then backend.mem:begin_frame() end
    stopping = true
    if equipment then equipment:shutdown() end
    if spawner then spawner:shutdown() end
    if menu then menu:begin_shutdown() end
    local fp_done,fp_why=true,nil
    if first_person then
        if qualified_poll==true and first_person.poll_cleanup then fp_done,fp_why=first_person.poll_cleanup()
        else fp_done,fp_why=first_person.shutdown()end
    end
    if controller then
        local called, done, why = pcall(controller.shutdown, controller)
        if not called then return false, tostring(done) end
        if done ~= true then return false, why or 'Goose Gadget Kit restoration is pending' end
    end
    if fp_done~=true then return false,fp_why end
    if menu then
        local done, why = menu:shutdown()
        if done ~= true then return false, why end
    end
    controller, menu, spawner, warm = nil, nil, nil, nil
    return true
end
return {
    live_lua_api = 1,
    name = 'Goose Gadget Kit LE',
    author = 'Goose',
    on_enable = function()
        assert(not controller, 'Previous Goose Gadget Kit cleanup has not completed')
        stopping = false
        backend=mod.require('src/backend.lua').new(log)
        local captured,why=backend:capture()
        if captured then
            log('Read-only catalogue preflight ready: '..#captured.records..' equipment/parent rows; master switch remains in MCM')
            local census=backend.weapon_census
            if census then
                local kinds,resident={},{}
                for kind=1,backend.constants.weapon_kinds-1 do
                    kinds[#kinds+1]=kind..'='..(census.kinds[kind] or 0)
                    if census.resident[kind] then resident[#resident+1]=kind end
                end
                log('Equipment catalogue kinds '..table.concat(kinds,' ')..'; backpack kind '
                    ..(resident[1] and table.concat(resident,',') or 'not found')..'; '..census.other_rows
                    ..' account row(s) of other kinds above 4 go with Weapons, '..census.other_left..' left to the game')
            end
            for kind,count in pairs(backend.unknown_kit_types or {}) do
                log('Armor kit slot type '..kind..' is new to this kit: '..count..' item(s) left to the game')
            end
        else log('Read-only catalogue preflight: '..tostring(why)) end
        local hidden=mod.require('src/loadout_catalogue.lua').hidden
        local unreleased=mod.require('src/armory_weapons.lua').new(backend,hidden,mod.require('src/loadout_parts.lua').weapons)
        controller = mod.require('src/controller.lua').new(backend, log, unreleased)
        equipment=mod.require('src/equipment.lua').new(mod.require('src/equipment_backend.lua').new(backend),mod,log)
        first_person=mod.require('src/first_person.lua')
        first_person.enable()
        spawner = mod.require('src/spawner.lua').new(log,{extra_weapons=hidden,
            game_parts=function(id) return unreleased:game_parts(id) end})
        -- One ret per cold code page a kit witness needs, one touch per frame once the game has a world and a local
        -- player (backend:warm_context; not gameplay_context, which itself waits on the catalogue pages). Gate pages first.
        warm = mod.require('src/code_warmup.lua').new({sites=mod.require('src/code_warmup_sites.lua'),log=log})
        menu = mod.require('src/mcm.lua').new(controller, log, spawner, spawner:loadout_editor())
        menu:update(0)
        log('Loaded (Unlocks, Spawner, First Person); use MCM > Goose Gadget Kit > Enabled')
    end,
    on_update = function(dt)
        if not controller or stopping then return end
        if backend.mem.begin_frame then backend.mem:begin_frame() end
        -- Look for a live actor twice a second; while one is seen, one page per frame.
        if warm and not warm.done then
            warm_wait = (warm_wait or 0) + (tonumber(dt) or 0)
            if warm.index > 0 or warm_wait >= 0.5 then
                warm_wait = 0
                if backend:warm_context() then
                    local ok, why = pcall(warm.step, warm)
                    if not ok then log('Code warm-up stopped: '..tostring(why)); warm.done = true end
                end
            end
        end
        menu:update(dt)
        controller:update(dt)
        equipment:update(dt,controller:equipment_ready(),controller.categories)
        first_person.update()
        spawner:update(dt)
        menu:refresh_status()
    end,
    on_disable = shutdown,
    on_cleanup_poll = function()return shutdown(true)end,
}
