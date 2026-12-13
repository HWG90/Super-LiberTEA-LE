-- Code warm-up for the Gadget Kit. game.dll keeps code pages encrypted (PAGE_NOACCESS) until the game first runs
-- them; a kit witness on such a page reads as unreadable and its feature waits (the catalogue at 191B000 until the
-- Armory opens). Executing one `ret` on the page makes the game's own handler decrypt it. Brought back on 8.0.1 at the
-- user's request (2026-12-13), with byte proof instead of the 26926980 PE-stamp gate:
--   1. every listed site is read first (ReadProcessMemory, 8 bytes each); a readable site whose bytes differ from the
--      table means the code is not the code the table was made from, and then nothing is executed at all;
--   2. only a site whose 8 bytes were seen in a live capture of the code (the 4th field, `seen`) is ever executed, and
--      only while its page is a committed no-access image page; a site never seen stays waiting for the game;
--   3. after each touch the site must read back as its 8 bytes, else the warm-up stops.
-- code_warmup_sites.lua lists one checked ret per page; main calls step() once per frame once the game has a world and
-- a local player (backend:warm_context); each call executes at most one ret.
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
        -- No build identity: a page that reads is checked by its own bytes below.
        self.read=read
    end
    local function finish(why)
        self.done=true
        local summary=('Code warm-up: %d pages ready, %d decrypted now, %d left for the game%s%s'):format(self.warm,
            self.touched,#(self.cold or{})-(self.next_cold or 1)+1+(self.unseen or 0),why and('; '..why)or'',
            #self.failed>0 and('; %d failed: %s'):format(#self.failed,table.concat(self.failed,', ',1,math.min(#self.failed,4)))or'')
        log(summary);self.summary=summary
        return true
    end
    -- Survey first (8 reads per call), then at most one touch per call.
    function self:step()
        if self.done then return true end
        if not base then bind()end
        if not self.cold then
            self.pending=self.pending or{}
            for _=1,8 do
                self.index=self.index+1
                local site=sites.sites[self.index]
                if not site then
                    if #self.failed>0 then self.cold={};return finish('code differs from the table, nothing executed')end
                    self.cold,self.next_cold,self.unseen={},1,0
                    for _,c in ipairs(self.pending)do
                        if c[4]then self.cold[#self.cold+1]=c else self.unseen=self.unseen+1 end
                    end
                    return false
                end
                local page,ret,expected=site[1],site[2],unhex(site[3])
                assert(ret>=page and ret<page+4096 and #expected==8,'Malformed warm-up site')
                local got=self.read(base+ret,8)
                if got==expected then self.warm=self.warm+1
                elseif got~=nil then self.failed[#self.failed+1]=('+0x%x differs'):format(ret)
                else self.pending[#self.pending+1]=site end
            end
            return false
        end
        local site=self.cold[self.next_cold]
        if not site then return finish()end
        self.next_cold=self.next_cold+1
        local page,ret,expected=site[1],site[2],unhex(site[3])
        local got=self.read(base+ret,8)
        if got==expected then self.warm=self.warm+1;return false end   -- the game ran it meanwhile
        if got~=nil then self.failed[#self.failed+1]=('+0x%x differs'):format(ret);return finish('stopped')end
        local r=region[0]
        if num(kernel.GooseKitWarm_VirtualQuery(ffi.cast('const void *',base+ret),region,ffi.sizeof(r)))~=ffi.sizeof(r)
            or num(r.state)~=MEM_COMMIT or num(r.protection)~=PAGE_NOACCESS
            or(num(r.type)~=MEM_IMAGE and num(r.type)~=MEM_MAPPED)then
            self.failed[#self.failed+1]=('+0x%x is not a committed no-access image page (state %x protection %x type %x)'):format(
                ret,num(r.state),num(r.protection),num(r.type))
            return finish('stopped')
        end
        log(('Code warm-up: page +0x%x, ret at +0x%x'):format(page,ret))
        ffi.cast('GooseKitWarm_Touch',base+ret)()
        self.touched=self.touched+1
        got=self.read(base+ret,8)
        if got==expected then self.warm=self.warm+1;return false end
        self.failed[#self.failed+1]=('+0x%x %s after touch'):format(ret,got and'differs'or'still unreadable')
        return finish('stopped')
    end
    function self:status()
        if self.done then return self.summary end
        return ('Code warm-up: %d of %d pages'):format(self.index,self.total)
    end
    return self
end
return M
