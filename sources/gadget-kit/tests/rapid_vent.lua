-- Rapid Vent: with the LAS-22 Shear in hand and RELOAD held, falling heat falls three times as fast.
local vent_module=dofile('src/rapid_vent.lua')
local f32,bytes32=vent_module.f32,vent_module.bytes32
assert(f32(bytes32(73.5))==73.5 and f32(bytes32(0))==0 and math.abs(f32(bytes32(0.3617))-0.3617)<1e-6)
assert(bytes32(1)=='\0\0\128\63' and bytes32(100)=='\0\0\200\66' and f32('\0\0\122\68')==1000)
local function le(n) return string.char(n%256,math.floor(n/256)%256,math.floor(n/65536)%256,math.floor(n/16777216)%256) end
local function word(s) local a,b,c,d=s:byte(1,4);return a+b*256+c*65536+d*16777216 end
local game,world,player,inventory,manager=0x10000000,0x20000000,0x30000000,0x31000000,0x32000000
local rows,descriptors,records,second=0x33000000,0x34000000,0x35000000,0x36000000
local SHEAR=('7e3145a5baa4b948'):gsub('%x%x',function(p)return string.char(tonumber(p,16))end):reverse()
local function fixture()
    local pages,maps,pointers={}, {}, {}
    local function put(at,data) for i=1,#data do pages[at+i-1]=data:byte(i) end end
    local function get(at,n) local t={};for i=1,n do t[i]=string.char(pages[at+i-1] or 0) end;return table.concat(t) end
    local mem={writes=0}
    function mem:ptr(at) return pointers[at] end
    function mem:read(at,n) return get(at,n) end
    function mem:u32(at) return word(get(at,4)) end
    function mem:hashmap(at,key) return maps[at] and maps[at][key] end
    function mem:copy(at,data) self.writes=self.writes+1;put(at,data);return true,nil,#data end
    local host={mem=mem,held=false}
    function host:gameplay_context() return {game=game,world=world,player=player} end
    local unit,entity,weapon,other=7,70,700,701
    pointers[game+0x2EC4B68]=inventory;pointers[inventory+80]=rows;pointers[game+0x2EC51A8]=manager
    pointers[manager+0x40]=descriptors;pointers[manager+0x50]=records;pointers[manager+0x58]=second
    put(player+0x3A8,le(unit));maps[world+0xF89888]={[unit]=3};put(world+0xF998D8+3*24+8,le(entity))
    maps[inventory+40]={[entity]=2}
    put(rows+2*48,le(weapon)..le(other)..string.rep('\0',20)..le(1))
    put(manager+0x10,le(2));maps[manager+0x28]={[weapon]=1}
    pointers[descriptors+8]=0x37000000;put(0x37000000,SHEAR..le(weapon))
    local record,copy=records+72,second+12
    local function heat(value)
        if value then
            put(record,bytes32(1)..bytes32(value)..bytes32(value));put(record+0x30,bytes32(value/100))
            put(record+0x38,bytes32(value*10)..bytes32(value*10));put(copy+4,bytes32(value))
        end
        return f32(get(record+4,4))
    end
    local feature=vent_module.new(host,function() return host.held end)
    return {host=host,feature=feature,heat=heat,get=get,put=put,record=record,copy=copy,rows=rows,weapon=weapon}
end
local function near(a,b) return math.abs(a-b)<1e-3 end
local f=fixture();local host,feature,heat=f.host,f.feature,f.heat
-- Off, or the key up: nothing is written.
heat(80);host.held=true;feature:update(0.016);heat(79.75);feature:update(0.016);assert(host.mem.writes==0)
feature:set_enabled(true);host.held=false
heat(80);feature:update(0.016);heat(79.75);feature:update(0.016);assert(host.mem.writes==0)
-- Held while heat falls: the first frame only observes, then each frame's own drop is
-- tripled (200% faster), in every copy the game keeps.
host.held=true
heat(79.5);feature:update(0.016);assert(heat()==79.5 and host.mem.writes==0)
heat(79.25);feature:update(0.016);assert(near(heat(),78.75),heat())
assert(near(f32(f.get(f.record+8,4)),78.75) and near(f32(f.get(f.record+0x30,4)),0.7875))
assert(near(f32(f.get(f.record+0x38,4)),787.5) and near(f32(f.get(f.record+0x3C,4)),787.5))
assert(near(f32(f.get(f.copy+4,4)),78.75) and f.get(f.record,4)==bytes32(1))
-- The next natural drop is measured from the value the kit left behind.
heat(78.5);feature:update(0.016);assert(near(heat(),78.0),heat())
-- Rising heat (firing) is left alone; the fall after it is vented again.
local writes=host.mem.writes
heat(85);feature:update(0.016);assert(heat()==85 and host.mem.writes==writes)
heat(84.75);feature:update(0.016);assert(near(heat(),84.25))
-- Never below empty.
heat(0.25);feature:update(0.016);heat(0.05);feature:update(0.016);assert(heat()>=0 and heat()<=0.05)
-- A heatsink swap (overheated 100 straight to 0) is not a drop to extend.
heat(100);feature:update(0.016);writes=host.mem.writes
heat(0);feature:update(0.016);assert(heat()==0 and host.mem.writes==writes)
-- Overheated: pinned at 100, nothing to do.
heat(100);feature:update(0.016);heat(100);feature:update(0.016);assert(host.mem.writes==writes)
-- Another weapon type in hand, or copies that disagree: hands off.
heat(60);feature:update(0.016)
f.put(0x37000000,string.rep('\1',8));heat(59.75);feature:update(0.016);assert(heat()==59.75)
f.put(0x37000000,SHEAR);heat(59.5);feature:update(0.016);heat(59.25);feature:update(0.016);assert(near(heat(),58.75))
heat(59);f.put(f.record+0x38,bytes32(123));writes=host.mem.writes;feature:update(0.016);assert(host.mem.writes==writes)
assert(feature:status():find('Rapid vent'))
-- A weapon that is not in hand (slot 2 selected) is not vented.
heat(50);feature:update(0.016);f.put(f.rows+2*48+28,le(2));heat(49.75);writes=host.mem.writes;feature:update(0.016)
assert(host.mem.writes==writes)
-- Releasing the key forgets the last value; the first held frame only observes.
f.put(f.rows+2*48+28,le(1));host.held=false;heat(40);feature:update(0.016)
host.held=true;heat(30);writes=host.mem.writes;feature:update(0.016);assert(host.mem.writes==writes and heat()==30)
-- A game build whose inventory record is unchecked: nothing is read or written, and the status says why.
host.unchecked={inventory='the record changed'}
host.held=true;heat(30);feature:update(0.016);heat(29.75);writes=host.mem.writes;feature:update(0.016)
assert(host.mem.writes==writes and heat()==29.75)
assert(feature:status()=='Rapid vent: Not checked on this game build yet: the record changed',feature:status())
host.unchecked=nil;feature:update(0.016);heat(29.5);feature:update(0.016);assert(host.mem.writes>writes,'venting resumes once the record is checked')
print('Rapid vent passed')
