-- The catalogue fingerprints sit on game code, and the game unpacks a code page only when
-- it first runs something on it. Until then a read of that page is refused. That is a wait,
-- not a mismatch: the same site passes a moment later. Different bytes still refuse.
package.preload.cffi=function()return require('ffi')end
mod={require=function(path)return dofile(path)end}
local Backend=dofile('src/backend.lua')
local game,stamp=0x10000000,0x6B071448
local bytes={}
for _,pin in ipairs(Backend.fingerprints)do bytes[game+pin[1]]=pin.bytes end
local mem={_image_size=0x356e000}
function mem:_module()return game,stamp end
function mem:read(at,n)local s=bytes[at];if s and #s==n then return s end;return nil,'Memory is unreadable'end

assert(Backend.new(nil,mem):_module()==game,'Readable, equal fingerprints validate the module')

local site=Backend.fingerprints[2]
local b=Backend.new(nil,mem)
bytes[game+site[1]]=nil
local found,why=b:_module()
assert(found==nil and why==string.format('Waiting for catalogue code at game+%X',site[1]),tostring(why))
bytes[game+site[1]]=site.bytes
assert(b:_module()==game,'The same site passes once the game has unpacked its page')

bytes[game+site[1]]=string.rep('\204',#site.bytes)
found,why=Backend.new(nil,mem):_module()
assert(found==nil and why==string.format('Catalogue fingerprint mismatch at game+%X',site[1]),tostring(why))

-- The code warm-up's gate does not wait on the catalogue pages it decrypts: with every catalogue page still
-- encrypted, a main world plus the game's world and local player pointers are enough (no hosting either).
do
    local C0=Backend.constants
    local m={}
    function m:_module()return game,stamp end
    function m:read()return nil,'Memory is unreadable'end
    local ptrs={}
    function m:ptr(at)return ptrs[at]end
    local wb=Backend.new(nil,m)
    local saved=rawget(_G,'stingray')
    stingray=nil
    assert(not wb:warm_context(),'No main world: no warm-up')
    stingray={Application={main_world=function()return 'world'end}}
    assert(not wb:warm_context(),'No game world or player: no warm-up')
    ptrs[game+0x2EC7478],ptrs[game+C0.player]=0x30000000,0x31000000
    assert(wb:warm_context()==true,'World and player with encrypted catalogue pages: warm-up runs')
    assert(not wb:_module(),'The catalogue gate itself still waits')
    function m:_module()return game,0x12345678 end
    assert(wb:warm_context()==true,'Another build: the read-only page survey still runs (no build identity)')
    stingray=saved
end

-- Armor kits: a slot type a game update added has no switch here. Its items are left to the
-- game and counted; the known slots keep working. A kit seen in two slot types still refuses.
local C=Backend.constants
local function le(n)return string.char(n%256,math.floor(n/256)%256,math.floor(n/65536)%256,math.floor(n/16777216))end
local function le64(n)return le(n%4294967296)..le(math.floor(n/4294967296))end
local function kit_host(list)
    local manager,array=0x20000000,0x21000000
    local data,pointers={},{[game+C.kits]=manager,[manager]=array}
    local table_bytes={}
    for i,kit in ipairs(list)do
        local at=0x22000000+i*0x100
        data[at]=le(kit[1])..string.rep('\0',C.kit_type-4)..le(kit[2])
        table_bytes[i]=le64(at)
    end
    local m={}
    function m:_module()return game,stamp end
    function m:ptr(at)return pointers[at]end
    function m:u32(at)if at==manager+C.kit_count then return #list end end
    function m:read(at,n)
        if at==array then return table.concat(table_bytes):sub(1,n)end
        local raw=data[at];return raw and raw:sub(1,n)
    end
    return Backend.new(nil,m)
end
local kits_backend=kit_host({{11,0},{12,1},{13,2},{14,7},{15,7}})
local kits=assert(kits_backend:_kits(game))
assert(kits[11]=='bodyarmor' and kits[12]=='helmets' and kits[13]=='capes' and kits[14]==false and kits[15]==false)
assert(kits_backend.unknown_kit_types[7]==2 and kits[99]==nil)
kits_backend=kit_host({{11,0},{12,1}});assert(kits_backend:_kits(game) and kits_backend.unknown_kit_types==nil)
found,why=kit_host({{11,0},{11,7}}):_kits(game);assert(found==nil and why=='Armor kit identity is ambiguous',tostring(why))
print('Catalogue code: a page not unpacked yet waits, different bytes refuse; unknown armor slot types are left to the game')

-- The native equipment catalogue (8.0.0): 205 rows, then the range starts and counts of nine
-- kinds. Kinds 1..4 are the weapon set. A kind holding resident-only rows (ID zero) is backpack
-- metadata and stays out; items of another kind above 4 are marked 'other'.
local function weapon_host(rows,edit)
    local catalogue=0x30000000
    local raw,starts,counts={},{},{}
    for kind=0,15 do starts[kind],counts[kind]=0,0 end
    for i,row in ipairs(rows)do
        raw[i]=le(row[1])..le(0)..'TYPEHASH'..le(row[2])..le(0)..string.rep('\0',8)
        if counts[row[2]]==0 then starts[row[2]]=i-1 end
        counts[row[2]]=counts[row[2]]+1
    end
    for kind=1,C.weapon_kinds-1 do if counts[kind]==0 then starts[kind]=starts[kind-1]+counts[kind-1] end end
    local ranges={}
    for kind=0,C.weapon_kinds-1 do ranges[#ranges+1]=le(starts[kind]) end
    for kind=0,C.weapon_kinds-1 do ranges[#ranges+1]=le(counts[kind]) end
    local body,tail=table.concat(raw),table.concat(ranges)
    if edit then body,tail=edit(body,tail) end
    local m={}
    function m:_module()return game,stamp end
    function m:ptr(at)if at==game+C.weapons then return catalogue end end
    function m:read(at,n)
        if at==catalogue+C.weapon_starts then return tail:sub(1,n)end
        if at>=catalogue and at+n<=catalogue+#body then return body:sub(at-catalogue+1,at-catalogue+n)end
    end
    return Backend.new(nil,m)
end
local function catalogue_rows(per_kind,zero_kind)
    local rows,id={},1000
    for kind=1,C.weapon_kinds-1 do
        for n=1,per_kind[kind]do
            id=id+1
            rows[#rows+1]={(kind==zero_kind and n<=2) and 0 or id,kind}
        end
    end
    assert(#rows==C.weapon_count);return rows
end
assert(C.weapon_count==205 and C.weapon_kinds==9 and C.weapon_starts==C.weapon_count*36 and C.weapon_counts==C.weapon_starts+C.weapon_kinds*4)
local layout={62,43,29,30,2,3,1,35}
local host=weapon_host(catalogue_rows(layout,8))
local weapons=assert(host:_weapons(game))
assert(weapons[1001]==true and weapons[1062]==true and weapons[1063]==true and weapons[1164]==true,'kinds 1..4 are weapons')
assert(weapons[1165]=='other' and weapons[1170]=='other','kinds above 4 without resident rows are other equipment')
assert(weapons[0]==nil and weapons[1173]==nil and weapons[1205]==nil,'the resident kind stays out, with every row of it')
assert(host.weapon_census.kinds[1]==62 and host.weapon_census.kinds[8]==35 and host.weapon_census.resident[8] and not host.weapon_census.resident[5])
-- Resident rows in another place than last: that kind is the one left out.
weapons=assert(weapon_host(catalogue_rows(layout,6)):_weapons(game))
assert(weapons[1165]=='other' and weapons[1168]==nil and weapons[1171]=='other' and weapons[1172]=='other')
-- No resident rows anywhere: backpacks cannot be told apart, so nothing above 4 is taken.
weapons=assert(weapon_host(catalogue_rows(layout,nil)):_weapons(game))
assert(weapons[1164]==true and weapons[1165]==nil and weapons[1205]==nil)
-- A zero ID among the weapon kinds, a kind out of range or out of order, and a range that does
-- not match its rows all refuse.
local rows=catalogue_rows(layout,8);rows[3][1]=0
found,why=weapon_host(rows):_weapons(game);assert(found==nil and why=='Weapon catalogue layout changed',tostring(why))
rows=catalogue_rows(layout,8);rows[205][2]=9
found,why=weapon_host(rows):_weapons(game);assert(found==nil and why=='Weapon catalogue layout changed',tostring(why))
rows=catalogue_rows(layout,8);rows[10][2]=2
found,why=weapon_host(rows):_weapons(game);assert(found==nil and why=='Weapon catalogue layout changed',tostring(why))
found,why=weapon_host(catalogue_rows(layout,8),function(body,tail)return body,tail:sub(1,4)..le(1)..tail:sub(9)end):_weapons(game)
assert(found==nil and why=='Weapon catalogue kind range changed',tostring(why))
found,why=weapon_host(catalogue_rows(layout,8),function(body,tail)return body,tail:sub(1,36)..le(300)..tail:sub(41)end):_weapons(game)
assert(found==nil and why=='Weapon catalogue range changed',tostring(why))
print('Equipment catalogue: nine kinds, weapon kinds 1..4, resident kind left out, other kinds marked, layout changes refuse')

-- A record layout this game build changed and nobody has read yet closes the features that
-- read it, with the reason, before any fingerprint is looked at. Other features are untouched.
assert(type(Backend.unchecked.inventory)=='string','the inventory record is unchecked on this build')
local gated=Backend.new(nil,mem)
for _,feature in ipairs({'freeze_ammo','no_reload'})do
    found,why=gated:validate_gameplay(feature,{game=game})
    assert(found==false and why=='Not checked on this game build yet: '..Backend.unchecked.inventory,tostring(why))
end
-- Encrypted gameplay pages wait (released.9); readable different bytes refuse.
found,why=gated:validate_gameplay('freeze_health',{game=game})
assert(found==false and why=='Waiting for gameplay world code at game+BDAE3',tostring(why))
local kept=Backend.unchecked.inventory;Backend.unchecked.inventory=nil
found,why=gated:validate_gameplay('freeze_ammo',{game=game})
assert(found==false and why=='Waiting for gameplay world code at game+BDAE3',tostring(why))
Backend.unchecked.inventory=kept
for _,at in ipairs({0xBDAE3,0xBC835,0xD0EBB})do bytes[game+at]=string.rep('\204',24)end
found,why=gated:validate_gameplay('freeze_health',{game=game})
assert(found==false and why=='Gameplay world fingerprint mismatch',tostring(why))
for _,at in ipairs({0xBDAE3,0xBC835,0xD0EBB})do bytes[game+at]=nil end
print('Unchecked record layouts close their features with the reason')

-- capture(): the account row of an item of a new kind goes with Weapons when it reads like
-- every other equipment row; backpack-kind rows stay out as before, and a row of a new kind
-- that does not read like equipment is left to the game without stopping the capture.
do
    local store={}
    local function put(at,bytes)for i=1,#bytes do store[at+i-1]=bytes:byte(i)end end
    local function le8(n)return le(n%4294967296)..le(math.floor(n/4294967296))end
    local m={_image_size=mem._image_size}
    function m:_module()return game,stamp end
    function m:read(at,n)
        if n==0 then return '' end
        local out={}
        for i=0,n-1 do local byte=store[at+i];if not byte then return nil,'Memory is unreadable'end;out[#out+1]=string.char(byte)end
        return table.concat(out)
    end
    local function number(at,n)local raw=m:read(at,n);if not raw then return nil end;local v=0;for i=n,1,-1 do v=v*256+raw:byte(i)end;return v end
    function m:u32(at)return number(at,4)end
    function m:ptr(at)local v=number(at,8);return v and v~=0 and v or nil end
    for _,pin in ipairs(Backend.fingerprints)do put(game+pin[1],pin.bytes)end
    local account,player,network,roster=0x20000000,0x30000000,0x40000000,0x50000000
    local catalogue,kit_manager,kit_array,kit,defs=0x60000000,0x61000000,0x62000000,0x63000000,0x64000000
    local world={};stingray={Application={main_world=function()return world end}}
    local ME='\17\34\51\68\85\102\119\136'
    put(game+C.account,le8(account));put(game+C.player,le8(player));put(game+C.network,le8(network));put(game+C.roster,le8(roster))
    put(network+C.local_peer,ME);put(network+C.host_peer,ME)
    put(roster,string.rep('\0',C.roster_stride*C.roster_count));put(roster,ME)
    -- equipment catalogue: kinds 1..8 with 62,43,29,30,2,3,1,35 rows; the last kind holds two resident rows
    local per,raw,tail,id,at={62,43,29,30,2,3,1,35},{},{le(0)},5000,0
    local counts={le(0)}
    for kind=1,8 do
        tail[#tail+1]=le(at);counts[#counts+1]=le(per[kind])
        for n=1,per[kind]do
            id=id+1;at=at+1
            raw[#raw+1]=le((kind==8 and n<=2) and 0 or id)..le(0)..'TYPEHASH'..le(kind)..le(0)..string.rep('\0',8)
        end
    end
    put(game+C.weapons,le8(catalogue));put(catalogue,table.concat(raw));put(catalogue+C.weapon_starts,table.concat(tail)..table.concat(counts))
    put(game+C.kits,le8(kit_manager));put(kit_manager,le8(kit_array)..le(1));put(kit_array,le8(kit))
    put(kit,le(777)..string.rep('\0',C.kit_type-4)..le(0))
    put(game+C.stratagem_buffer,le8(defs));put(game+C.stratagem_table,string.rep('\0',C.stratagem_count*8))
    local function record(i,stable,kind,state,amount,max)
        local r=le(i)..le(stable)..le(stable)..le(kind)..le(0)..le(state)..le(max)
        r=r..string.rep('\0',C.amount-#r)..le(amount);r=r..string.rep('\0',C.record_size-#r)
        put(account+C.records+i*C.record_size,r)
        put(account+C.index+i*C.index_size,le(i)..le(stable)..le(stable)..le(0)..le(0)..le(0))
    end
    record(0,5001,1,0,0,1)   -- a primary
    record(1,5165,1,0,0,1)   -- an item of a kind above 4 that is not the backpack kind
    record(2,5173,1,0,0,1)   -- a backpack-kind item
    record(3,5167,1,9,0,1)   -- another new-kind item whose row does not read like equipment
    record(4,777,3,0,0,1)    -- the armor kit
    put(account+C.account_count,le(5));put(account+C.stratagem_first,le(0)..le(0))
    local b=Backend.new(nil,m)
    local snapshot=assert(b:capture())
    local taken={}
    for _,r in ipairs(snapshot.records)do taken[r.stable]=r.category end
    assert(taken[5001]=='weapons' and taken[5165]=='weapons' and taken[777]=='bodyarmor','weapons, new equipment and armor are taken')
    assert(taken[5173]==nil and taken[5167]==nil and #snapshot.records==3,'backpack metadata and an odd row are left alone')
    assert(b.weapon_census.other_rows==1 and b.weapon_census.other_left==1 and b.weapon_census.resident[8])
    assert(b.weapon_census.kinds[5]==2 and b.weapon_census.kinds[8]==35)
    stingray=nil
end
print('Capture: new equipment kinds go with Weapons when the account lists them; odd rows are left to the game')
