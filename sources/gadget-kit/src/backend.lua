-- Build-specific local catalogue access. No engine calls, requests or save API.
-- Provenance: game.dll 6AD7C05D, current runtime catalogue and selector fingerprints;
-- Fingerprints bind the current selectors, slot classifications and account owner.
-- World identity comes from the engine main_world API; no old world pointer is used.
local Memory = mod.require('src/memory.lua')
local M = {}
local C = {
    stamp=0x6B071448, max_rows=4096, record_size=0xB8, index_size=24,
    account=0x301C198, account_count=0x1CE0, records=0x1CE4, index=0xB9CE4,
    account_ready=0xD8A8C,
    player=0x2EC4898, network=0x301C190, roster=0x301C178,
    local_peer=0xB398, host_peer=0xB3A8, roster_stride=0xC0, roster_count=8,
    weapons=0x2EC4E38, weapon_count=205, weapon_size=32,
    weapon_starts=0x1CD4, weapon_counts=0x1CF8, weapon_kinds=9,
    kits=0x2EC4930, kit_count=8, kit_type=0x28, kit_read=44,
    stratagem_table=0x3367E90, stratagem_count=168,
    stratagem_buffer=0x302E1F8, stratagem_span=81920,
    stratagem_first=0xD1D0C, stratagem_last=0xD1D10, category_index=0xD1D48,
    state=0x14, amount=0xB0, max_amount=0x18,
}
local FPS = {
    {0x17BAB52,'8b420c4c896c24784c8d2d9f5484fe418b8485f0d821028941108b420c894120'},
    {0x11c07e0,'48895c2408488b1d4c46d00141bb010000004c8d8bd81c00000f1f8000000000458b41'},
    {0x138e500,'48895c2408488bd985d275094c8d15e5fdc901eb0d8bc24c8d157299fd014d8b14c2'},
    {0x138e57f,'418b00488b150fdcc8014869c8b8000000488d82e41c00004803c1'},
    {0x191B91B,'837928017514448bc08bd3498bc9e892a2fafe4c8b0dfb8f5a01'},
    {0x191B969,'837928027514448bc08bd3498bc9e834a4fafe4c8b0dad8f5a01'},
    {0x191B9AD,'3971287514448bc08bd3498bc9e8e1a5fafe4c8b0d6a8f5a01'},
    {0x5493DF,'488b0daa2dad02488b9198b30000'},
    {0x11cb0b7,'48891d3a31e6014883c304'},
}
for _, p in ipairs(FPS) do
    p.bytes=p[2]:gsub('%x%x',function(v)return string.char(tonumber(v,16))end)
end
local ZERO=string.rep('\0',8)
local KIT_CATEGORY={[0]='bodyarmor',[1]='helmets',[2]='capes'}
local RESERVED_STRATAGEM={[0x33BABE96]=true,[0xE4B4F558]=true,[0x84DF23BE]=true}
local function u32(s,o)return Memory.u32_bytes(s,o or 0)end
local function ptr(s,o)return Memory.pointer_bytes(s,o or 0)end
local function le32(v)
    return string.char(v%256,math.floor(v/256)%256,math.floor(v/65536)%256,math.floor(v/16777216)%256)
end
local function integer(v,max)return type(v)=='number' and v==math.floor(v) and v>=0 and v<=max end

function M.new(log, injected)
    local mem=injected and type(injected._module)=='function' and injected or Memory.new(injected)
    return setmetatable({mem=mem,log=log or function()end},{__index=M})
end

