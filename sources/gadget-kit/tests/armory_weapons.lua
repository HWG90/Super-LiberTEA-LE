-- Exercise the registered ship inventory, category ordering, authored presets and cleanup.
local armory=dofile('src/armory_weapons.lua')
-- The build gate: nothing is added while this game build is unchecked. The rest of the suite runs with it lifted.
assert(type(armory.unchecked)=='string','this build is marked unchecked')
local build_gate=armory.unchecked;armory.unchecked=nil
local shipped=dofile('src/loadout_catalogue.lua')
-- The LAS-22 Shear is released (Update 8.0.0): no candidate flag and no invented parts for it.
-- The registration itself is still exercised with the Shear's identity and the part list the kit
-- used before the release, as test data for "a candidate the game does not list".
assert(#shipped.hidden==2,'candidates')
for _,row in ipairs(shipped.hidden) do assert(row.id~=2112173638,'the Shear is not a candidate') end
local shipped_parts=dofile('src/loadout_parts.lua')
assert(shipped_parts.weapons[2112173638]==nil,'no invented parts for the Shear')
assert(shipped_parts.provisional[1934208922] and shipped_parts.weapons[1934208922])
local guns={{kind=1,name='LAS-22 SHEAR',id=2112173638,type='7e3145a5baa4b948',package='487bcf38276eb725'}}
for _,row in ipairs(shipped.hidden) do guns[#guns+1]=row end
local function le(n)
    return string.char(n%256,math.floor(n/256)%256,math.floor(n/65536)%256,math.floor(n/16777216))
end
local function word(s)
    local a,b,c,d=s:byte(1,4);return a+b*256+c*65536+d*16777216
end
local function raw(s) return (s:gsub('%x%x',function(pair)return string.char(tonumber(pair,16))end)) end
local C={account=0x301C198,account_count=0x1CE0,account_ready=0xD8A8C,records=0x1CE4,index=0xB9CE4,
    record_size=184,index_size=24,category_index=0xD1D48,weapons=0x2EC4E38,weapon_count=205,weapon_size=32,max_rows=4096}
local game,account,world,base=0x10000000,0x20000000,0x30000000,0x40000000
local catalogue,scene,menu,profile,mission=0x51000000,0x52000000,0x53000000,0x54000000,0x55000000
local stock,stock_levels,levels_at=0x56000000,0x57000000,account-0x18
local function le64(n) return le(n%4294967296)..le(math.floor(n/4294967296)) end
local function fixture(parts)
    local pages={}
    local function put(at,data)
        for i=1,#data do pages[at+i-1]=data:byte(i) end
    end
    local function get(at,n)
        local data={}
        for i=1,n do data[i]=string.char(pages[at+i-1] or 0) end
        return table.concat(data)
    end
    local pointers={[game+C.account]=account,[game+C.weapons]=catalogue,[game+0x2EC7478]=world,[world+0xF147B8]=base,
        [game+0x2EC4730]=scene,[game+0x301C0C0]=menu,[game+0x301C070]=profile,[game+0x301C0E8]=mission}
    local mem={writes=0}
    pointers[game+0x301C110]=levels_at
    function mem:ptr(at)
        if pointers[at] then return pointers[at] end
        local raw=get(at,8)
        local value=word(raw)+word(raw:sub(5))*4294967296
        return value~=0 and value or nil
    end
    function mem:read(at,n)return get(at,n)end
    function mem:u32(at)return word(get(at,4))end
    function mem:copy(at,data)
        self.writes=self.writes+1
        if self.fail==self.writes then
            put(at,data:sub(1,2));return false,'short copy',2
        end
        put(at,data);return true,nil,#data
    end
    local host={constants=C,mem=mem}
    -- The game's allocator: blocks it handed out and has not freed.
    local heap={live={[stock]=true},top=0x60000000}
    function heap.alloc(size,align)
        local at=heap.top;heap.top=at+math.ceil(size/4096+1)*4096;heap.live[at]=true;return at
    end
    function heap.free(at) assert(heap.live[at],'freed a block the game does not own');heap.live[at]=nil end
    host.allocator=heap
    function host:_span(at,n)return get(at,n)end
    function host:_module()return game end
    -- The whole run is a squad guest's: the host-only session refuses, the account session answers.
    function host:context()return nil,'The local player must host this session'end
    function host:account_context()return {game=game,account=account,count=mem:u32(account+C.account_count)}end
    function host:same_context(a,b)return a.count==b.count end
    put(scene+0xAE30C,le(3));put(account+C.account_ready,le(12));put(account+C.account_count,le(3))
    for i,k in ipairs({1,0,9}) do
        local identity=le(i-1)..le(i)..le(i)
        put(account+C.records+(i-1)*184,identity..le(k));put(account+C.index+(i-1)*24,identity)
    end
    for k=0,24 do put(account+0xD1CE4+k*4,le(k==0 and 0 or k==1 and 1 or k<=9 and 2 or 3)) end
    put(account+C.category_index,le(1)..le(0)..le(2))
    put(base-28,raw('d0f3a8eb4c444c4401000000d0f3a8eba8bd0e000100000000000000'))
    for i,item in ipairs(guns) do
        local key=raw(item.type):reverse()
        put(catalogue+i*32,le(item.id)..le(0)..key..le(item.kind))
        put(base+(i-1)*16,key..le(i));put(base+0x1880+i*0x1308,le(3)..le(100+i))
        put(base+0x1880+i*0x1308+0x12FC,le(0x9000+i))
        if i==1 then put(base+0x1880+i*0x1308+8,le(2)..le(841650739)) end -- a default that is a real part
    end
    -- Two stock weapon-level records, their progress slots, and the second one's three levels.
    put(levels_at,le(2)..le(0)..le64(stock)..le(2))
    local function record(id,index,kind,weapon,levels,count)
        return le(id)..le(index)..le(kind)..le(weapon)..string.rep('\0',0x4C)..le(1)..le64(levels)..le(count)..le(0)
    end
    put(stock,record(0xAAA1,0,3,0x111,0x57100000,1)..record(0xAAA2,1,2,0x777,stock_levels,3))
    for l=0,2 do put(stock_levels+l*0x848,le(l+1)..le(l==0 and 10 or 400)..le(l==0 and 3 or 1)) end
    -- The third level unlocks one part for 5000 of a currency.
    put(stock_levels+2*0x848+0x838,le64(0x57200000)..le(1))
    put(0x57200000,le(0xBEEF)..le(1)..le(0)..le(0xD7150EEC)..le(5000)..string.rep('\0',0x18)..le(1))
    -- A weapon without progress yet has an empty slot.
    put(account+0x4D4+24,le(0xAAA2)..le(1)..le(3)..le(0)..le(3)..le(0))
    return host,armory.new(host,guns,parts),put,get
end
local function snapshot(get)
    return table.concat({get(account+C.records,184*6),get(account+C.index,24*6),
        get(account+0xD1CE4,100+24),get(account+0x11A2DC,148*3),get(account+C.account_count,4)})
end
local host,feature,put,get=fixture()
local before=snapshot(get)
feature:set_enabled(true)
put(menu+0x4294,le(5));feature:update(1);assert(host.mem.writes==0)
put(menu+0x4294,le(0));put(scene+0xAE30C,le(4));feature:update(1);assert(host.mem.writes==0)
put(scene+0xAE30C,le(3));feature:update(1)
assert(host:account_context().count==6,feature:status())
for i,item in ipairs(guns) do
    local root=account+C.records+(i+2)*184
    assert(word(get(root+8,4))==item.id and word(get(root+12,4))==1 and word(get(root+20,4))==2)
    local pr=account+0x11A2DC+(i-1)*148
    assert(word(get(pr,4))==item.id and word(get(pr+4,4))==(item.kind==1 and 0 or 1))
    for p=0,2 do assert(word(get(pr+12+12+p*40,4))==100+i)end
end
assert(get(account+C.category_index,24)==le(1)..le(0)..le(3)..le(4)..le(5)..le(2))
local writes=host.mem.writes;feature:update(1);assert(host.mem.writes==writes)
put(profile+0x44,le(guns[3].id));feature:set_enabled(false);feature:update(1);assert(not feature:is_clean())
put(profile+0x44,le(0));put(mission+0x2ED00,le(1));put(mission+0x98,le(guns[3].id))
feature:update(1);assert(not feature:is_clean() and host:account_context().count==6)
put(mission+0x98,le(0));feature:update(1);assert(feature:is_clean() and snapshot(get)==before)
host,feature,put,get=fixture();before=snapshot(get)
feature:set_enabled(true);feature:update(1)
host.mem.fail=host.mem.writes+2
feature:set_enabled(false);feature:update(1)
assert(not feature:is_clean() and host:account_context().count==3)
feature:update(1);assert(feature:is_clean() and snapshot(get)==before)
host,feature,put,get=fixture();before=snapshot(get);host.mem.fail=6
feature:set_enabled(true);feature:update(1);assert(feature:is_clean() and snapshot(get)==before)
feature:update(1);assert(host:account_context().count==6)
-- A native rebuild in place should be eligible again.
put(account+C.account_count,le(3));put(account+0xD1CE4,before:sub(184*6+24*6+1,184*6+24*6+124))
feature:update(1);assert(host:account_context().count==6,feature:status())
host,feature,put,get=fixture()
local identity=le(0)..le(guns[1].id)..le(guns[1].id)
put(account+C.records,identity);put(account+C.index,identity)
put(account+0x11A2DC,le(guns[2].id)..le(0)..le(2))
before=snapshot(get);feature:set_enabled(true);feature:update(1)
assert(host:account_context().count==5 and word(get(account+0x11A2DC+8,4))==2)
assert(feature:shutdown() and snapshot(get)==before)
-- A pre-Armory equip can leave the engine's kind-4 placeholder with preferred modes.
host,feature,put,get=fixture()
local pos=account+0x11A2DC
local modes=le(0)..le(1)..le(1)..le(0)
put(pos,le(guns[1].id)..le(4)..string.rep('\0',124)..modes)
before=snapshot(get);feature:set_enabled(true);feature:update(1)
assert(get(pos+4,4)==le(0) and get(pos+24,4)==le(101) and get(pos+132,16)==modes)
assert(feature:shutdown() and snapshot(get)==before)
host,feature,put,get=fixture();put(account+C.category_index,le(0))
feature:set_enabled(true);feature:update(1);assert(host.mem.writes==0)
-- A hidden weapon with a choice of parts gets owned part rows directly under its root,
-- which is where the Armory customization screen takes a weapon's parts from.
local parts={}
for id,groups in pairs(shipped_parts.weapons) do parts[id]=groups end
local shear=guns[1];assert(shear.name=='LAS-22 SHEAR')
parts[shear.id]={[1]={3651359518},[2]={841650739,1713239419,3905063732,1181917201,3885038159},[3]={2163992125},
    [4]={3596468569},[5]={1450370231,1023838150,1393691251}}
local expected={3651359518, 841650739,1713239419,3905063732,1181917201,3885038159, 2163992125, 3596468569,
    1450370231,1023838150,1393691251}
-- The game looks a weapon's part row up by an id it computes from the part and the weapon
-- (game+1208940). Vectors: a stock LAS-5 Scythe row and Shear rows worked out from it.
assert(armory.part_row_id(0xE917F79B,0xE673DCC8)==0x0CB408CE)
assert(armory.part_row_id(3651359518,shear.id)==0x43EB45F8 and armory.part_row_id(841650739,shear.id)==0x3D148FEB)
local function wide(get)
    return table.concat({get(account+C.records,184*20),get(account+C.index,24*20),get(account+0xD1CE4,100+24),
        get(account+C.category_index,4*20),get(account+0x11A2DC,148*3),get(account+C.account_count,4)})
end
host,feature,put,get=fixture(parts);before=wide(get)
feature:set_enabled(true);feature:update(1)
assert(host:account_context().count==3+#guns+#expected,feature:status())
local function row(i)return account+C.records+i*184,account+C.index+i*24 end
local root,link=row(3)
assert(word(get(root+8,4))==shear.id and get(link+12,12)==le(0)..le(0)..le(#expected))
local ids={[1]=true,[2]=true,[3]=true}
for _,item in ipairs(guns) do ids[item.id]=true end
for j,part in ipairs(expected) do
    local r,x=row(3+j)
    local id=word(get(r+4,4))
    assert(word(get(r,4))==3+j and id~=0 and not ids[id],'part row identity');ids[id]=true
    assert(id==armory.part_row_id(part,shear.id),'part row id is the id the game computes')
    assert(get(r+8,20)==le(part)..le(2)..le(0)..le(2)..le(0x7fffffff),'part row '..j)
    assert(get(r+0xB0,8)==le(1)..le(0) and get(r+28,184-36)==string.rep('\0',184-36))
    assert(get(x,24)==get(r,12)..le(j)..le(j)..le(0),'part link '..j)
end
for i=2,#guns do
    local r,x=row(3+#expected+i-1)
    assert(word(get(r+8,4))==guns[i].id and word(get(r+12,4))==1 and get(x+12,12)==string.rep('\0',12))
end
-- Roots join the weapon category, part rows the attachment category; later ranges shift by both.
local order={1,0,3,15,16}
for j=1,#expected do order[#order+1]=3+j end
order[#order+1]=2
for i,v in ipairs(order) do assert(word(get(account+C.category_index+(i-1)*4,4))==v,'category order '..i) end
for k,v in pairs({[0]=0,[1]=1,[2]=5,[3]=16,[9]=16,[10]=17,[24]=17}) do
    assert(word(get(account+0xD1CE4+k*4,4))==v,'category bound '..k)
end
local writes=host.mem.writes;feature:update(1);assert(host.mem.writes==writes,'registered rows are stable')
-- A changed part row means the tail is no longer ours: nothing is written over it.
put(row(5)+8,le(7));feature:update(1);assert(host.mem.writes==writes and not feature:is_clean())
put(row(5)+8,le(expected[2]));assert(feature:shutdown() and wide(get)==before)
-- A weapon without a choice of parts (one fixed part per slot) keeps a bare root.
host,feature,put,get=fixture({[shear.id]={[2]={841650739},[3]={2163992125}}})
feature:set_enabled(true);feature:update(1);assert(host:account_context().count==6)
-- The Armory offers customization only for a weapon with a weapon-level record. A hidden
-- weapon with part rows gets one in a longer copy of the game's list, taken from the game's
-- own allocator so that the game can free it like its own.
host,feature,put,get=fixture(parts)
local heap,slot=host.allocator,account+0x4D4+2*24
local function count_of() return word(get(levels_at+16,4)) end
feature:set_enabled(true);feature:update(1)
local array=host.mem:ptr(levels_at+8)
assert(count_of()==3 and array~=stock and heap.live[array] and heap.live[stock],feature:status())
assert(get(array,0xE0)==get(stock,0xE0),'stock level records are carried over')
local rec=get(array+0xE0,0x70)
assert(rec:sub(1,16)==le(0x9001)..le(2)..le(2)..le(shear.id) and rec:sub(17,0x5C)==string.rep('\0',0x4C))
assert(word(rec:sub(0x5D))==1 and word(rec:sub(0x69))==3)
local lv=host.mem:ptr(array+0xE0+0x60);assert(heap.live[lv])
for l=0,2 do assert(get(lv+l*0x848,12)==get(stock_levels+l*0x848,12),'level ladder '..l) end
-- The default part is there from the start; the others are unlocks of the second level, free
-- of charge. Without at least one unlock the Armory says CANNOT EDIT (game+179E9C6).
local list=host.mem:ptr(lv+0x828);assert(heap.live[list] and word(get(lv+0x830,4))==1)
assert(get(list,12)==le(1)..le(armory.part_row_id(841650739,shear.id))..le(1),'start part')
local unlocks=host.mem:ptr(lv+0x848+0x838);assert(heap.live[unlocks] and word(get(lv+0x848+0x840,4))==#expected-1)
assert(get(lv+0x838,12)==string.rep('\0',12) and get(lv+2*0x848+0x838,12)==string.rep('\0',12))
local at=unlocks
for _,part in ipairs(expected) do
    if part~=841650739 then
        assert(get(at,0x30)==le(armory.part_row_id(part,shear.id))..le(1)..le(0)..le(0xD7150EEC)..le(0)
            ..string.rep('\0',0x18)..le(1),'unlock of part '..part)
        at=at+0x30
    end
end
assert(get(slot,24)==le(0x9001)..le(2)..le(3)..le(0)..le(3)..le(0),'progress slot is at the top level')
writes=host.mem.writes;feature:update(1);assert(host.mem.writes==writes,'level record is stable')
-- The game rebuilds its list: it frees the one in place (ours) and installs a new one.
heap.free(array);heap.free(lv);heap.free(list);heap.free(unlocks)
local rebuilt=0x58000000;heap.live[rebuilt]=true
put(rebuilt,get(stock,0xE0));put(levels_at+8,le64(rebuilt)..le(2))
feature:update(1)
local again=host.mem:ptr(levels_at+8)
assert(count_of()==3 and again~=rebuilt and heap.live[again] and get(again,0xE0)==get(rebuilt,0xE0),feature:status())
feature:update(1);assert(not heap.live[stock],'the list the game no longer knows is freed, a tick later')
-- Off: the game's list is back before the rows go; our blocks are freed a tick later.
feature:set_enabled(false);feature:update(1)
assert(feature:is_clean() and host.mem:ptr(levels_at+8)==rebuilt and count_of()==2)
assert(get(slot,24)==string.rep('\0',24) and heap.live[again])
feature:update(1)
local left=0;for _ in pairs(heap.live) do left=left+1 end
assert(left==1 and heap.live[rebuilt],'only the game list is left')
-- Without the game's allocator the rows still register and the status says what is missing.
host,feature,put,get=fixture(parts);host.allocator={alloc=function() error('no allocator') end,free=function() end}
feature:set_enabled(true);feature:update(1)
assert(host:account_context().count==3+#guns+#expected and count_of()==2 and host.mem:ptr(levels_at+8)==stock)
assert(feature:status():find('weapon levels'),feature:status())
assert(feature:shutdown())
-- A candidate the game lists itself is the game's: its own root and part rows stay the only
-- ones, nothing is written for it (no row, preset, part row or level record), and the parts
-- the editor offers come from the game's rows.
host,feature,put,get=fixture(parts)
local function game_row(i,id,stable,kind,back,count)
    local identity=le(i)..le(id)..le(stable)
    put(account+C.records+i*184,identity..le(kind));put(account+C.index+i*24,identity..le(back)..le(back)..le(count))
end
-- The game's catalogue: an unrelated row, the Shear's root with three part rows, then the rest.
game_row(0,0x501,shear.id,1,0,3);game_row(1,0x502,841650739,2,1,0);game_row(2,0x503,1713239419,2,2,0)
game_row(3,0x504,0xABCDEF01,2,3,0);game_row(4,0x505,5,0,0,0);game_row(5,0x506,6,9,0,0)
put(account+C.account_count,le(6))
for k=0,24 do put(account+0xD1CE4+k*4,le(k==0 and 0 or k==1 and 1 or k==2 and 2 or k<=9 and 5 or 6)) end
put(account+C.category_index,le(4)..le(0)..le(1)..le(2)..le(3)..le(5))
before=wide(get)
local level_list,level_count=host.mem:ptr(levels_at+8),count_of()
feature:set_enabled(true);feature:update(1)
assert(host:account_context().count==6+#guns-1,feature:status())
for i=6,6+#guns-2 do
    local stable=word(get(account+C.records+i*184+8,4))
    assert(stable~=shear.id and word(get(account+C.records+i*184+12,4))==1,'only the other candidates are added')
end
assert(get(account+C.records,184*6)==before:sub(1,184*6),'the game\'s rows are untouched')
for p=0,2 do assert(word(get(account+0x11A2DC+p*148,4))~=shear.id,'no preset for a weapon the game lists') end
assert(host.mem:ptr(levels_at+8)==level_list and count_of()==level_count,'no level record for a weapon the game lists')
assert(feature:status():find('Registered 2 %(1 is the game\'s own%)'),feature:status())
local listed,defaults=feature:game_parts(shear.id)
assert(listed and #listed==3 and listed[1]==841650739 and listed[2]==1713239419 and listed[3]==0xABCDEF01)
assert(defaults[2]==841650739 and defaults[3]==101,'slot defaults come from the game definition')
assert(feature:game_parts(guns[2].id)==nil,'a row this module added is not the game\'s')
assert(feature:game_parts(0x12345)==nil)
assert(feature:shutdown() and wide(get)==before)
-- Every candidate offered by the game: not one write.
host,feature,put,get=fixture(parts)
for i,item in ipairs(guns) do game_row(i-1,0x600+i,item.id,1,0,0) end
for k=0,24 do put(account+0xD1CE4+k*4,le(k<=1 and 0 or 3)) end
put(account+C.category_index,le(0)..le(1)..le(2))
feature:set_enabled(true);feature:update(1)
assert(host.mem.writes==0 and feature:is_clean(),feature:status())
assert(feature:status():find('Nothing to add %(3 are the game\'s own%)'),feature:status())
-- A game build this module is not checked on: with the same account (no candidate listed by
-- the game) it adds nothing and says why; reading what the game lists stays available.
armory.unchecked=build_gate
host,feature,put,get=fixture(parts)
local untouched=wide(get)
feature:set_enabled(true);feature:update(1)
assert(host.mem.writes==0 and wide(get)==untouched and feature:is_clean(),feature:status())
assert(feature:status():find('Not checked on this game build yet',1,true) and feature:status():find(build_gate,1,true),feature:status())
assert(feature:game_parts(0x12345)==nil)
armory.unchecked=nil
-- The attachment menus: a weapon the table does not describe follows the game's rows.
local Attachments=dofile('src/loadout_attachments.lua')
local answers,asked,time={},0,0
local menu_of=Attachments.new(shipped_parts,function(id) asked=asked+1;local a=answers[id];if a then return a[1],a[2] end end,function() return time end)
assert(menu_of:menu(shear.id,2)==nil and menu_of:factory(shear.id):sub(5,8)==le(0xFFFFFFFF),'no rows, no parts')
answers[shear.id]={{841650739,1713239419,3905063732,0xABCDEF01,2163992125},{[2]=1713239419,[3]=2163992125,[5]=0xABCDEF02}}
assert(menu_of:menu(shear.id,2)==nil,'answers are kept for two seconds');time=3
local optics=assert(menu_of:menu(shear.id,2))
assert(#optics.ids==3 and optics.ids[1]==1713239419 and optics.ids[2]==841650739 and optics.ids[3]==3905063732,'starting part first, unknown part left out')
assert(menu_of:menu(shear.id,3)==nil and menu_of:menu(shear.id,5)==nil,'a slot with one part has no menu')
local factory=menu_of:factory(shear.id)
assert(factory:sub(1,4)==le(shear.id) and factory:sub(0x2C+2*4+1,0x2C+2*4+4)==le(1713239419) and factory:sub(0x2C+3*4+1,0x2C+3*4+4)==le(2163992125))
assert(factory:sub(0x2C+5*4+1,0x2C+5*4+4)==le(0),'a starting part the table does not know is left to the game')
time=6;assert(menu_of:menu(shear.id,2)==optics,'the same answer keeps the same menu')
-- A stock weapon keeps its table; a provisional entry stands until the game lists the weapon.
local before_asked=asked;assert(menu_of:menu(2852344585,2));assert(asked==before_asked,'stock weapons are not asked about')
assert(menu_of:factory(1934208922):sub(0x2C+2*4+1,0x2C+2*4+4)==le(3073392033))
answers[1934208922]={{3073392033,841650739},{[2]=3073392033}};time=9
local sg=assert(menu_of:menu(1934208922,2));assert(sg.ids[1]==3073392033 and sg.ids[2]==841650739)
print('Armory registration, native defaults, existing records, scope, rollback, rebuild and cleanup, part rows, weapon levels and game-listed weapons passed')
