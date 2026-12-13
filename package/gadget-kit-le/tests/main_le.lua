-- Run from the staged LE kit folder: luajit tests/main_le.lua. LE's main.lua lifecycle with the Unlocks page's own
-- modules as shipped (controller, core, freezes, the Armory weapon registration with the kit's catalogue and part
-- tables, remembered equipment, LE's mcm.lua and its stratagem menu) and the rest stubbed: a backend whose account
-- catalogue is two weapon rows (as the kit's tests/unlock_persistence.lua), First Person, the Spawner and the code
-- warm-up. Checks: the Unlocks controller loads and unlocks through MCM, the Armory registration adds nothing on this
-- build and nothing for the LAS-22 Shear (a released weapon), nothing of the Gameplay page starts, the code warm-up
-- runs as in the full kit, and disable restores what the controller owned.
local SHEAR_ID,SHEAR_TYPE=2112173638,'7e3145a5baa4b948'
local logs,required,calls={},{},{}
local context=false
local warm={done=false,index=0,steps=0}
function warm:step()
 self.steps=self.steps+1;self.index=self.index+1
 if self.fail then error('page refused') end
 if self.index>=3 then self.done=true end
end
-- The account catalogue: one weapon the player owns, one locked.
local generation,valid=1,true
local rows={{address=100,identity='owned',category='weapons',state=2,amount=1,max_amount=1},
 {address=200,identity='locked',category='weapons',state=1,amount=0,max_amount=1}}
local mem={writes=0}
function mem:begin_frame()calls.frames=(calls.frames or 0)+1 end
function mem:ptr()return nil end
function mem:u32()return nil end
function mem:read()return nil end
function mem:copy()self.writes=self.writes+1;return false,'the test memory takes no writes' end
local backend={mem=mem,constants={},captures=0}
function backend:warm_context()return context end
function backend:account_context()if valid then return {generation=generation,game=0,account=0,count=0}end;return nil,'Loading' end
function backend:same_context(a,c)return a and c and a.generation==c.generation end
function backend:capture()
 self.captures=self.captures+1
 local s={context=self:account_context(),records={}}
 for _,r in ipairs(rows)do local n={};for k,v in pairs(r)do n[k]=v end;s.records[#s.records+1]=n end
 return s
end
function backend:adapter(s)
 local io={}
 local function current(row)for _,r in ipairs(rows)do if r.address==row.address and r.identity==row.identity then return r end end end
 function io.matches(row)return current(row)~=nil end
 function io.read(row,field)local r=current(row);return r and r[field]end
 function io.write(row,field,value)local r=current(row);if not r then return false end;r[field]=value;return true end
 return io
end
local armory,unreleased
local real={['src/controller.lua']=true,['src/core.lua']=true,['src/freezes.lua']=true,['src/loadout_catalogue.lua']=true,
 ['src/loadout_parts.lua']=true,['src/equipment.lua']=true,['src/mcm.lua']=true,['src/spawner/stratagem_menu.lua']=true,
 ['src/code_warmup_sites.lua']=true}
local fp_pages={{id='first_person',name='First Person',controls={}}}
local stubs={
 ['src/backend.lua']={new=function(log)return backend end},
 ['src/armory_weapons.lua']=true,
 ['src/equipment_backend.lua']={new=function(host)assert(host==backend)
  return {capture=function()return nil,'Waiting for ship equipment' end,restore=function()return false,'not in this test' end}end},
 ['src/first_person.lua']={enable=function()calls.fp_enable=true end,update=function()calls.fp_update=(calls.fp_update or 0)+1 end,
  shutdown=function()return true end,poll_cleanup=function()return true end,pages=function()return fp_pages end,
  attach=function()end,revision=function()return 1 end,changed=function()end},
 ['src/spawner.lua']={new=function(log,options)
  calls.game_parts=options.game_parts;calls.extra=options.extra_weapons
  return {loadout_editor=function()return nil end,update=function()end,shutdown=function()calls.spawner_down=true end,
   set_enabled=function()end,choices=function()return {'A'}end,stratagem_groups=function()return {}end,
   status=function()return ''end,stratagem_status=function()return ''end}end},
 ['src/code_warmup.lua']={new=function(options)
  assert((type(options.sites.stamp)=='number' or type(options.sites.label)=='string') and #options.sites.sites>0,'the kit\'s own site table')
  calls.sites=#options.sites.sites;return warm end},
}
mod={config={},log=function(m)logs[#logs+1]=m end,set=function()return true end,require=function(name)
 required[name]=true
 if real[name] then return dofile(name) end
 if name=='src/armory_weapons.lua' then
  -- The shipped module; its new() is watched for what main.lua hands it.
  armory=armory or dofile(name)
  return {new=function(host,weapons,parts)
   calls.candidates,calls.parts=weapons,parts
   unreleased=armory.new(host,weapons,parts);return unreleased end,unchecked=armory.unchecked}
 end
 return assert(stubs[name],'LE requires '..name)
end}
-- The fake DBF-MCM: every control's default, as the kit's own MCM tests do.
local spec,values
DBFMCM={mods={},is_open=function()return false end,close=function()return true end}
function DBFMCM.register(sp)
 spec=sp;values={};local controls={}
 for _,page in ipairs(sp.pages)do for _,control in ipairs(page.controls)do
  if control.id then values[control.id]=control.default;controls[control.id]=control end end end
 local h={get=function(id)return values[id]end,unregister=function()DBFMCM.mods[sp.id]=nil;return true end}
 DBFMCM.mods[sp.id]={handle=h,pages=sp.pages,controls=controls}
 return h
end

local main=dofile('main.lua')
assert(main.name=='Goose Gadget Kit LE')
main.on_enable()
assert(logs[#logs]:find('Unlocks, Spawner, First Person',1,true) and calls.fp_enable and calls.sites>0)
local preflight=false
for _,line in ipairs(logs)do preflight=preflight or line:find('Read-only catalogue preflight ready: 2 ',1,true)~=nil end
assert(preflight and backend.captures>=1,'the catalogue preflight runs')
-- The Unlocks page's modules are loaded; the Gameplay page's own are not.
for _,name in ipairs({'src/controller.lua','src/core.lua','src/freezes.lua','src/armory_weapons.lua','src/loadout_catalogue.lua',
  'src/loadout_parts.lua','src/equipment.lua','src/equipment_backend.lua','src/mcm.lua'})do
 assert(required[name],name..' must load')
end
for _,name in ipairs({'src/objectives.lua','src/rapid_vent.lua','src/extraction.lua','src/passive_ai.lua'})do
 assert(not required[name],name..' must not load')
end
assert(spec.pages[1].name=='Unlocks' and spec.pages[2].name=='Spawner' and spec.pages[#spec.pages].id=='first_person')
for _,page in ipairs(spec.pages)do assert(page.id~='gameplay')end
-- The LAS-22 Shear is a released weapon: no candidate, no parts of the kit's own.
assert(#calls.candidates>0 and calls.candidates==calls.extra)
for _,row in ipairs(calls.candidates)do assert(row.id~=SHEAR_ID and row.type~=SHEAR_TYPE,'the Shear is not a candidate')end
assert(calls.parts[SHEAR_ID]==nil,'no parts of the kit\'s own for the Shear')
assert(type(armory.unchecked)=='string','released.10 holds the Armory registration back on 8.0.0')

-- Off by default: nothing is touched.
for _=1,10 do main.on_update(0.1) end
assert(rows[2].state==1 and unreleased.wanted==false)
-- Unlocks > Enabled (Weapons is on by default): the controller unlocks the locked row; the Armory registration is
-- asked for and adds nothing (this game build's records are unchecked), so nothing is registered for any weapon.
values.enabled=true
for _=1,40 do main.on_update(0.1) end
assert(rows[2].state==2 and rows[2].amount==1,'the Unlocks controller unlocks the locked row')
assert(unreleased.wanted==true and unreleased:is_clean() and mem.writes==0,'the Armory registration writes nothing')
assert(unreleased:status():find('nothing is added',1,true),unreleased:status())
main.on_update(0.1)
local status=DBFMCM.mods.goose_temporary_unlocks.controls.runtime_status.label
assert(status:find('Unreleased weapons: Not checked on this game build yet',1,true),status)
-- No live actor yet: the warm-up waits (polled twice a second).
assert(warm.steps==0)
context=true
main.on_update(0.5);assert(warm.steps==1,'first page once a live actor is seen')
main.on_update(1/60);main.on_update(1/60);assert(warm.steps==3 and warm.done,'then one page per frame')
main.on_update(1/60);assert(warm.steps==3,'done stays done')
assert(calls.frames>=50 and calls.fp_update>=50)
-- Disable: the controller restores what it owned, over as many cleanup polls as it takes.
local done=main.on_disable()
for _=1,200 do if done==true then break end;done=main.on_cleanup_poll() end
assert(done==true and calls.spawner_down,'cleanup completes')
assert(rows[2].state==1 and rows[2].amount==0,'disable restores the locked row')
-- Enable again; a step that raises stops the warm-up with one line, and the kit keeps running.
warm.done,warm.index,warm.steps,warm.fail=false,0,0,true
main.on_enable();main.on_update(0.5)
assert(warm.done and logs[#logs]:find('Code warm-up stopped:',1,true))
main.on_update(1/60);assert(warm.steps==1)
done=main.on_cleanup_poll()
for _=1,200 do if done==true then break end;done=main.on_cleanup_poll() end
assert(done==true)
print('Gadget Kit LE main: Unlocks controller loads (catalogue preflight, unlock through MCM, restore on disable), Armory registration adds nothing on 8.0.0 and nothing for the LAS-22 Shear, no Gameplay modules, code warm-up, re-enable and cleanup passed')
