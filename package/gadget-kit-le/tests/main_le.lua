-- Run from the staged LE kit folder: luajit tests/main_le.lua. LE's main.lua lifecycle with every module stubbed
-- except the warm-up site table: the code warm-up runs as in the full kit (waits for warm_context, then one step per
-- frame), the loadout editor gets game_parts, and nothing of the Unlocks or Gameplay pages is required.
local logs,required,calls={},{},{}
local context=false
local warm={done=false,index=0,steps=0}
function warm:step()
 self.steps=self.steps+1;self.index=self.index+1
 if self.fail then error('page refused') end
 if self.index>=3 then self.done=true end
end
local stubs={
 ['src/backend.lua']={new=function(log)return {mem={begin_frame=function()calls.frames=(calls.frames or 0)+1 end},
  warm_context=function()return context end}end},
 ['src/loadout_catalogue.lua']={hidden={'hidden'}},
 ['src/loadout_parts.lua']={weapons={'static'}},
 ['src/armory_weapons.lua']={new=function(host,hidden,weapons)
  assert(host.warm_context and hidden[1]=='hidden' and weapons[1]=='static')
  return {game_parts=function(_,id)calls.parts=id;return {1,2},{0}end,
   set_enabled=function()error('LE never starts the Armory registration')end}end},
 ['src/first_person.lua']={enable=function()calls.fp_enable=true end,update=function()calls.fp_update=(calls.fp_update or 0)+1 end,
  shutdown=function()return true end,poll_cleanup=function()return true end},
 ['src/spawner.lua']={new=function(log,options)
  assert(options.extra_weapons[1]=='hidden' and type(options.game_parts)=='function')
  calls.game_parts=options.game_parts
  return {loadout_editor=function()return 'editor' end,update=function()end,shutdown=function()calls.spawner_down=true end}end},
 ['src/code_warmup.lua']={new=function(options)
  assert(type(options.sites.stamp)=='number' and #options.sites.sites>0,'the kit\'s own site table')
  calls.sites=#options.sites.sites;return warm end},
 ['src/mcm.lua']={new=function(log,spawner,editor)
  assert(editor=='editor')
  return {update=function()return true end,refresh_status=function()end,begin_shutdown=function()end,shutdown=function()return true end}end},
}
mod={log=function(m)logs[#logs+1]=m end,require=function(name)
 required[name]=true
 if name=='src/code_warmup_sites.lua' then return dofile(name) end
 return assert(stubs[name],'LE requires '..name)
end}
local main=dofile('main.lua')
assert(main.name=='Goose Gadget Kit LE')
main.on_enable()
assert(logs[#logs]:find('Spawner, First Person',1,true) and calls.fp_enable and calls.sites>0)
for _,name in ipairs({'src/controller.lua','src/core.lua','src/equipment.lua','src/objectives.lua','src/rapid_vent.lua','src/freezes.lua'})do
 assert(not required[name],name..' must not load')
end
local list,defaults=calls.game_parts(42)
assert(list[2]==2 and defaults[1]==0 and calls.parts==42,'loadout editor reads the game\'s part rows')
-- No live actor yet: the warm-up waits (polled twice a second).
for _=1,40 do main.on_update(1/60) end
assert(warm.steps==0)
context=true
main.on_update(0.5);assert(warm.steps==1,'first page once a live actor is seen')
main.on_update(1/60);main.on_update(1/60);assert(warm.steps==3 and warm.done,'then one page per frame')
main.on_update(1/60);assert(warm.steps==3,'done stays done')
assert(calls.frames>=44 and calls.fp_update>=44)
assert(main.on_disable()==true and calls.spawner_down)
-- Enable again; a step that raises stops the warm-up with one line, and the kit keeps running.
warm.done,warm.index,warm.steps,warm.fail=false,0,0,true
main.on_enable();main.on_update(0.5)
assert(warm.done and logs[#logs]:find('Code warm-up stopped:',1,true))
main.on_update(1/60);assert(warm.steps==1)
assert(main.on_cleanup_poll()==true)
print('Gadget Kit LE main: code warm-up waits for a live actor then one page per frame, game part rows for the loadout editor, no Unlocks or Gameplay modules, re-enable and cleanup passed')
