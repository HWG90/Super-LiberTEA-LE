-- Unlocks follow the local player into another squad. The catalogue is the local player's
-- own account, so being a squad guest must not release it. Gameplay holds, hidden weapons
-- and remembered equipment change shared or host-owned state and stay with the local host.
package.preload.cffi=function()return require('ffi')end
mod={require=function(path)return dofile(path)end}
local Backend=dofile('src/backend.lua')
local C=Backend.constants

-- Sparse byte memory: a read succeeds only when every byte of the range exists.
local store={}
local function put(at,bytes)for i=1,#bytes do store[at+i-1]=bytes:byte(i)end end
local function le(value,size)
    local out={}
    for i=1,size do out[i]=string.char(value%256);value=math.floor(value/256)end
    return table.concat(out)
end
local mem={_image_size=0x356e000,copies=0}
local game,stamp=0x10000000,0x6B071448
function mem:_module()return game,stamp end
function mem:read(at,n)
    local out={}
    for i=0,n-1 do
        local byte=store[at+i]
        if not byte then return nil,'Memory is unreadable'end
        out[#out+1]=string.char(byte)
    end
    return table.concat(out)
end
local function number(at,n)
    local raw=mem:read(at,n)
    if not raw then return nil end
    local value=0
    for i=n,1,-1 do value=value*256+raw:byte(i)end
    return value
end
function mem:u32(at)return number(at,4)end
function mem:ptr(at)local value=number(at,8);return value and value~=0 and value or nil end
function mem:copy(at,bytes)put(at,bytes);self.copies=self.copies+1;return true,nil,#bytes end

for _,pin in ipairs(Backend.fingerprints)do put(game+pin[1],pin.bytes)end
local account,player,network,roster=0x20000000,0x30000000,0x40000000,0x50000000
put(game+C.account,le(account,8));put(account+C.account_count,le(2,4))
put(game+C.player,le(player,8))
put(game+C.network,le(network,8));put(game+C.roster,le(roster,8))
local world={}
stingray={Application={main_world=function()return world end}}
local ME,OTHER,NONE='\17\34\51\68\85\102\119\136','\1\2\3\4\5\6\7\8',string.rep('\0',8)
local function session(mine,host)
    put(network+C.local_peer,mine);put(network+C.host_peer,host)
    put(roster,string.rep('\0',C.roster_stride*C.roster_count))
    if host~=NONE then put(roster,host)end
    if mine~=NONE then put(roster+C.roster_stride,mine)end
end
local b=Backend.new(nil,mem)

-- Own squad: every feature has its session.
session(ME,ME)
local hosted=assert(b:account_context())
assert(hosted.account==account and hosted.count==2 and hosted.world==world)
assert(b:context(),'Local host keeps the gameplay context')

-- Another squad: the account catalogue is still the local player's.
session(ME,OTHER)
local guest,why=b:account_context()
assert(guest,'A squad guest keeps the local account catalogue: '..tostring(why))
assert(guest.local_peer==ME and guest.host_peer==OTHER)
assert(not Backend.same_context(hosted,guest),'Joining a squad is a session change')
local refused
refused,why=b:context()
assert(refused==nil and why=='The local player must host this session',tostring(why))
put(game+0x2EC7478,le(0x60000000,8))
refused,why=b:gameplay_context()
assert(refused==nil and why=='The local player must host this session','Gameplay holds stay with the local host')
refused,why=b:passive_ai_context()
assert(refused==nil and why=='The local player must host this session','Passive AI stays with the local host')

-- A guest lease may be written, and only while that same session lasts.
local row={address=account+C.records,index_address=account+C.index,index=0}
put(row.address,le(0,4)..le(0xAABBCCDD,4)..string.rep('\1',12)..le(1,4))
put(row.index_address,le(0,4)..le(0xAABBCCDD,4)..le(0x01010101,4))
put(row.address+C.amount,le(0,4))
row.identity=mem:read(row.address,20)..mem:read(row.index_address,12)
local snapshot={context=guest,records={row},by_address={[row.address]=row}}
local io=b:adapter(snapshot)
assert(io.write(row,'state',2)==true and io.read(row,'state')==2,'A guest unlock lease is written')
session(ME,ME)
local wrote,problem=io.write(row,'amount',1)
assert(wrote==false and problem=='Session changed',tostring(problem))
assert(io.write(row,'state',1)==true and io.read(row,'state')==1,'Restoring needs no session')

-- No session yet, or the host is not known yet: wait.
session(NONE,NONE)
refused,why=b:account_context()
assert(refused==nil and why=='Waiting for a session',tostring(why))
session(ME,NONE)
refused,why=b:account_context()
assert(refused==nil and why=='Waiting for a session',tostring(why))

-- The unlock controller takes its session from the account context alone.
local Core=dofile('src/core.lua')
mod={require=function(path)
    if path=='src/core.lua'then return Core end
    assert(path=='src/freezes.lua')
    return {new=function()return {is_clean=function()return true end,set=function()return true end,
        stop=function()end,status=function()return ''end,update=function()end}end}
end}
local Controller=dofile('src/controller.lua')
local rows={{address=200,identity='locked',category='weapons',state=1,amount=0,max_amount=1}}
local fake={}
function fake:context()return nil,'The local player must host this session'end
function fake:account_context()return {session=1}end
function fake:same_context(a,c)return a and c and a.session==c.session end
function fake:capture()
    local s={context=self:account_context(),records={}}
    for _,r in ipairs(rows)do local n={};for k,v in pairs(r)do n[k]=v end;s.records[#s.records+1]=n end
    return s
end
function fake:adapter()
    local a={}
    function a.matches(r)return r.address==rows[1].address end
    function a.read(_,field)return rows[1][field]end
    function a.write(_,field,value)rows[1][field]=value;return true end
    return a
end
local messages={}
local controller=Controller.new(fake,function(text)messages[#messages+1]=text end)
assert(controller:set_enabled(true))
for _=1,30 do controller:update(.1)end
assert(rows[1].state==2 and rows[1].amount==1,'Unlocks apply in a joined squad: '..tostring(messages[#messages]))
for _,text in ipairs(messages)do assert(not text:find('host'),'No host wording for unlocks: '..text)end
print('PASS: unlock catalogue as squad guest; gameplay context host-only; session-bound guest writes; restore without session')
