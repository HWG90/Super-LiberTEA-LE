local O=dofile('src/objectives.lua')
local game=0x10000000
local manager,entities,instances,records=0x20000000,0x21000000,0x22000000,0x23000000
local state,mode=0x30000000,0x40000000
local p,w,bytes,map={},{},{},{}
local calls={}
local function objective(i,key,s,flags)
 p[entities+i*8]=0x50000000+i*0x100
 w[0x50000000+i*0x100+8]=key;w[0x50000000+i*0x100+0x14]=flags
 w[records+i*0x60+0x20]=s;w[instances+i*0x1078+0x1018]=s
 map[key]=i
end
local function reset()
 p={[game+0x2EC4730]=state,[game+0x2EC4AD0]=mode,[game+0x2EC5210]=manager,
  [manager+0x50]=entities,[manager+0x60]=instances,[manager+0x68]=records}
 w={[state+0xAE30C]=4,[mode+8]=1,[manager+0x18]=16,[manager+0x20]=4,[manager+0x24]=4}
 map={};calls={}
 objective(0,0xA0,0,1)     -- active, host-owned
 objective(1,0xA1,2,1)     -- already completed
 objective(2,0xA2,1,1)     -- inactive, host-owned
 objective(3,0xA3,0,0)     -- active, owned elsewhere
end
for _,pin in ipairs(O.fingerprints)do bytes[game+pin[1]]=pin.bytes end
local b={mem={},valid=true}
function b:gameplay_context()if self.valid then return {game=game}end;return nil,'The local player must host this session'end
function b:same_context(a,c)return a.game==c.game end
function b.mem:ptr(at)return p[at]end
function b.mem:u32(at)return w[at]end
b.mem.u8=b.mem.u32
function b.mem:read(at,n)local s=bytes[at];if s and #s==n then return s end end
function b.mem:hashmap(at,key)assert(at==manager+0x38);return map[key]end
local on_complete
function b.mem:complete_objective(g,m,key)
 assert(g==game and m==manager)
 calls[#calls+1]=key
 local i=map[key];w[records+i*0x60+0x20]=2
 if on_complete then on_complete(key)end
 return true
end
local function keys()local t={};for _,k in ipairs(calls)do t[#t+1]=string.format('%X',k)end;return table.concat(t,',')end

reset()
local o=O.new(b)
o:update(1);assert(o:status()=='1 of 4 objectives complete',o:status());assert(#calls==0,'Status reads never complete')
assert(o:request());assert(not select(1,o:request()),'One request at a time')
o:update(0);assert(keys()=='A0,A2',keys());assert(o:status()=='Completed 2 objectives',o:status())
o:update(1);assert(o:status()=='3 of 4 objectives complete; last request: Completed 2 objectives',o:status())
assert(o:request());o:update(0);assert(#calls==2 and o:status()=='Another player owns the remaining objectives',o:status())

-- A request outside a host mission is dropped, not kept for the next mission.
reset();o=O.new(b)
b.valid=false;assert(o:request());o:update(0);assert(o:status()=='The local player must host this session')
b.valid=true;o:update(1);assert(#calls==0 and o:status()=='1 of 4 objectives complete')
w[state+0xAE30C]=3;assert(o:request());o:update(0);assert(o:status()=='Waiting for a mission')
w[state+0xAE30C]=4;o:update(1);assert(#calls==0)

-- The map entry must name the row; 60CFE0 indexes the instances with it.
reset();o=O.new(b)
map[0xA0]=3;assert(o:request());o:update(0);assert(keys()=='A2',keys())
reset();o=O.new(b)
map[0xA0]=nil;map[0xA2]=nil;assert(o:request());o:update(0);assert(#calls==0 and o:status()=='Objectives changed; try again',o:status())

-- An objective completed by an earlier one's flow event is not completed twice.
reset();o=O.new(b)
on_complete=function(key)if key==0xA0 then w[records+2*0x60+0x20]=2 end end
assert(o:request());o:update(0);assert(keys()=='A0',keys())
on_complete=nil

-- Code witnesses: changed bytes always refuse. A packed page refuses for the code the
-- request calls; a layout witness still packed (60AF90 runs only when an objective fails)
-- does not block it. A refusal stays on the status line and is logged.
local optional=0
for _,pin in ipairs(O.fingerprints)do
 reset();local lines={};o=O.new(b,function(line)lines[#lines+1]=line end)
 bytes[game+pin[1]]=nil;assert(o:request());o:update(0)
 if pin.optional then
  optional=optional+1
  assert(keys()=='A0,A2' and o:status()=='Completed 2 objectives',o:status())
 else
  local want=string.format('Complete one objective yourself first, then try again (the game has not loaded its objective code yet: game+%X)',pin[1])
  assert(#calls==0 and o:status()==want,o:status())
  assert(lines[1]=='Mission Modification: '..want,tostring(lines[1]))
  o:update(1);assert(o:status()=='1 of 4 objectives complete; last request: '..want,o:status())
 end
 reset();o=O.new(b)
 bytes[game+pin[1]]=string.char((pin.bytes:byte(1)+1)%256)..pin.bytes:sub(2);assert(o:request());o:update(0)
 assert(#calls==0 and o:status():find('mismatch'),o:status())
 bytes[game+pin[1]]=pin.bytes
end
assert(optional==3 and not O.fingerprints[1].optional and O.fingerprints[6][1]==0x60AF90 and O.fingerprints[6].optional)

-- Bounds and layout.
reset();o=O.new(b);w[manager+0x24]=5;assert(o:request());o:update(0);assert(#calls==0 and o:status()=='Objective manager bounds changed')
reset();o=O.new(b);w[manager+0x18]=4096;o:update(1);assert(o:status()=='Objective manager bounds changed')
reset();o=O.new(b);w[records+0x60+0x20]=7;assert(o:request());o:update(0);assert(#calls==0 and o:status()=='Objective state layout changed')
reset();o=O.new(b);p[entities+8]=nil;assert(o:request());o:update(0);assert(#calls==0 and o:status()=='Objective row is unreadable')
reset();o=O.new(b);w[manager+0x24]=0;w[manager+0x20]=0;o:update(1);assert(o:status()=='No objectives in this mission')
reset();o=O.new(b);for i=0,3 do w[records+i*0x60+0x20]=2 end;assert(o:request());o:update(0)
assert(#calls==0 and o:status()=='All objectives are already complete',o:status())

-- Fresh session check between the scan and the calls.
reset();o=O.new(b)
local same=b.same_context;b.same_context=function()return false end
assert(o:request());o:update(0);assert(#calls==0 and o:status()=='Session changed; try again');b.same_context=same
o:shutdown();assert(o:status()=='Off' and not o.pending)
print('PASS: host-owned open objectives only, map/row identity, no double completion, dropped requests, called vs layout witnesses, sticky result, bounds and layout')
