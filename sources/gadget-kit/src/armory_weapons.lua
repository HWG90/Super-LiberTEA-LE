-- Build 26251122. Native inventory category permutation and weapon preset
-- initializer (game+EC5160). Only missing weapon roots and presets are added.
-- The game decides what is missing: a candidate the running game's own catalogue already
-- lists (a released weapon) gets no row, no preset, no part row and no weapon-level record
-- from here; the game's own rows are the only ones (M.game_rows reads them, nothing more).
-- The Armory customization screen lists a weapon's parts from the owned part rows
-- (kind 2, stable = part ID) that directly follow its root; the root's index entry
-- counts them and each part's entry holds its distance back to the root. A hidden
-- weapon that has a choice of parts gets those rows too. A part row's ID is not free:
-- the game computes it from the part and the weapon (M.part_row_id).
-- The screen is offered only for a weapon with a weapon-level record (the game looks it
-- up by the ID at definition+12FC, game+1086880 in 26568081). The records are one list
-- of exactly the stock size, so a hidden weapon's record goes into a longer copy. Every
-- block of that copy comes from the game's own allocator: when the game rebuilds the
-- list it frees whatever is in place with its own routine (game+11FEF80).
local M = {}
-- Set while this game build's records are unchecked: update() then adds nothing (reading stays on).
-- 26926980: the mission loadout record grew (0x16C0 -> 0x1768 bytes), so where an equipped weapon's ID sits in it
-- (+0x38, +0x98) and in the profile (+0x40, +0x44) must be read in the running game first; the preset table moved.
M.unchecked='mission loadout records changed in 8.0.0'
local PRESETS, STRIDE, CAPACITY = 0x11A2DC, 148, 512
local CATEGORIES, CATEGORY_COUNT = 0xD1CE4, 24
local LEVEL_TABLE, RECORD, LEVEL, PROGRESS, SLOT = 0x301C110, 0x70, 0x848, 0x4D4, 24
local HEAP, HEAP_CALLS = 0x2EC4768, 0x2EC47A8
local function word(s, at)
    local a,b,c,d = s:byte(at+1,at+4)
    return a+b*256+c*65536+d*16777216
end
local function le(n)
    return string.char(n%256,math.floor(n/256)%256,math.floor(n/65536)%256,math.floor(n/16777216))
end
local function bytes(hex)
    return (hex:gsub('%x%x',function(pair) return string.char(tonumber(pair,16)) end))
end
local function zeros(n) return string.rep('\0',n) end
local function le64(n) return le(n%4294967296)..le(math.floor(n/4294967296)) end
local function pointer(s, at)
    local value=word(s,at)+word(s,at+4)*4294967296
    return value~=0 and value or nil
end
-- 32-bit product and exclusive-or in plain arithmetic (no bit library under Lua 5.1).
local function mul(a,b)
    local low=a%65536
    return (low*b+(((a-low)/65536*b)%65536)*65536)%4294967296
end
local function xor(a,b)
    local out,place=0,1
    for _=1,32 do
        local x,y=a%2,b%2
        if x~=y then out=out+place end
        a,b,place=(a-x)/2,(b-y)/2,place*2
    end
    return out
end
-- The ID the game itself computes to find a weapon's part row (game+1208940 in 26568081):
-- every stock part row carries it, and a row with any other ID is never found.
function M.part_row_id(part,weapon)
    local a=mul(part,0x5BD1E995)
    a=xor(a,math.floor(a/16777216))
    return xor(mul(a,0x5BD1E995),mul(weapon,0x5BD1E995))
end

