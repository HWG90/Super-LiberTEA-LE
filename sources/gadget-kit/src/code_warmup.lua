-- Code warm-up for the Gadget Kit, taken from Bridge Combat's src/code_warmup.lua (same checks, own type names).
-- 26926980 keeps game.dll code pages encrypted (PAGE_NOACCESS) until the game first runs them, so a kit witness on
-- such a page (for example the objective completion step at 60CFE0, which the game runs only when an objective
-- completes) reads as unreadable and the feature refuses. Executing one `ret` on the page makes the game's own
-- handler decrypt it. code_warmup_sites.lua (builds/26926980/maps/gadget-kit/warmup/choose_kit_sites.py) lists one
-- checked ret per page a kit witness or native call touches, gate pages (catalogue, equipment) first. main.lua
-- calls step() once per frame once the game has a world and a local player (backend:warm_context); each call
-- touches at most one page. A page that stays unreadable keeps its feature waiting.
local M={}
local DECLARATIONS=[[
    typedef struct GooseKitWarm_Region {
        uint64_t base, allocation_base;
        uint32_t allocation_protection;
        uint16_t partition, reserved;
        uint64_t size;
        uint32_t state, protection, type, padding;
    } GooseKitWarm_Region;
    void *GooseKitWarm_GetModuleHandleA(const char *name) __asm__("GetModuleHandleA");
    void *GooseKitWarm_GetCurrentProcess(void) __asm__("GetCurrentProcess");
    int GooseKitWarm_ReadProcessMemory(void *process, const void *address, void *buffer, size_t size, size_t *done) __asm__("ReadProcessMemory");
    size_t GooseKitWarm_VirtualQuery(const void *address, GooseKitWarm_Region *region, size_t size) __asm__("VirtualQuery");
    typedef void (*GooseKitWarm_Touch)(void);
]]
local MEM_COMMIT,PAGE_NOACCESS,MEM_IMAGE,MEM_MAPPED=0x1000,0x1,0x1000000,0x40000
local function unhex(s)return(s:gsub('%x%x',function(x)return string.char(tonumber(x,16))end))end
function M.new(options)
    options=options or{}
    local sites=assert(options.sites,'Warm-up sites required')
    local log=options.log or function()end
    local self={done=false,index=0,total=#sites.sites,warm=0,touched=0,failed={}}
    local ffi,kernel,base,process,buffer,done,region
    -- cffi has ffi.tonumber; LuaJIT's tonumber also takes cdata.
    local function num(v)if type(v)=='number'then return v end;return(ffi.tonumber or tonumber)(v)end
    local function bind()
        ffi=require('cffi')
        if not pcall(ffi.typeof,'GooseKitWarm_Touch')then ffi.cdef(DECLARATIONS)end
        kernel=ffi.load('kernel32')
        local handle=kernel.GooseKitWarm_GetModuleHandleA('game.dll')
        assert(handle~=nil,'game.dll is not loaded')
        base=num(ffi.cast('uintptr_t',handle))
        process=kernel.GooseKitWarm_GetCurrentProcess()
        buffer,done,region=ffi.new('uint8_t[64]'),ffi.new('size_t[1]'),ffi.new('GooseKitWarm_Region[1]')
        local function read(at,n)
            done[0]=0
            if kernel.GooseKitWarm_ReadProcessMemory(process,ffi.cast('const void *',at),buffer,n,done)==0 or num(done[0])~=n then return nil end
            return ffi.string(buffer,n)
        end
        -- The same build this table was made from: PE timestamp at e_lfanew+8.
        local dos=assert(read(base,64),'game.dll header is unreadable')
        local pe=dos:byte(61)+dos:byte(62)*256+dos:byte(63)*65536+dos:byte(64)*16777216
        local head=assert(read(base+pe,12),'game.dll PE header is unreadable')
        local stamp=head:byte(9)+head:byte(10)*256+head:byte(11)*65536+head:byte(12)*16777216
        assert(stamp==sites.stamp,('Warm-up table is for build %08X, game is %08X'):format(sites.stamp,stamp))
        self.read=read
    end
    local function finish()
        self.done=true
        local summary=('Code warm-up: %d pages ready, %d decrypted now%s'):format(self.warm,self.touched,
            #self.failed>0 and('; %d failed: %s'):format(#self.failed,table.concat(self.failed,', ',1,math.min(#self.failed,4)))or'')
        log(summary);self.summary=summary
        return true
    end
    -- At most one touch per call: sites whose page already reads are counted and passed over in the same call
    -- (an 8-byte read each), so the table is not spread over one frame per page. Returns true once every site is
    -- handled; the first failure stops the touches.
    function self:step()
        if self.done then return true end
        if not base then bind()end
        local site,page,ret,expected,got
        repeat
            self.index=self.index+1
            site=sites.sites[self.index]
            if not site then return finish()end
            page,ret,expected=site[1],site[2],unhex(site[3])
            assert(ret>=page and ret<page+4096 and #expected==8,'Malformed warm-up site')
            got=self.read(base+ret,8)
            if got==expected then self.warm=self.warm+1 end
        until got~=expected
        if got~=nil then self.failed[#self.failed+1]=('+0x%x differs'):format(ret);return finish()end
        local r=region[0]
        if num(kernel.GooseKitWarm_VirtualQuery(ffi.cast('const void *',base+ret),region,ffi.sizeof(r)))~=ffi.sizeof(r)
            or num(r.state)~=MEM_COMMIT or num(r.protection)~=PAGE_NOACCESS
            or(num(r.type)~=MEM_IMAGE and num(r.type)~=MEM_MAPPED)then
            self.failed[#self.failed+1]=('+0x%x is not a committed no-access image page (state %x protection %x type %x)'):format(
                ret,num(r.state),num(r.protection),num(r.type))
            return finish()
        end
        log(('Code warm-up: page +0x%x (%d/%d), ret at +0x%x'):format(page,self.index,self.total,ret))
        ffi.cast('GooseKitWarm_Touch',base+ret)()
        self.touched=self.touched+1
        got=self.read(base+ret,8)
        if got==expected then self.warm=self.warm+1;return false end
        self.failed[#self.failed+1]=('+0x%x %s after touch'):format(ret,got and'differs'or'still unreadable')
        return finish()
    end
    function self:status()
        if self.done then return self.summary end
        return ('Code warm-up: %d of %d pages'):format(self.index,self.total)
    end
    return self
end
return M
