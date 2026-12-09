-- Rapid Vent for the LAS-22 Shear: while RELOAD is held and the weapon in hand is cooling,
-- each frame's own heat drop is tripled, so heat leaves 200% faster (three times the
-- normal rate) whatever heatsink is fitted. Build 26568081 layout, data only: heat manager at game+2CE1F08
-- (entity map +28, descriptors +40, records +50 stride 72, second array +58 stride 12).
-- A record keeps heat (0..100) at +4 and +8, heat/100 at +30 and heat*10 at +38 and +3C;
-- the second array repeats heat at +4. The game restores a copy changed on its own, so
-- all of them are written together. Nothing is held between frames and nothing is restored.
local M={}
local SHEAR=('7e3145a5baa4b948'):gsub('%x%x',function(pair) return string.char(tonumber(pair,16)) end):reverse()
local MANAGER,INVENTORY=0x2EC51A8,0x2EC4B68
local EXTRA=2 -- added on top of the game's own drop
local function word(s,at)
    local a,b,c,d=s:byte(at+1,at+4)
    return a+b*256+c*65536+d*16777216
end
local function le(n)
    return string.char(n%256,math.floor(n/256)%256,math.floor(n/65536)%256,math.floor(n/16777216)%256)
end
-- IEEE single precision in plain arithmetic (the kit also runs without a bit library).
function M.f32(s,at)
    local n=word(s,at or 0)
    local sign=n>=2147483648 and -1 or 1
    local exponent=math.floor(n/8388608)%256
    local fraction=n%8388608
    if exponent==255 then return fraction==0 and sign*math.huge or 0/0 end
    if exponent==0 then return sign*fraction*2^-149 end
    return sign*(1+fraction/8388608)*2^(exponent-127)
end
function M.bytes32(value)
    if value==0 or value~=value then return le(0) end
    local sign=0
    if value<0 then sign,value=2147483648,-value end
    local mantissa,exponent=math.frexp(value) -- value = mantissa * 2^exponent, mantissa in [0.5,1)
    local fraction=math.floor((mantissa*2-1)*8388608+0.5)
    exponent=exponent+126
    if fraction==8388608 then fraction,exponent=0,exponent+1 end
    if exponent<=0 then return le(sign) end
    if exponent>=255 then return le(sign+2139095040) end
    return le(sign+exponent*8388608+fraction)
end
local f32,bytes32=M.f32,M.bytes32

function M.new(host,held)
    local mem=host.mem
    local self={enabled=false,message='Off'}
    local last -- {record=, heat=}: the value left behind on the previous held frame
    -- The heat record and second-array entry of the Shear in hand, or nil and why.
    local function locate()
        -- The weapon in hand is read from the player inventory record; on a game build where
        -- that record is unchecked (src/backend.lua) nothing here reads it.
        local unchecked=host.unchecked and host.unchecked.inventory
        if unchecked then return nil,'Not checked on this game build yet: '..unchecked end
        local c,why=host:gameplay_context()
        if not c then return nil,why end
        local unit=mem:u32(c.player+0x3A8)
        local index=unit and mem:hashmap(c.world+0xF89888,unit)
        local entity=index and mem:u32(c.world+0xF998D8+index*24+8)
        if not entity or entity==0xFFFFFFFF then return nil,'Waiting for the local player' end
        local inventory=mem:ptr(c.game+INVENTORY)
        local at=inventory and mem:hashmap(inventory+40,entity)
        local rows=at and mem:ptr(inventory+80)
        local row=rows and mem:read(rows+at*48,48)
        if not row then return nil,'Waiting for player inventory' end
        local slot=word(row,28)
        local weapon=slot>=1 and slot<=3 and word(row,(slot-1)*4) or 0
        if weapon==0 or weapon==0xFFFFFFFF then return nil,'No weapon in hand' end
        local manager=mem:ptr(c.game+MANAGER)
        local count=manager and mem:u32(manager+0x10)
        local i=count and count<=4096 and mem:hashmap(manager+0x28,weapon)
        if not i or i>=count then return nil,'Weapon in hand has no heat' end
        local descriptors,records,second=mem:ptr(manager+0x40),mem:ptr(manager+0x50),mem:ptr(manager+0x58)
        local descriptor=descriptors and mem:ptr(descriptors+i*8)
        local identity=descriptor and mem:read(descriptor,12)
        if not identity or not records or not second or word(identity,8)~=weapon then return nil,'Heat owner changed' end
        if identity:sub(1,8)~=SHEAR then return nil,'Weapon in hand is not the LAS-22 Shear' end
        return records+i*72,second+i*12+4
    end
    local function step(dt)
        local record,copy=locate()
        if not record then last=nil;return copy end
        local raw,mirror=mem:read(record,72),mem:read(copy,4)
        if not raw or not mirror then last=nil;return 'Heat is unreadable' end
        local heat=f32(raw,4)
        -- Every copy must tell the same story before any of them is touched.
        if not (heat>=0 and heat<=100) or f32(raw,8)~=heat or math.abs(f32(raw,0x38)-heat*10)>1
            or math.abs(f32(raw,0x3C)-heat*10)>1 or math.abs(f32(raw,0x30)-heat/100)>0.01
            or math.abs(f32(mirror)-heat)>2 then
            last=nil;return 'Heat layout changed'
        end
        local before=last
        last={record=record,heat=heat}
        if not before or before.record~=record then return 'Ready' end
        local drop=before.heat-heat
        -- A natural frame of cooling only: not firing, not an emptied heatsink, not a hitch.
        local limit=80*math.max(1/240,math.min(0.1,tonumber(dt) or 0))
        if drop<=0 or drop>limit or heat<=0 or heat>=100 then return 'Ready' end
        local value=math.max(0,heat-drop*EXTRA)
        local both=bytes32(value)..bytes32(value)
        local hot=bytes32(value*10)
        local function put(address,data)
            local ok,why=mem:copy(address,data)
            if not ok then error(why or 'Heat write failed',0) end
        end
        put(record+4,both);put(record+0x30,bytes32(value/100));put(record+0x38,hot..hot);put(copy,bytes32(value))
        last.heat=f32(bytes32(value))
        return 'Venting'
    end
    function self:set_enabled(value)
        self.enabled=value==true
        if not self.enabled then last=nil;self.message='Off' end
        return true
    end
    function self:update(dt)
        if not self.enabled then return end
        local ok,down=pcall(held)
        if not ok or down~=true then
            last=nil
            self.message=ok and 'Ready' or tostring(down)
            return
        end
        local called,message=pcall(step,dt)
        if not called then last=nil end
        self.message=tostring(message):gsub('^.-:%d+: ','')
    end
    function self:status() return 'Rapid vent: '..self.message end
    return self
end
return M