local function preset(item, defaults)
    local slots = {}
    for i=0,9 do
        local slot, id = word(defaults,i*8), word(defaults,i*8+4)
        assert(slot<=10,'Weapon customization slot changed')
        if slot>0 and slot<10 then
            assert(id~=0 and not slots[slot],'Weapon customization defaults changed')
            slots[slot]=le(id)
        end
    end
    local ordered={}
    for i=0,9 do ordered[#ordered+1]=slots[i] or le(0) end
    return le(item.id)..le(item.kind==1 and 0 or 1)..le(0)
        ..string.rep(table.concat(ordered),3)..zeros(16)
end

-- Parts in slot order, when at least one slot offers a choice.
local function choices(groups)
    local list,choice={},false
    for category=1,9 do
        local ids=groups and groups[category]
        if ids then
            if #ids>1 then choice=true end
            for _,id in ipairs(ids) do
                if id~=0 then list[#list+1]=id end
            end
        end
    end
    return choice and list or {}
end

-- Address of a weapon's customization definition, by its resource key.
local function definition_of(host, game, resource)
    local mem=host.mem
    local world=assert(mem:ptr(game+0x2EC7478),'Weapon definitions unavailable')
    local base=assert(mem:ptr(world+0xF147B8),'Weapon customization definitions unavailable')
    assert(host:_span(base-28,28)==bytes('d0f3a8eb4c444c4401000000d0f3a8eba8bd0e000100000000000000'),
        'Weapon customization schema changed')
    local buckets=assert(host:_span(base,0x1880),'Armory memory unavailable')
    local definition
    for at=0,#buckets-1,16 do
        if buckets:sub(at+1,at+8)==resource then
            local index=word(buckets,at+8)
            assert(not definition and index<197,'Weapon customization index changed')
            definition=base+0x1880+index*0x1308
        end
    end
    return definition
end

-- What the running game's own catalogue lists, read only. A weapon's root is an account row of
-- kind 1 whose stable ID is the weapon; its index entry counts the part rows (kind 2, stable =
-- part ID) that follow it, each holding its distance back to the root. `own` holds the row IDs
-- this module added, which are not the game's. Returns weapon ID -> {index=, parts={part IDs}};
-- `parts` is absent when the rows under the root are not laid out like that.
function M.game_rows(host, ctx, own)
    local C,n=host.constants,ctx.count
    local records=assert(host:_span(ctx.account+C.records,n*C.record_size),'Armory memory unavailable')
    local indexes=assert(host:_span(ctx.account+C.index,n*C.index_size),'Armory memory unavailable')
    local found={}
    for i=0,n-1 do
        local r,x=i*C.record_size,i*C.index_size
        assert(word(records,r)==i and records:sub(r+1,r+12)==indexes:sub(x+1,x+12),'Armory row identity changed')
        local id,stable=word(records,r+4),word(records,r+8)
        if word(records,r+12)==1 and not (own and own[id]) and not found[stable] then
            local count,list=word(indexes,x+20),{}
            if i+count>=n then list=nil else
                for j=1,count do
                    local cr,cx=(i+j)*C.record_size,(i+j)*C.index_size
                    if word(indexes,cx+16)~=j then list=nil;break end
                    if word(records,cr+12)==2 then list[#list+1]=word(records,cr+8) end
                end
            end
            found[stable]={index=i,parts=list}
        end
    end
    return found
end

-- The part each customization slot of a weapon starts with, from the game's own definition.
local function slot_defaults(host, game, id)
    local C=host.constants
    local catalogue=assert(host.mem:ptr(game+C.weapons),'Weapon catalogue unavailable')
    local native=assert(host:_span(catalogue,C.weapon_count*C.weapon_size),'Weapon catalogue unavailable')
    local resource
    for at=0,#native-1,C.weapon_size do
        if word(native,at)==id then assert(not resource,'Weapon is ambiguous');resource=native:sub(at+9,at+16) end
    end
    local definition=assert(resource and definition_of(host,game,resource),'Weapon definition unavailable')
    local raw=assert(host:_span(definition,80),'Weapon definition unavailable')
    local defaults={}
    for i=0,9 do
        local slot,part=word(raw,i*8),word(raw,i*8+4)
        assert(slot<=10,'Weapon customization slot changed')
        if slot>0 and slot<10 then defaults[slot]=part end
    end
    return defaults
end

function M.prepare(host, ctx, weapons, parts)
    local mem,C,n = host.mem,host.constants,ctx.count
    local function span(address,size) return assert(host:_span(address,size),'Armory memory unavailable') end
    local function read(offset,size) return span(ctx.account+offset,size) end
    local records=read(C.records,n*C.record_size)
    local indexes=read(C.index,n*C.index_size)
    local groups=read(CATEGORIES,(CATEGORY_COUNT+1)*4)
    local order=read(C.category_index,n*4)
    assert(word(groups,0)==0 and word(groups,96)==n,'Armory category bounds changed')
    local seen,present,kinds,used={},{},{},{[0]=true}
    for i=0,n-1 do
        local r,x=i*C.record_size,i*C.index_size
        assert(word(records,r)==i and records:sub(r+1,r+12)==indexes:sub(x+1,x+12),'Armory row identity changed')
        local id,stable,kind=word(records,r+4),word(records,r+8),word(records,r+12)
        kinds[i]=kind
        used[id]=true
        present[id]=true
        if kind==1 then present[stable]=true end
    end
    for kind=0,CATEGORY_COUNT-1 do
        local first,last=word(groups,kind*4),word(groups,(kind+1)*4)
        assert(first<=last and last<=n,'Armory category range changed')
        for i=first,last-1 do
            local row=word(order,i*4)
            assert(not seen[row] and kinds[row]==kind,'Armory category permutation changed')
            seen[row]=true
        end
    end
    -- A candidate the game's catalogue already has is the game's: nothing is added for it.
    local missing,offered={},0
    for _,item in ipairs(weapons) do
        if present[item.id] then offered=offered+1 else missing[#missing+1]=item end
    end
    if #missing==0 then return {},missing,{},offered end
    local fitted,total={},#missing
    for i,item in ipairs(missing) do
        used[item.id]=true
        fitted[i]=choices(parts and parts[item.id])
        total=total+#fitted[i]
    end
    assert(n+total<=C.max_rows,'Armory catalogue is full')

    local catalogue=assert(mem:ptr(ctx.game+C.weapons),'Weapon catalogue unavailable')
    local native=span(catalogue,C.weapon_count*C.weapon_size)
    local presets=read(PRESETS,STRIDE*CAPACITY)
    local existing,empty={},{}
    for i=CAPACITY-1,0,-1 do
        local at=i*STRIDE
        local id=word(presets,at)
        if id~=0 then existing[id]=i
        elseif presets:sub(at+1,at+STRIDE)==zeros(STRIDE) then empty[#empty+1]=i end
    end
    local edits,rows,links,roots,children,tail={},{},{},{},{},{}
    local function edit(offset,before,after)
        assert(#before==#after,'Armory edit length changed')
        if before~=after then edits[#edits+1]={offset=offset,before=before,after=after} end
    end
    for i,item in ipairs(missing) do
        local resource=bytes(item.type):reverse()
        local matches=0
        for at=0,#native-1,C.weapon_size do
            if word(native,at)==item.id then
                assert(native:sub(at+9,at+16)==resource and word(native,at+16)==item.kind,'Hidden weapon identity changed')
                matches=matches+1
            end
        end
        assert(matches==1,'Hidden weapon is missing or ambiguous')
        local index=existing[item.id]
        local prior=index and presets:sub(index*STRIDE+1,(index+1)*STRIDE)
        -- The native initializer writes kind 4 when a gun is used before its
        -- inventory root exists. An empty placeholder can retain mode preferences.
        local placeholder=prior and word(prior,4)==4 and prior:sub(9,132)==zeros(124)
        if not prior or placeholder then
            local definition=assert(definition_of(host,ctx.game,resource),'Weapon attachment defaults unavailable')
            local defaults=preset(item,span(definition,80))
            if placeholder then
                edit(PRESETS+index*STRIDE+4,prior:sub(5,132),defaults:sub(5,132))
            else
                local free=assert(table.remove(empty),'Weapon preset table is full')
                edit(PRESETS+free*STRIDE,zeros(STRIDE),defaults)
            end
        end
        local index=n+#rows
        local identity=le(index)..le(item.id)..le(item.id)
        -- Owned, quantity one, no prices. A root has no parent; a part row has no children.
        local function owned(identity,kind,back,count)
            rows[#rows+1]=identity..le(kind)..le(0)..le(2)..le(0x7fffffff)..zeros(C.record_size-36)..le(1)..le(0)
            links[#links+1]=identity..le(back)..le(back)..le(count)..zeros(C.index_size-24)
        end
        owned(identity,1,0,#fitted[i])
        roots[#roots+1]=le(index);tail[#tail+1]={id=item.id,stable=item.id}
        for j,part in ipairs(fitted[i]) do
            local id=M.part_row_id(part,item.id)
            assert(not used[id],'Armory part row ID is already in use')
            used[id]=true
            owned(le(index+j)..le(id)..le(part),2,j,0)
            children[#children+1]=le(index+j);tail[#tail+1]={id=id,stable=part}
        end
    end
    local function append(offset,data) edit(offset,read(offset,#data),data) end
    append(C.records+n*C.record_size,table.concat(rows))
    append(C.index+n*C.index_size,table.concat(links))
    -- Roots go at the end of the weapon category, part rows at the end of the attachment category.
    local first,second=word(groups,8)*4,word(groups,12)*4
    local suffix=order:sub(first+1)
    edit(C.category_index+first,suffix..read(C.category_index+#order,#rows*4),
        table.concat(roots)..order:sub(first+1,second)..table.concat(children)..order:sub(second+1))
    local ends={le(word(groups,8)+#roots)}
    for kind=3,CATEGORY_COUNT do ends[#ends+1]=le(word(groups,kind*4)+#rows) end
    edit(CATEGORIES+8,groups:sub(9),table.concat(ends))
    edit(C.account_count,le(n),le(n+#rows)) -- publish last, unpublish first
    return edits,missing,tail,offered
end

function M.new(host, weapons, parts)
    local mem,C=host.mem,host.constants
    local self={wanted=false,elapsed=1,message='Off'}
    local lease,registered_account,registered_count
    local offered,added=0,0 -- candidates the game lists itself / candidates this module registered
    local function summary(text)
        if text~='Registered' then return text end
        if offered==0 then return text end
        local theirs=offered==1 and '1 is the game\'s own' or offered..' are the game\'s own'
        if added==0 then return 'Nothing to add ('..theirs..')' end
        return 'Registered '..added..' ('..theirs..')'
    end
    local function closed(game)
        local menu=mem:ptr(game+0x301C0C0)
        local frame=menu and mem:read(menu+0x4294,32)
        return frame and word(frame,0)==0 and word(frame,28)==0
    end
    local function equipped(ctx,ids)
        local profile=mem:ptr(ctx.game+0x301C070)
        local mission=mem:ptr(ctx.game+0x301C0E8)
        local n=mission and mem:u32(mission+0x2ED00)
        if not profile or not n or n>32 then return true end
        local function used(address)
            local id=mem:u32(address)
            return not id or ids[id]
        end
        if used(profile+0x40) or used(profile+0x44) then return true end
        for i=0,n-1 do
            local loadout=mission+i*0x1768
            if used(loadout+0x38) or used(loadout+0x98) then return true end
        end
        return false
    end
    local function has_tail(ctx)
        if ctx.count~=lease.context.count+#lease.tail then return false end
        for i,row in ipairs(lease.tail) do
            local at=ctx.account+C.records+(lease.context.count+i-1)*C.record_size
            if mem:u32(at+4)~=row.id or mem:u32(at+8)~=row.stable then return false end
        end
        return true
    end
    local function roots_gone(owner,n)
        if not n or n==0 or n>C.max_rows or mem:u32(owner+C.account_ready)~=12 then return false end
        local records=host:_span(owner+C.records,n*C.record_size)
        if not records then return false end
        for i=0,n-1 do
            local at=i*C.record_size
            if word(records,at)~=i or lease.rows[word(records,at+4)]
                or (word(records,at+12)==1 and lease.ids[word(records,at+8)]) then return false end
        end
        return true
    end
    -- Weapon-level records. `levels` is what is in place; `garbage` holds blocks to
    -- hand back to the game a tick after nothing points at them any more.
    local levels,levels_failed,levels_failed_why,garbage
    local function heap(game)
        if host.allocator then return host.allocator end
        local ffi=assert(mem._ffi,'Native calls unavailable')
        local object=assert(mem:ptr(game+HEAP),'Game allocator unavailable')
        local calls=assert(mem:ptr(game+HEAP_CALLS),'Game allocator unavailable')
        local take=assert(mem:ptr(calls+0x58),'Game allocator unavailable')
        local give=assert(mem:ptr(calls+0x60),'Game allocator unavailable')
        local alloc=ffi.cast('void *(*)(void *, size_t, uint32_t)',take)
        local free=ffi.cast('void (*)(void *, void *)',give)
        local this=ffi.cast('void *',object)
        local number=ffi.tonumber or tonumber
        return {
            alloc=function(size,align) return number(ffi.cast('uintptr_t',alloc(this,size,align))) end,
            free=function(at) free(this,ffi.cast('void *',at)) end,
        }
    end
    local function collect()
        if not garbage then return end
        local pending=garbage;garbage=nil
        local api=heap(pending.game)
        for _,at in ipairs(pending) do api.free(at) end
    end
    local function discard(game,blocks)
        if #blocks==0 then return end
        garbage=garbage or {game=game}
        for _,at in ipairs(blocks) do garbage[#garbage+1]=at end
    end
    local function put(address,data)
        for pos=1,#data,4096 do
            local chunk=data:sub(pos,pos+4095)
            local ok,why,count=mem:copy(address+pos-1,chunk)
            assert(ok and count==#chunk,why or 'Weapon level write failed')
        end
    end
    local function level_table(ctx)
        local at=mem:ptr(ctx.game+LEVEL_TABLE)
        assert(at and at==ctx.account-0x18 and mem:u32(at)==2,'Weapon level list changed')
        local count=mem:u32(at+0x10)
        assert(count and count>0 and count<=205,'Weapon level list changed')
        return at,mem:ptr(at+8),count
    end
    local function register_levels(ctx)
        local wanted={}
        for _,item in ipairs(lease.items) do
            local ids=choices(parts and parts[item.id])
            if #ids>0 then wanted[#wanted+1]={item=item,parts=ids} end
        end
        if #wanted==0 then return end
        local at,old,count=level_table(ctx)
        local key=at..':'..tostring(old)..':'..count
        if levels_failed==key then error(levels_failed_why,0) end
        local records=assert(old and host:_span(old,count*RECORD),'Weapon level list unavailable')
        local progress=assert(host:_span(ctx.account+PROGRESS,(count+#wanted)*SLOT),'Weapon progress unavailable')
        local known,ladder,steps={}
        for i=0,count-1 do
            local r,p=i*RECORD,i*SLOT
            local id,n=word(records,r),word(records,r+0x68)
            -- A weapon without progress yet has an empty slot.
            local slot=progress:sub(p+1,p+SLOT)
            assert(word(records,r+4)==i and n<=50 and (slot==zeros(SLOT) or (word(slot,0)==id and word(slot,4)==i)),
                'Weapon level records changed')
            known[id]=true
            if not ladder and word(records,r+8)==2 and n>0 then ladder,steps=pointer(records,r+0x60),n end
        end
        assert(ladder and progress:sub(count*SLOT+1)==zeros(#wanted*SLOT),'Weapon level records changed')
        local fresh={}
        for _,want in ipairs(wanted) do
            local definition=assert(definition_of(host,ctx.game,bytes(want.item.type):reverse()),'Weapon definition unavailable')
            local id=mem:u32(definition+0x12FC)
            if id and id~=0 and not known[id] then
                known[id]=true;want.id=id;fresh[#fresh+1]=want
                -- The part each slot starts with.
                local defaults=assert(host:_span(definition,80),'Weapon definition unavailable')
                want.default={}
                for i=0,9 do
                    local slot=word(defaults,i*8)
                    if slot>0 and slot<10 then want.default[word(defaults,i*8+4)]=true end
                end
            end
        end
        if #fresh==0 then return end
        local shape=assert(host:_span(ladder,steps*LEVEL),'Weapon levels unavailable')
        -- A stock unlock: part row, 1, 0, currency, price, ..., one price. Ours cost nothing.
        local model
        for l=0,steps-1 do
            local from,n=pointer(shape,l*LEVEL+0x838),word(shape,l*LEVEL+0x840)
            if from and n>0 and n<=64 then model=assert(host:_span(from,0x30),'Weapon unlocks unavailable');break end
        end
        assert(model and word(model,4)==1 and word(model,0x2C)==1,'Weapon unlocks changed')
        model=model:sub(5,16)..le(0)..model:sub(21)
        local rung=steps>1 and 1 or 0
        local api=heap(ctx.game)
        local blocks,slots={},{}
        local function take(size,align)
            local block=api.alloc(size,align)
            assert(type(block)=='number' and block>0x10000,'Game allocator returned nothing')
            blocks[#blocks+1]=block
            return block
        end
        local ok,why=pcall(function()
            local added={}
            for i,want in ipairs(fresh) do
                -- The stock ladder (level, XP, kind). Default parts are there from the first
                -- level; the others are free unlocks of the second. The Armory refuses to
                -- edit a weapon whose levels unlock nothing (game+179E9C6 in 26568081).
                local list,unlocks={},{}
                for _,part in ipairs(want.parts) do
                    local row=le(M.part_row_id(part,want.item.id))
                    if want.default[part] then list[#list+1]=le(1)..row..le(1) else unlocks[#unlocks+1]=row..model end
                end
                assert(#unlocks>0,'Weapon has no part to unlock')
                local function block(entries,align)
                    if #entries==0 then return zeros(16) end
                    local at=take(#table.concat(entries),align);put(at,table.concat(entries))
                    return le64(at)..le(#entries)..le(0)
                end
                local start,gained=block(list,4),block(unlocks,8)
                local rungs={}
                for l=0,steps-1 do
                    rungs[#rungs+1]=shape:sub(l*LEVEL+1,l*LEVEL+12)..zeros(0x828-12)
                        ..(l==0 and start or zeros(16))..(l==rung and gained or zeros(16))
                end
                local own=take(steps*LEVEL,8);put(own,table.concat(rungs))
                local index=count+i-1
                added[i]=le(want.id)..le(index)..le(2)..le(want.item.id)..zeros(0x4C)..le(1)..le64(own)..le(steps)..le(0)
                slots[i]={at=ctx.account+PROGRESS+index*SLOT,data=le(want.id)..le(index)..le(steps)..le(0)..le(steps)..le(0)}
            end
            local array=take((count+#fresh)*RECORD,8)
            put(array,records..table.concat(added))
            assert(host:_span(old,count*RECORD)==records and mem:ptr(at+8)==old and mem:u32(at+0x10)==count,
                'Weapon level list changed while preparing')
            for _,s in ipairs(slots) do put(s.at,s.data) end
            levels={game=ctx.game,account=ctx.account,at=at,old=old,array=array,count=count,added=#fresh,
                blocks=blocks,slots=slots}
            put(at+8,le64(array));put(at+0x10,le(count+#fresh)) -- the longer list, then its length
        end)
        if ok then return end
        -- Nothing but this function has seen the new blocks unless the list was switched.
        if levels and mem:ptr(at+8)==levels.array then
            pcall(put,at+0x10,le(count));pcall(put,at+8,le64(old))
        end
        if mem:ptr(at+8)==old then
            for _,s in ipairs(slots) do pcall(put,s.at,zeros(SLOT)) end
            levels=nil
            for _,block in ipairs(blocks) do pcall(api.free,block) end
        end
        levels_failed,levels_failed_why=key,tostring(why):gsub('^.-:%d+: ','')
        error(levels_failed_why,0)
    end
    -- Put the game's list back. False while it cannot be done yet.
    local function unregister_levels()
        if not levels then return true end
        local game=host:_module()
        local at=game==levels.game and mem:ptr(game+LEVEL_TABLE)
        if at~=levels.at or mem:ptr(game+C.account)~=levels.account then levels=nil;return true end
        local now,count=mem:ptr(at+8),mem:u32(at+0x10)
        if now==levels.array then
            if count~=levels.count+levels.added then return false,'Weapon level list changed' end
            local ok,why=pcall(function()
                put(at+0x10,le(levels.count));put(at+8,le64(levels.old))
                for _,s in ipairs(levels.slots) do put(s.at,zeros(SLOT)) end
            end)
            if not ok then return false,tostring(why) end
            discard(game,levels.blocks)
        else
            -- The game rebuilt the list and freed ours with it; only the list it never saw is left.
            for _,s in ipairs(levels.slots) do
                if mem:read(s.at,SLOT)==s.data then pcall(put,s.at,zeros(SLOT)) end
            end
            discard(game,{levels.old})
        end
        levels=nil
        return true
    end
    local function levels_current()
        return not levels or mem:ptr(levels.at+8)==levels.array
    end
    -- Rows first, then the record that names them; a failure leaves the rows registered.
    local function with_levels(ctx)
        if levels and not levels_current() then unregister_levels() end
        if levels or not lease or not lease.published then return 'Registered' end
        local ok,why=pcall(register_levels,ctx)
        return ok and 'Registered' or 'Registered; weapon levels unavailable: '..tostring(why)
    end
    local function restore()
        if not lease then return true end
        local ctx=lease.context
        local game=host:_module()
        if game~=ctx.game then return false,'Waiting for original Armory' end
        local owner=mem:ptr(game+C.account)
        if not owner then return false,'Waiting for Armory catalogue' end
        if owner~=ctx.account then lease=nil;levels=nil;return true end
        if lease.uncertain then return false,'Armory write unacknowledged; restart the game' end
        if not closed(game) then return false,'Close the game menu to restore the Armory' end
        local count=mem:u32(owner+C.account_count)
        if lease.published and not has_tail({account=owner,count=count}) then
            -- When the game rebuilds this allocation, its replacement owns the
            -- category permutation and count. Only exact surviving presets are ours.
            if not roots_gone(owner,count) then return false,'Waiting for original Armory rows' end
            for i=#lease.journal,1,-1 do
                if lease.journal[i].offset<PRESETS then table.remove(lease.journal,i) end
            end
            lease.published=false
        end
        if lease.published and equipped(ctx,lease.ids) then return false,'Equip a different weapon to restore the Armory' end
        for i=#lease.journal,1,-1 do
            local edit=lease.journal[i]
            local current=mem:read(ctx.account+edit.offset,#edit.after)
            if edit.offset>=PRESETS and current and current~=edit.after and lease.committed then
                table.remove(lease.journal,i)
            elseif current~=edit.after then
                return false,'Armory changed; retaining the registered rows'
            end
        end
        local released,problem=unregister_levels()
        if not released then return false,problem end
        -- A short restore can already have unpublished the count. Keep the
        -- remaining journal until each acknowledged prefix has been restored.
        lease.published=false
        for i=#lease.journal,1,-1 do
            local e=lease.journal[i]
            local called,ok,why,count=pcall(mem.copy,mem,ctx.account+e.offset,e.before)
            if not called then lease.uncertain=true;return false,tostring(ok) end
            if not ok or count~=#e.before then
                if count then e.after=e.before:sub(1,count)..e.after:sub(count+1) else lease.uncertain=true end
                return false,why
            end
            lease.journal[i]=nil
        end
        lease=nil
        return true
    end
    local function apply(ctx,edits,items,tail)
        local after=host:account_context()
        if not host:same_context(ctx,after) or not closed(ctx.game)
            or mem:u32(ctx.account+C.account_ready)~=12 then return false,'Armory changed while preparing' end
        for _,e in ipairs(edits) do
            if host:_span(ctx.account+e.offset,#e.before)~=e.before then return false,'Armory changed before registration' end
        end
        lease={context=ctx,journal={},ids={},rows={},items=items,tail=tail}
        for _,item in ipairs(items) do lease.ids[item.id]=true end
        for _,row in ipairs(tail) do lease.rows[row.id]=true end
        for _,e in ipairs(edits) do
            for pos=1,#e.after,4096 do
                local after=e.after:sub(pos,pos+4095)
                local at=e.offset+pos-1
                local called,ok,why,count=pcall(mem.copy,mem,ctx.account+at,after)
                if not called or not count then lease.uncertain=true
                elseif count>0 then
                    lease.journal[#lease.journal+1]={offset=at,before=e.before:sub(pos,pos+count-1),after=after:sub(1,count)}
                end
                if not called or not ok or count~=#after then
                    local restored,problem=restore()
                    return false,restored and (why or 'Armory write failed') or problem
                end
            end
        end
        lease.published,lease.committed=true,true
        return true
    end
    function self:set_enabled(value)
        if self.wanted~=value then self.wanted=value;self.elapsed=1 end
        return true
    end
    function self:is_clean() return not lease end
    function self:status() return 'Unreleased weapons: '..summary(self.message) end
    -- For a weapon the static tables do not describe: the part IDs the game's own catalogue
    -- lists under it and the part each slot starts with. Read only; nil when the game does not
    -- list the weapon or its rows cannot be read as expected.
    local survey
    function self:game_parts(id)
        local ok,list,defaults=pcall(function()
            local ctx=host:account_context()
            if not ctx then return nil end
            if not survey or survey.account~=ctx.account or survey.count~=ctx.count then
                survey={account=ctx.account,count=ctx.count,rows=M.game_rows(host,ctx,lease and lease.rows)}
            end
            local row=survey.rows[id]
            if not row or not row.parts then return nil end
            return row.parts,slot_defaults(host,ctx.game,id)
        end)
        if ok and list then return list,defaults end
        return nil
    end
    local function refresh()
        if not self.wanted or (lease and not lease.published) then
            registered_account,registered_count=nil,nil
            local ok,why=restore()
            return ok and 'Off' or why
        end
        -- The rows and level records are the local player's own account data: any squad.
        local ctx=host:account_context()
        if not ctx then return 'Waiting for a session' end
        if lease and ctx.account~=lease.context.account then lease=nil;levels=nil end
        if ctx.account==registered_account and ctx.count==registered_count then
            if not lease then return 'Registered' end
            if has_tail(ctx) then
                if levels and levels_current() then return 'Registered' end
                if closed(ctx.game) then return with_levels(ctx) end
                return 'Registered'
            end
        end
        if mem:u32(ctx.account+C.account_ready)~=12 then return 'Waiting for Armory catalogue' end
        local state=mem:ptr(ctx.game+0x2EC4730)
        if not state or mem:u32(state+0xAE30C)~=3 then return 'Waiting for ship' end
        if not closed(ctx.game) then return 'Close the game menu to register weapons' end
        if lease then
            local done,why=restore()
            if not done then return why end
        end
        local edits,items,tail,theirs=M.prepare(host,ctx,weapons,parts)
        if #edits>0 then
            local ok,why=apply(ctx,edits,items,tail)
            if not ok then return why end
        end
        offered,added=theirs,#items
        registered_account,registered_count=ctx.account,ctx.count+#tail
        return with_levels(ctx)
    end
    function self:update(dt)
        if not self.wanted and not lease and not garbage then self.message='Off';registered_account=nil;return end
        -- Nothing is added on a game build whose records this module has not been checked against.
        if M.unchecked and not lease and not garbage then
            self.message='Not checked on this game build yet ('..M.unchecked..'); nothing is added';registered_account=nil;return
        end
        self.elapsed=self.elapsed+math.max(0,math.min(1,tonumber(dt) or 0))
        if self.elapsed<1 then return end
        self.elapsed=0
        pcall(collect)
        if not self.wanted and not lease then self.message='Off';registered_account=nil;return end
        local ok,message=pcall(refresh)
        self.message=ok and message or tostring(message):gsub('^.-:%d+: ','')
    end
    function self:shutdown()
        self.wanted=false
        return restore()
    end
    return self
end
return M