function M:_module()
    local game,why=self.mem:_module()
    if not game then self._validated_game=nil;return nil,why end
    if why~=nil and why~=C.stamp then self._validated_game=nil;return nil,'Unsupported game.dll build' end
    local image_size=self.mem._image_size
    if not integer(image_size,0x80000000) or image_size<C.stratagem_table+C.stratagem_count*8 then
        self._validated_game=nil;return nil,'game.dll image does not contain the required catalogue tables'
    end
    if self._validated_game==game and self._validated_size==image_size and self._validated_stamp==why then
        return game
    end
    -- The game unpacks a code page when it first runs something on it; until then the read is
    -- refused. That is a wait, and only readable bytes that differ are a mismatch.
    for _,p in ipairs(FPS) do
        local found=self.mem:read(game+p[1],#p.bytes)
        if found~=p.bytes then
            return nil,string.format(found and 'Catalogue fingerprint mismatch at game+%X'
                or 'Waiting for catalogue code at game+%X',p[1])
        end
    end
    self._validated_game,self._validated_size,self._validated_stamp=game,image_size,why
    return game
end

function M:_span(address,size)
    local parts={}
    for offset=0,size-1,8192 do
        local raw,why=self.mem:read(address+offset,math.min(8192,size-offset))
        if not raw then return nil,why or 'Catalogue memory is unreadable' end
        parts[#parts+1]=raw
    end
    return table.concat(parts)
end

-- The session the local player is in. The account catalogue is the local player's own in any
-- squad, so the unlock lease only needs a session with a known host. Everything that changes
-- shared or host-owned state asks for a session the local player hosts.
function M:_session(hosted)
    local game,why=self:_module()
    if not game then return nil,why end
    local mem=self.mem
    local account=mem:ptr(game+C.account)
    local count=account and mem:u32(account+C.account_count)
    if not account or not integer(count,C.max_rows) or count==0 then return nil,'Waiting for account catalogue' end
    local sr=rawget(_G,'stingray')
    local application=sr and sr.Application
    local ok,world=pcall(function()return application and application.main_world()end)
    local player=mem:ptr(game+C.player)
    if not ok then return nil,'Main world is unavailable' end
    if not world or not player then return nil,'Waiting for an active player' end
    local network,roster=mem:ptr(game+C.network),mem:ptr(game+C.roster)
    if not network or not roster then return nil,'Waiting for session ownership' end
    local mine,host=mem:read(network+C.local_peer,8),mem:read(network+C.host_peer,8)
    if not mine or not host then return nil,'Session ownership is unreadable' end
    if hosted then
        if mine==ZERO or host~=mine then return nil,'The local player must host this session' end
    elseif mine==ZERO or host==ZERO then return nil,'Waiting for a session' end
    local local_present=false
    if mem.roster_has and mem:_fast_reads() then
        local problem
        local_present,problem=mem:roster_has(roster,network+C.local_peer)
        if local_present==nil then return nil,problem end
    else
        local list=mem:read(roster,C.roster_stride*C.roster_count)
        if not list then return nil,'Session roster is unreadable' end
        for i=0,C.roster_count-1 do
            if list:sub(i*C.roster_stride+1,i*C.roster_stride+8)==mine then local_present=true end
        end
    end
    -- Debug build: other roster members do not block local holds.
    if not local_present then return nil,'Waiting for the local player in the roster' end
    return {game=game,account=account,count=count,world=world,player=player,
        network=network,roster=roster,local_peer=mine,host_peer=host}
end
function M:context() return self:_session(true) end
function M:account_context() return self:_session(false) end

function M.same_context(a,b,c)
    -- Accept both backend:same_context(a,b) and Backend.same_context(a,b).
    if c~=nil then a,b=b,c end
    if type(a)~='table' or type(b)~='table' then return false end
    for _,key in ipairs({'game','account','count','world','player','network','roster','local_peer','host_peer'}) do
        if a[key]~=b[key] then return false end
    end
    return true
end

function M:_weapons(game)
    local address=self.mem:ptr(game+C.weapons)
    if not address then return nil,'Weapon catalogue is unavailable' end
    local raw=self:_span(address,C.weapon_count*C.weapon_size)
    local ranges=self.mem:read(address+C.weapon_starts,C.weapon_kinds*8)
    if not raw or not ranges then return nil,'Weapon catalogue is unreadable' end
    local found,last,census,resident={},0,{},{}
    for i=0,C.weapon_count-1 do
        local at=i*C.weapon_size
        local id,kind=u32(raw,at),u32(raw,at+16)
        -- Native backpack metadata includes resident-only entries with ID zero. They sit above
        -- the four weapon kinds and never enter the weapon set.
        if not id or not kind or kind<1 or kind>=C.weapon_kinds or kind<last or (id==0 and kind<=4)
            or u32(raw,at+4)~=0 or raw:sub(at+9,at+16)==ZERO
            or raw:sub(at+25,at+32)~=ZERO then return nil,'Weapon catalogue layout changed' end
        last=kind
        census[kind]=(census[kind] or 0)+1
        if id==0 then resident[kind]=true end
    end
    for kind=0,C.weapon_kinds-1 do
        local first,count=u32(ranges,kind*4),u32(ranges,C.weapon_kinds*4+kind*4)
        if not first or not count or first+count>C.weapon_count then return nil,'Weapon catalogue range changed' end
        for i=first,first+count-1 do
            if u32(raw,i*C.weapon_size+16)~=kind then return nil,'Weapon catalogue kind range changed' end
        end
    end
    -- Kinds 1..4 (primary, support, sidearm, throwable) are the weapon set, as on every build
    -- before; their numbers did not move in 8.0.0. The kinds above them went from two to four,
    -- and which numbers the two new ones took is the game's to say, so it is read here: a kind
    -- holding resident-only rows is backpack metadata and stays out, as before. Items of any
    -- other kind above 4 are marked 'other'; capture() takes the account row of one only when
    -- the game lists it as equipment and it reads like every other equipment row. With no
    -- resident kind to tell backpacks by, nothing above 4 is taken.
    local other=next(resident)~=nil
    for i=0,C.weapon_count-1 do
        local id,kind=u32(raw,i*C.weapon_size),u32(raw,i*C.weapon_size+16)
        if kind<=4 then found[id]=true
        elseif other and id~=0 and not resident[kind] and found[id]==nil then found[id]='other' end
    end
    self.weapon_census={kinds=census,resident=resident,other_rows=0,other_left=0}
    return found
end

function M:_kits(game)
    local manager=self.mem:ptr(game+C.kits)
    local count=manager and self.mem:u32(manager+C.kit_count)
    local array=manager and self.mem:ptr(manager)
    if not array or not integer(count,C.max_rows) or count==0 then return nil,'Armor kit catalogue is unavailable' end
    local pointers=self:_span(array,count*8)
    if not pointers then return nil,'Armor kit catalogue is unreadable' end
    local found,unknown={},{}
    for i=0,count-1 do
        local address=ptr(pointers,i*8)
        local raw=address and self.mem:read(address,C.kit_read)
        local id,kind=raw and u32(raw),raw and u32(raw,C.kit_type)
        if not id or id==0 or not kind then return nil,'Armor kit identity or slot is unavailable' end
        -- A slot type this kit has no switch for (one a game update added) is the game's to
        -- handle: its rows are left alone, counted and named in the log, and nothing else waits.
        local category=KIT_CATEGORY[kind] or false
        if found[id]~=nil and found[id]~=category then return nil,'Armor kit identity is ambiguous' end
        found[id]=category
        if not category then unknown[kind]=(unknown[kind] or 0)+1 end
    end
    self.unknown_kit_types=next(unknown) and unknown or nil
    return found
end

function M:_stratagems(game)
    local buffer=self.mem:ptr(game+C.stratagem_buffer)
    if not buffer then return nil,'Stratagem settings allocation is unavailable' end
    local pointers=self:_span(game+C.stratagem_table,C.stratagem_count*8)
    if not pointers then return nil,'Stratagem catalogue is unreadable' end
    local found={}
    for i=1,C.stratagem_count-1 do
        local pointer_bytes=pointers:sub(i*8+1,i*8+8)
        if pointer_bytes~=ZERO then
            local address=ptr(pointer_bytes)
            if not address or address<buffer or address+0xC1>buffer+C.stratagem_span then
                return nil,'Stratagem definition is outside its settings allocation'
            end
            local raw=address and self.mem:read(address,0xC1)
            if not raw then return nil,'Stratagem definition is unreadable' end
            local id=u32(raw,4)
            if u32(raw)~=i then return nil,'Stratagem definition type changed' end
            if id and id~=0 and not RESERVED_STRATAGEM[id]
                and math.floor(raw:byte(0x81)/2)%2==1 and raw:byte(0xC1)%2==1 then
                found[id]=true
            end
        end
    end
    return found
end

function M:capture()
    local ctx,why=self:account_context()
    if not ctx then return nil,why end
    local weapons,kits,stratagems
    weapons,why=self:_weapons(ctx.game);if not weapons then return nil,why end
    kits,why=self:_kits(ctx.game);if not kits then return nil,why end
    stratagems,why=self:_stratagems(ctx.game);if not stratagems then return nil,why end
    local definitions=self:_span(ctx.account+C.records,ctx.count*C.record_size)
    local indexes=self:_span(ctx.account+C.index,ctx.count*C.index_size)
    if not definitions or not indexes then return nil,'Account catalogue is unreadable' end
    local all,seen={},{}
    for i=0,ctx.count-1 do
        local ix=i*C.index_size
        local rec,id=u32(indexes,ix),u32(indexes,ix+4)
        if not rec or rec>=ctx.count or seen[rec] then return nil,'Account catalogue index is invalid' end
        seen[rec]=true
        local at=rec*C.record_size
        if u32(definitions,at)~=rec or u32(definitions,at+4)~=id
            or u32(definitions,at+8)~=u32(indexes,ix+8) then return nil,'Account catalogue identity mismatch' end
        all[i+1]={address=ctx.account+C.records+at,index_address=ctx.account+C.index+ix,
            identity=definitions:sub(at+1,at+20)..indexes:sub(ix+1,ix+12),
            stable=u32(definitions,at+8),kind=u32(definitions,at+12),back=u32(indexes,ix+16),
            state=u32(definitions,at+C.state),amount=u32(definitions,at+C.amount),
            max_amount=u32(definitions,at+C.max_amount),index=i}
    end
    local range=self.mem:read(ctx.account+C.stratagem_first,8)
    local first,last=range and u32(range),range and u32(range,4)
    if not first or not last or first>last or last>ctx.count then return nil,'Stratagem account range is invalid' end
    local ordering=self:_span(ctx.account+C.category_index+first*4,(last-first)*4)
    if not ordering then return nil,'Stratagem account range is unreadable' end
    local strat_order={}
    for position=0,last-first-1 do
        local i=u32(ordering,position*4)
        if not i or i>=ctx.count then return nil,'Stratagem account index is invalid' end
        local r=all[i+1]
        if r.kind~=10 then return nil,'Stratagem account range contains another category' end
        if strat_order[r.stable]==nil then strat_order[r.stable]=i end
    end
    local selected,order={},{}
    for _,r in ipairs(all) do
        local category
        if r.kind==1 and weapons[r.stable] then
            category='weapons'
            if weapons[r.stable]~=true then
                -- Equipment of a kind above the four weapon kinds (8.0.0 utility items): a row
                -- that does not read like an equipment row is left to the game, not refused.
                local census=self.weapon_census
                if integer(r.state,4) and integer(r.amount,0xFFFFFFFF) and integer(r.max_amount,0xFFFFFFFF)
                    and r.amount<=r.max_amount then census.other_rows=census.other_rows+1
                else category=nil;census.other_left=census.other_left+1 end
            end
        elseif r.kind==3 then
            category=kits[r.stable]
            if category==nil then return nil,'A catalogue armor kit has no verified slot' end
            category=category or nil -- false: a slot type without a switch here, left alone
        elseif r.kind==10 and stratagems[r.stable] and strat_order[r.stable]==r.index then category='stratagems' end
        if category then
            r.category=category
            local key=category..':'..r.stable
            local previous=selected[key]
            local owned=r.state==2 or r.state==4
            if not previous then selected[key]=r;order[#order+1]=key
            elseif owned and previous.state~=2 and previous.state~=4 then selected[key]=r end
        end
    end
    local snapshot={context=ctx,records={},by_address={}}
    local function add(r,category,parent)
        if snapshot.by_address[r.address] then return true end
        if not integer(r.state,4) or not integer(r.amount,0xFFFFFFFF)
            or not integer(r.max_amount,0xFFFFFFFF) or r.amount>r.max_amount then return nil,'Catalogue quantity or state is invalid' end
        r.category=category
        -- A permit is a state-only ancestor lease, including a nonzero amount.
        if parent then r.max_amount=r.amount end
        snapshot.records[#snapshot.records+1]=r;snapshot.by_address[r.address]=r
        return true
    end
    for _,key in ipairs(order) do
        local child=selected[key]
        local ok,err=add(child,child.category,false);if not ok then return nil,err end
        local current,depth=child,0
        while current.back>0 do
            depth=depth+1
            if depth>16 then return nil,'Catalogue parent chain exceeds the supported depth' end
            if current.back>current.index then return nil,'Catalogue parent chain is invalid' end
            current=all[current.index-current.back+1]
            if current.kind==11 and current.state==1 then
                ok,err=add(current,child.category,true);if not ok then return nil,err end
            end
        end
    end
    local after=self:account_context()
    if not M.same_context(ctx,after) then return nil,'Session changed during catalogue capture' end
    return snapshot
end

function M:_matches(snapshot,row)
    local original=type(row)=='table' and snapshot.by_address[row.address]
    if not original or row.identity~=original.identity then return false end
    local game,why=self:_module();if not game then return nil,why end
    if game~=snapshot.context.game then return false end
    -- Restoration deliberately has no session/solo requirement. Only the exact
    -- retained account owner and record identity may receive its original bytes.
    local owner=self.mem:read(game+C.account,8)
    if not owner then return nil,'Account owner is unreadable' end
    if owner==ZERO then return nil,'Account owner is temporarily unavailable' end
    local account=ptr(owner)
    if not account then return nil,'Account owner is invalid' end
    if account~=snapshot.context.account then return false end
    local count=self.mem:u32(account+C.account_count)
    if count==nil then return nil,'Account count is unreadable' end
    if not integer(count,C.max_rows) then return nil,'Account count is invalid' end
    if original.index>=count or u32(row.identity)>=count then return false end
    local prefix=self.mem:read(row.address,20)
    local index=self.mem:read(original.index_address,12)
    if not prefix or not index then return nil,'Record identity is unreadable' end
    return prefix..index==row.identity
end

function M:adapter(snapshot)
    assert(type(snapshot)=='table' and snapshot.context and snapshot.by_address,'Invalid catalogue snapshot')
    local backend=self
    local io={}
    function io.matches(row)return backend:_matches(snapshot,row)end
    function io.read(row,field)
        local offset=field=='state' and C.state or field=='amount' and C.amount
        if not offset or io.matches(row)~=true then return nil end
        return backend.mem:u32(row.address+offset)
    end
    function io.write(row,field,value)
        local offset=field=='state' and C.state or field=='amount' and C.amount
        if not offset or not integer(value,2) or (field=='state' and value<1)
            or (field=='amount' and value>1) then return false,'Unsupported catalogue write' end
        if io.matches(row)~=true then return false,'Catalogue identity changed' end
        local current=backend.mem:u32(row.address+offset)
        if current==nil then return false,'Catalogue field is unreadable' end
        if field=='state' and current~=1 and current~=2 then return false,'Catalogue state is foreign' end
        if field=='amount' and current~=0 and current~=1 then return false,'Catalogue amount is foreign' end
        if (field=='state' and value==2) or (field=='amount' and value==1) then
            local ctx=backend:account_context()
            if not M.same_context(ctx,snapshot.context) then return false,'Session changed' end
        end
        if io.matches(row)~=true then return false,'Catalogue identity changed before copy' end
        return backend.mem:copy(row.address+offset,le32(value))
    end
    return io
end

function M:inspect(snapshot)
    local ctx,why=self:account_context()
    if not ctx then return nil,why end
    if not M.same_context(ctx,snapshot.context) then return false,'Session changed' end
    for _,row in ipairs(snapshot.records) do
        local same,err=self:_matches(snapshot,row)
        if same~=true then return same,err or 'Catalogue identity changed' end
    end
    return true
end

M.constants=C
M.fingerprints=FPS
-- Independently validated witnesses per feature. Packed/lazy code for an
-- unrelated manager must not disable every gameplay control.
local GAMEPLAY_GROUPS={
    state={{0x3A1179,'488b0d8803940248bafd138a1d7b3bc55f4881c1d8fa0100'},{0x3A1AB3,'488b0d4efa930248bafd138a1d7b3bc55f4881c1d8fa0100'},{0x3AB394,'488b0d6d619302ba2b0000004881c160aabb044883c4205b'}},
    mode={{0x39CA3B,'488b058e80b202488bd9837808000f84900000008b4040ff'},{0x39CC1C,'488b05ad7eb2028378080074268b4040ffc883f806771c48'},{0x39CE3D,'488b058c7cb202837808000f84830000008b4040ffc883f8'}},
    director={{0x314FBA,'488b0daf01bb0283b9800600000076574881c1d439050033'},{0x308BEB,'488b0dde929d0283b9800600000076514881c1d436050033'},{0x379E8B,'488b053e809602488bd983b88006000000740980b84c3705'}},
    world={{0xBDAE3,'488b0d8e99e0028b50084883c4205be9a90be700488bc348'},{0xBC835,'488b0d7c79c2028b5008e8cc01db00eb28488bcfe8d20b41'},{0xD0EBB,'488b0df632c1028b5008e946bbd900c34883ec20c381f97f'}},
    health={{0x3A8165,'488b0d4cc9b1024533c04889b42488000000448b89381000'},{0x4CF22A,'4c8b1587589f027507b8ffffffffeb7e458b8a3810000045'},{0x4DA565,'488b0d4ca59e02448b89381000008b99401000000fafd841'}},
    inventory={{0x3CA2B0,'4c8b05b1a8af0233db8bcb458b4830458b5038440fafd241'},{0x3B3B69,'4c8b0d78dd920248896c24304889742440458b4130458b59'},{0x4475CB,'488b0d96d5a70241b903000000f30f59e8f3410f116d0849'}},
    magazine={{0x3C73C9,'488b05a8d6af02488b4850393c91400f9fc6b902000000e8'},{0x3C73F0,'488b0581d6af02488b4850833c9100400f9fc70f28c70f57'},{0x3CA335,'488b053ca7af02488b4850833c9100400f9fc6b901000000'}},
}
for _,group in pairs(GAMEPLAY_GROUPS)do for _,pin in ipairs(group)do
    pin.bytes=pin[2]:gsub('%x%x',function(v)return string.char(tonumber(v,16))end)
end end
local REQUIRED={freeze_timer={'state','mode','director'},freeze_health={'world','health'},
    freeze_ammo={'world','inventory','magazine'},no_reload={'world','inventory','magazine'}}
-- Records this game build changed and whose new layout has not been read in the running game.
-- A feature that reads one refuses with the reason; nothing is read through the old layout.
-- 26926980: the code that indexes the player inventory multiplies by 56 where it multiplied by
-- 48 (two more equipment slots), so which field is which in a row is not known yet.
M.unchecked={inventory='the player inventory record grew from 48 to 56 bytes in 8.0.0'}
function M:validate_gameplay(feature,c)
    self._gameplay_checks=self._gameplay_checks or {}
    for _,name in ipairs(REQUIRED[feature]or {})do
        if M.unchecked[name] then return false,'Not checked on this game build yet: '..M.unchecked[name] end
    end
    for _,name in ipairs(REQUIRED[feature]or {})do
        if self._gameplay_checks[name]~=c.game then
            local matched,cold=false,nil
            for _,pin in ipairs(GAMEPLAY_GROUPS[name])do
                local have=self.mem:read(c.game+pin[1],#pin.bytes)
                if have==pin.bytes then matched=true;break end
                if have==nil then cold=cold or pin[1] end
            end
            -- An encrypted page (the game has not run that code yet) is a wait; the next start checks again.
            if not matched and cold then return false,('Waiting for gameplay %s code at game+%X'):format(name,cold) end
            if not matched then return false,'Gameplay '..name..' fingerprint mismatch' end
            self._gameplay_checks[name]=c.game
        end
    end
    return true
end
function M:gameplay_context()
    local c,why=self:context()
    if not c then return nil,why end
    c.world=self.mem:ptr(c.game+0x2EC7478)
    if not c.world then return nil,'Gameplay world is unavailable' end
    return c
end
function M:passive_ai_context() return self:gameplay_context() end
-- When the code warm-up may run: the game is past its boot (a main world, the game's own world and local player
-- pointers). Deliberately not context()/gameplay_context(): those prove the catalogue fingerprints first, and on
-- 26926980 the catalogue pages (17BA000, 11C0000, 138E000, 191B000, 549000, 11CB000) are themselves encrypted until
-- something runs them, so gating the warm-up on them left it waiting on the pages it exists to decrypt (2026-12-09
-- ship run: "Waiting for catalogue code at game+17BAB52" until the game ran that code itself). No hosting or
-- roster requirement either: a squad guest needs the same pages. The warm-up table checks the build (PE stamp).
function M:warm_context()
    local game,why=self.mem:_module()
    if not game then return nil,why end
    if why~=nil and why~=C.stamp then return nil,'Unsupported game.dll build' end
    local sr=rawget(_G,'stingray')
    local application=sr and sr.Application
    local ok,world=pcall(function()return application and application.main_world()end)
    if not ok or not world then return nil,'Main world is unavailable' end
    if not self.mem:ptr(game+0x2EC7478) or not self.mem:ptr(game+C.player) then return nil,'Waiting for an active player' end
    return true
end
return M
