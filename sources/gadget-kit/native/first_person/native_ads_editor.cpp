// Fresh native arms/weapon offsets plus paired carrier-depth normalization.
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <intrin.h>
#include "native_memory.h"
#include <atomic>
#include <cstdint>
#include <cstring>
#include <cmath>
#include "native_ads_editor.h"
#include "presentation_phase.h"
#include "zoom_gain_math.h"
using Setter=void (*)(uint32_t,uint32_t,const float*);
using Getter=const float* (*)(uint32_t,uint32_t);
static SRWLOCK control_lock=SRWLOCK_INIT,policy_lock=SRWLOCK_INIT;
static constexpr unsigned SLOT_COUNT=4;
static std::atomic<Setter> originals[SLOT_COUNT]{};
static std::atomic<uint32_t> installed{0},armed{0},reserved{0},expired{0},last_error{0};
static std::atomic<uint64_t> seen[2]{},forwarded[2]{},rig_return{0},rotation_return{0};
static std::atomic<uint64_t> getter_return{0},active_generation{0};
static std::atomic<uint64_t> carrier_return{0};
static std::atomic<uint32_t> watched_viewmodel{0};
static std::atomic<uint64_t> weapon_updates{0},zero_restores{0};
static uint64_t slots[SLOT_COUNT]{},slot_image=0;
static bool possible[SLOT_COUNT]{};
extern "C" const float* NADSE_Input90Thunk(uint32_t,uint32_t);
extern "C" const float* NADSE_Input00Thunk(uint32_t,uint32_t);
extern "C" uint32_t NADSE_InputCompareExchange(uint64_t,uint32_t,uint32_t,uint32_t*);
extern "C" void NADSE_InputCASFault(),NADSE_InputCASRecovery();
extern "C" EXCEPTION_DISPOSITION NADSE_InputCASException(EXCEPTION_RECORD* exception,void*,CONTEXT* context,void*) {
    // Static unwind metadata covers exactly our DLL's single atomic write.
    // Other faults continue through the normal Windows exception machinery.
    if(exception&&context&&exception->ExceptionCode==EXCEPTION_ACCESS_VIOLATION
        &&exception->ExceptionFlags==0&&exception->NumberParameters>=2
        &&exception->ExceptionInformation[0]<=1
        &&exception->ExceptionAddress==reinterpret_cast<void*>(&NADSE_InputCASFault)
        &&context->Rip==reinterpret_cast<uint64_t>(&NADSE_InputCASFault)
        &&exception->ExceptionInformation[1]>=context->Rcx&&exception->ExceptionInformation[1]<context->Rcx+4) {
        context->Rip=reinterpret_cast<uint64_t>(&NADSE_InputCASRecovery);
        return ExceptionContinueExecution;
    }
    return ExceptionContinueSearch;
}
static std::atomic<Getter> input_original{nullptr};
static uint64_t input_slot=0;
static bool input_possible=false;
static std::atomic<bool> input_mode{false};
static std::atomic<uint64_t> input_return{0};
static std::atomic<uint64_t> input_watched_request{0},input_lease_generation{0};
// control_lock protects the lease generation and prevents stale GUI handles
// from changing or ending a later preview. Counter zero is never issued.
static uint64_t generation_counter=0,owned_generation=0,retired_generation=0;
// Lifecycle-owned immutable deadline, accessed only under control_lock. Stats
// need policy_lock only when a timed lease has reached its restoration point.
static uint64_t stats_deadline=0;
#if defined(NADSE_FIXTURE)
static uint32_t fixture_cas_calls=0,fixture_cas_fail_at=0;
static uint32_t fixture_foreign_cas_at=0;
static uint64_t fixture_foreign_value=0;
static bool fixture_slot_unreadable=false,fixture_slot_readonly=false,fixture_fail_rollback=false;
static uint64_t fixture_unreadable_slot=0;
static HANDLE fixture_before_arm_reached=nullptr,fixture_continue_arm=nullptr;
static HANDLE fixture_rotation_before_policy_reached=nullptr,fixture_rotation_continue_policy=nullptr;
static uint64_t* fixture_output_to_check=nullptr;
static bool fixture_generation_published=true;
static uint64_t fixture_reads=0;
static uint64_t fixture_read_bytes=0;
static uint64_t fixture_depth_frame=0;
static uint64_t fixture_depth_mutation=0;
static uint8_t fixture_depth_mutation_byte=0;
#endif
static constexpr uint32_t POSITION=0x1f23d0,ROTATION=0x1f2550,BRANCH_ROTATION=0x1f2470,LOCAL_POSITION=0x1f2100;
static constexpr uint32_t CALLS[2]={0x129d615,0x129d635};
static constexpr uint32_t RIG_CALL=0x129d26c,ROTATION_CALL=0x129df3b,OBSERVE_CALL=0x129c881,GRAPH_GETTER=0x28d540,RIG_NODE=5;
static constexpr uint32_t API_OFFSETS[SLOT_COUNT]={0x38,0x48,0x40,0};
static constexpr uint32_t WRAPPERS[SLOT_COUNT]={POSITION,ROTATION,BRANCH_ROTATION,LOCAL_POSITION};
static constexpr const char* PREFIX[SLOT_COUNT]={
    "48895c240848896c24104889742418574883ec20498be88bf28bf9e860e2eaff488bc8488bd84c8b0841ff91e8000000",
    "48895c240848896c24104889742418574883ec20498be88bf28bf9e8e0e0eaff488bc8488bd84c8b0841ff91e8000000",
    "48895c24084889742410574881eca0000000440f29b42490000000498bd84863fae8bae1eaff488bc8488bf04c8b0841",
    "40534883ec204863dae842e5eaff488bc84c8b0041ff90e8000000488bcb48c1e1064883c124488b40204803c14883c4205bc3"};
enum Error:uint32_t { OK=0,INVALID_CONFIG=1,BUSY=2,READ_FAILED=3,IMAGE_MISMATCH=4,
    CODE_MISMATCH=5,API_MISMATCH=6,OWNER_MISMATCH=7,UNIT_MISMATCH=8,PIN_FAILED=9,
    SLOT_NOT_WRITABLE=10,CAS_MISMATCH=11,CAS_FAULT=12,CLEANUP_PENDING=13,SIGHT_NODE_UNAVAILABLE=14,
    GRAPH_MISMATCH=15,POSE_INVALID=16,TOKEN_MISMATCH=17,DEADLINE_EXPIRED=18 };
struct DepthProbe {uint64_t buckets=0;uint32_t cap=0,start=0,count=0;uint64_t rows[64]{};};
struct DepthData {
    uint64_t pool=0,world=0,settings=0,data=0,resource_table=0,resource_row=0,parameters=0,packed=0;
    uint8_t pool_bytes[0x88]{},data_bytes[0xfc]{},parameter_bytes[16]{},resource_bytes[16]{};
    DepthProbe primary,overrides;float degrees=0,zoom[3]{},coefficient[3]{},near_term[2]{};
};
struct DepthState {
    bool checked=false,code_ok=false,signature_set=false,valid=false,previous_known=false;
    uint32_t signature[4]{};uint64_t next_check=0,retry_at=0,refreshes=0,checks=0;
    float current=0,previous=0,current_reference=0,previous_reference=0;
    NADSE_DepthStats observed{};
    DepthData data;
};
struct DepthObservation {
    uint64_t native_stack=0,generation=0,request=0;uint32_t thread=0;bool ready=false;
    uint8_t frame[0x24]{};
    uint8_t request_state[0x24]{};
};
struct CarrierPending {DepthObservation observation;float delta=0;bool ready=false;};
struct Policy {
    NADSE_Config c{};uint64_t camera=0,controller=0,descriptor=0,object=0,weapon_object=0,deadline=0;
    uint8_t descriptor_bytes[20]{},weapon_bytes[20]{};
    uint64_t graph_vtable=0,graph_links=0,graph_hashes=0;
    bool native_aiming=false,shoulder_aiming=false,full_ads=false,rig_shifted=false,rotation_shifted=false,carrier_shifted=false;
    bool zoom_policy_active=false;
    float baseline[4]{},rotation_baseline[4]{};
    float carrier_baseline[4]{},carrier_written[3]{};uint64_t carrier_poses=0;
    bool carrier_checked=false,carrier_code_ok=false;
    float motion[3]{};
    float ads_placement[3]{};
    bool authored_ads_rotation=false;
    float rotation[4]{0,0,0,1};
    PresentationPhase::State shared{};float weight=0,target=1,start_weight=0;uint64_t blend_start=0;
    // Entry guard and trace for rig node 5's rotation (see entry_rotation).
    bool entry_position_seen=false,steady=false;
    uint64_t armed_at=0;bool guard_have[2]{},guard_seen=false;uint32_t guarded=0,trace_count=0,guard_still=0;float guard_previous[4]{};
    NADSE_RotationTraceRow trace[NADSE_ROTATION_TRACE_ROWS]{};
    DepthState depth;
    DepthObservation observation;
    CarrierPending carrier;
};
static Policy policy;
// Display-only values never make a stats reader wait for an engine setter.
// Policy writers remain serialized; a disarmed new Begin resets its own tuple.
struct Display {float blend=0,target=1;};
static Display display_cache; // control_lock only; callbacks never touch it.
static std::atomic<uint32_t> display_sequence{0};
static std::atomic<float> display_blend{0},display_target{1};
static_assert(std::atomic<float>::is_always_lock_free,"Pose diagnostics require lock-free floats");
static void publish_diagnostics(const Policy& p) {
    display_sequence.fetch_add(1,std::memory_order_seq_cst);
    display_blend.store(p.weight,std::memory_order_seq_cst);
    display_target.store(p.target,std::memory_order_seq_cst);
    display_sequence.fetch_add(1,std::memory_order_seq_cst);
}
static void read_diagnostics(NADSE_Stats& s) {
    const uint32_t before=display_sequence.load(std::memory_order_seq_cst);
    if((before&1)==0) {
        const Display next{display_blend.load(std::memory_order_seq_cst),display_target.load(std::memory_order_seq_cst)};
        if(before==display_sequence.load(std::memory_order_seq_cst))display_cache=next;
    }
    s.blend=display_cache.blend;s.target_weight=display_cache.target;
}
static bool read(uint64_t at,void* out,size_t length) {
    if(at<65536 || at>=0x800000000000ULL || length>1024 || at+length>=0x800000000000ULL)return false;
#if defined(NADSE_FIXTURE)
    ++fixture_reads;
    fixture_read_bytes+=length;
#endif
    SIZE_T actual=0;return ReadProcessMemory(GetCurrentProcess(),reinterpret_cast<const void*>(at),out,length,&actual)!=0 && actual==length;
}
template<class T> static bool value(uint64_t at,T& out) {return read(at,&out,sizeof out);}
static bool pointer(uint64_t at,uint64_t& out) {return value(at,out) && out>=65536 && out<0x800000000000ULL;}
static void error(uint32_t code) {last_error.store(code,std::memory_order_release);}
static bool reject(uint32_t code) {error(code);return false;}
static bool image(uint64_t base,uint32_t stamp,uint32_t length) {
    IMAGE_DOS_HEADER dos{};IMAGE_NT_HEADERS64 nt{};
    return read(base,&dos,sizeof dos) && dos.e_magic==IMAGE_DOS_SIGNATURE && dos.e_lfanew>=64 && dos.e_lfanew<=4096
        && read(base+dos.e_lfanew,&nt,sizeof nt) && nt.Signature==IMAGE_NT_SIGNATURE
        && nt.FileHeader.Machine==IMAGE_FILE_MACHINE_AMD64 && nt.OptionalHeader.Magic==IMAGE_NT_OPTIONAL_HDR64_MAGIC
        && (stamp==0||nt.FileHeader.TimeDateStamp==stamp)/*any build when 0: every address is proven by its own bytes*/
        && (length==0?nt.OptionalHeader.SizeOfImage>=0x1000000:nt.OptionalHeader.SizeOfImage==length);
}
static bool bytes(uint64_t at,const char* hex) {
    uint8_t actual[128]{};const size_t count=std::strlen(hex)/2;
    if(!count || count>sizeof actual || !read(at,actual,count))return false;
    for(size_t i=0;i<count;++i) {
        auto digit=[](char c)->uint8_t{return static_cast<uint8_t>(c<='9'?c-'0':c-'a'+10);};
        if(actual[i]!=static_cast<uint8_t>((digit(hex[i*2])<<4)|digit(hex[i*2+1])))return false;
    }
    return true;
}
static bool executable(uint64_t at) {
    MEMORY_BASIC_INFORMATION r{};
    if(VirtualQuery(reinterpret_cast<const void*>(at),&r,sizeof r)!=sizeof r || r.State!=MEM_COMMIT || !pe_section_mapping(r))return false;
    return r.Protect==PAGE_EXECUTE_READ || r.Protect==PAGE_EXECUTE_READWRITE || r.Protect==PAGE_EXECUTE_WRITECOPY;
}
static bool unit_object(const NADSE_Config& c,uint32_t ref,uint64_t& object) {
    uint64_t registry=0,gens=0,objects=0;uint32_t cap=0;uint8_t generation=0;
    const uint32_t index=ref&0x3fffff;
    return pointer(c.exe+0x1ac08b8,registry) && value(registry+0x98,cap) && index<cap && cap<=0x400000
        && pointer(registry+0xA0,gens) && value(gens+index,generation)
        && generation==static_cast<uint8_t>(ref>>22) && pointer(registry+0x88,objects)
        && pointer(objects+static_cast<uint64_t>(index)*8,object);
}
static bool ownership(Policy& p,bool entering) {
    const NADSE_Config& c=p.c;
    uint64_t ctx=0,owner=0,camera=0,controller=0,descriptor=0,object=0,weapon_object=0;
    uint32_t count=0,head=0,tail=0,viewmodel=0;
    uint8_t d[20]{},wd[20]{},flags[24]{},controller_bytes[6]{};uint32_t request[4]{};
    if(!pointer(c.game+0x300be00,ctx) || ctx!=c.context || !pointer(ctx,camera)
        || !pointer(c.game+0x2ec5180,owner) || owner!=c.avatar_owner
        || !pointer(c.game+0x301c108,controller) || !read(controller,controller_bytes,sizeof controller_bytes)
        || !value(owner+0x6C,count) || count==0 || count>8 || c.avatar_index>=count
        || !pointer(owner+0x110+static_cast<uint64_t>(c.avatar_index)*8,descriptor)
        || !read(descriptor,d,sizeof d) || !read(owner+0x53e8c0+static_cast<uint64_t>(c.avatar_index)*0x1278,flags,sizeof flags)
        || !value(owner+0x53e9f8+static_cast<uint64_t>(c.avatar_index)*0x1278,viewmodel)
        || viewmodel!=c.viewmodel || !unit_object(c,c.viewmodel,object) || !unit_object(c,c.weapon_unit,weapon_object)
        || !read(c.weapon_descriptor,wd,sizeof wd) || !value(ctx+0x1F8,head) || !value(ctx+0x1FC,tail)
        || head>=32 || tail>=32)return false;
    uint32_t avatar=0,body=0;std::memcpy(&avatar,d+8,4);std::memcpy(&body,d+12,4);
    uint32_t weapon=0,weapon_unit=0;std::memcpy(&weapon,wd+8,4);std::memcpy(&weapon_unit,wd+12,4);
    if(avatar!=c.avatar || body!=c.body || weapon!=c.weapon || weapon_unit!=c.weapon_unit || (flags[14]&4)!=0)return false;
    for(unsigned i=0;i<6;++i)if(i!=4 && controller_bytes[i])return false;
    // Bit48 belongs to the native camera lifecycle. Normal accepted aim uses
    // agreeing character bits82/125 even while a forced kind6 keeps48 clear.
    // An inconsistent pair cannot claim shoulder presentation; no extra reads.
    p.native_aiming=(flags[6]&1)!=0;
    p.shoulder_aiming=(flags[10]&4)!=0 && (flags[15]&32)!=0;
    p.full_ads=controller_bytes[4]!=0;
    if(entering && (p.native_aiming || p.full_ads))return false;
    const uint64_t top=head==tail?ctx+0x1F00:ctx+0x200+((tail+31)%32)*0xE8;
    if(!read(top,request,sizeof request) || request[1]!=c.avatar)return false;
    if(entering) {
        if((request[0]&0xffff)!=4 || c.request!=ctx+0x200+tail*0xE8)return false;
        p.camera=camera;p.controller=controller;p.descriptor=descriptor;p.object=object;p.weapon_object=weapon_object;
        std::memcpy(p.descriptor_bytes,d,20);std::memcpy(p.weapon_bytes,wd,20);
        return true;
    }
    return top==c.request && (request[0]&0xffff)==6 && request[2]==c.weapon && request[3]==c.body
        && camera==p.camera && controller==p.controller && descriptor==p.descriptor && object==p.object
        && weapon_object==p.weapon_object && std::memcmp(d,p.descriptor_bytes,20)==0 && std::memcmp(wd,p.weapon_bytes,20)==0;
}

// This candidate supports the captured 63-node rig only. The camera is a sibling
// of node 5, while both arms and the weapon attachment descend from node 5.
static bool graph(Policy& p,bool capture) {
    uint64_t vtable=0,getter=0,links=0,hashes=0;uint32_t count=0;
    if(!pointer(p.object,vtable) || !pointer(vtable+0xE8,getter) || getter!=p.c.exe+GRAPH_GETTER
        || !bytes(getter,"488d4160c3") || !value(p.object+0x70,count) || count!=63
        || !pointer(p.object+0x98,links) || !pointer(p.object+0xA0,hashes))return false;
#if !defined(NADSE_FIXTURE)
    if(!executable(getter))return false;
#endif
    if(!capture && (vtable!=p.graph_vtable || links!=p.graph_links || hashes!=p.graph_hashes))return false;
    struct Row {uint32_t node,hash,link;};
    static constexpr Row rows[]={
        {0,0x4A182741,0},{1,0x7F30E61C,1},{2,0x32623EB2,0x10001},
        {3,0x975CEBBD,0x20001},{4,0xBCCF91E5,0x30001},{5,0x9B115563,0x40001},
        {7,0x6F3BD021,0x50001},{8,0x4FDD3337,0x70001},
        {10,0x03752C98,0x70001},{12,0x1CA2CD66,0xA0001},{13,0x5C0C68D3,0xC0001},
        {30,0x1620B2CE,0x70001},{32,0x31E34DAC,0x1E0001},{34,0x248004F5,0x200001},
        {50,0x60ED8C39,0x40001}};
    // Count63 proves these two complete arrays. Keep every selected-node
    // comparison live, but copy each array once instead of 30 scalar reads.
    uint32_t current_hashes[63],current_links[63];
    if(!read(hashes,current_hashes,sizeof current_hashes) || !read(links,current_links,sizeof current_links))return false;
    for(const auto& row:rows) {
        if(current_hashes[row.node]!=row.hash || current_links[row.node]!=row.link)return false;
    }
    if(capture) {p.graph_vtable=vtable;p.graph_links=links;p.graph_hashes=hashes;}
    return true;
}

#if defined(NADSE_FIXTURE)
static Setter fixture_targets[SLOT_COUNT]{};
static uint64_t fixture_now=0;
static uint64_t tick() {return fixture_now;}
#else
static uint64_t tick() {return GetTickCount64();}
#endif
static bool writable_slot(uint64_t slot,uint64_t exe) {
    if((slot&7)!=0)return false;
#if defined(NADSE_FIXTURE)
    if(fixture_slot_readonly)return false;
    (void)exe;
#endif
    MEMORY_BASIC_INFORMATION r{};
    if(VirtualQuery(reinterpret_cast<const void*>(slot),&r,sizeof r)!=sizeof r || r.State!=MEM_COMMIT
        || !writable_pe_protection(r.Protect) || slot+8>reinterpret_cast<uint64_t>(r.BaseAddress)+r.RegionSize)return false;
#if !defined(NADSE_FIXTURE)
    if(!pe_section_mapping(r) || reinterpret_cast<uint64_t>(r.AllocationBase)!=exe)return false;
#else
    if(r.Type!=MEM_PRIVATE)return false;
#endif
    return true;
}
static bool slot_read(uint64_t at,uint64_t& current) {
#if defined(NADSE_FIXTURE)
    if(fixture_slot_unreadable || at==fixture_unreadable_slot)return false;
#endif
    return value(at,current);
}
static bool cas(uint64_t slot,uint64_t expected,uint64_t desired,uint64_t& observed) {
#if defined(NADSE_FIXTURE)
    if(fixture_output_to_check) {
        uint64_t published=0;
        if(!value(reinterpret_cast<uint64_t>(fixture_output_to_check),published) || !published
            || published!=owned_generation || !reserved.load())fixture_generation_published=false;
    }
    if(++fixture_cas_calls==fixture_cas_fail_at)return false;
    if(fixture_fail_rollback && desired==reinterpret_cast<uint64_t>(originals[0].load()))return false;
    if(fixture_cas_calls==fixture_foreign_cas_at)InterlockedExchangePointer(
        reinterpret_cast<PVOID volatile*>(slot),reinterpret_cast<void*>(fixture_foreign_value));
#endif
    __try {
        observed=reinterpret_cast<uint64_t>(InterlockedCompareExchangePointer(
            reinterpret_cast<PVOID volatile*>(slot),reinterpret_cast<void*>(desired),reinterpret_cast<void*>(expected)));
        return true;
    } __except(EXCEPTION_EXECUTE_HANDLER) {return false;}
}
static bool contract(const NADSE_Config& c,Setter (&out)[SLOT_COUNT],uint64_t (&addresses)[SLOT_COUNT]) {
    if(!image(c.game,0,0) || !image(c.exe,0,0))return reject(IMAGE_MISMATCH);
    if(!bytes(c.game+CALLS[0],"41ff5138") || !bytes(c.game+CALLS[1],"41ff5148")
        || !bytes(c.game+RIG_CALL,"41ff5138") || !bytes(c.game+ROTATION_CALL,"41ff5140")
        || !bytes(c.game+OBSERVE_CALL,"41ffd0"))return reject(CODE_MISMATCH);
    uint64_t root=0,api=0;
    if(!pointer(c.game+0x2ec46e0,root) || !pointer(root+0x18,api))return reject(API_MISMATCH);
    for(unsigned i=0;i<SLOT_COUNT;++i) {
        addresses[i]=api+API_OFFSETS[i];
        if(!writable_slot(addresses[i],c.exe))return reject(SLOT_NOT_WRITABLE);
        uint64_t current=0;if(!slot_read(addresses[i],current))return reject(READ_FAILED);
        out[i]=reinterpret_cast<Setter>(current);
#if defined(NADSE_FIXTURE)
        if(out[i]!=fixture_targets[i])return reject(API_MISMATCH);
        if(!bytes(c.exe+WRAPPERS[i],PREFIX[i]))return reject(CODE_MISMATCH);
#else
        if(current!=c.exe+WRAPPERS[i])return reject(API_MISMATCH);
        if(!bytes(current,PREFIX[i]))return reject(CODE_MISMATCH);
#endif
        if(!executable(current))return reject(API_MISMATCH);
    }
    return true;
}
static uint64_t callback(unsigned which);
static bool dispatch_owned(const NADSE_Config& c) {
    uint64_t root=0,api=0;
    if(!pointer(c.game+0x2ec46e0,root) || !pointer(root+0x18,api))return false;
    for(unsigned i=0;i<SLOT_COUNT;++i) {
        uint64_t current=0;
        if(api+API_OFFSETS[i]!=slots[i] || !slot_read(slots[i],current) || current!=callback(i))return false;
    }
    return true;
}
// The native postpass visits every kind-6 ring entry. Its quaternion lives on
// the stack, so only a sole owned entry proves which request supplied it.
static bool sole_request(const Policy& p) {
    uint32_t head=0,tail=0;
    return value(p.c.context+0x1F8,head) && value(p.c.context+0x1FC,tail) && head<32 && tail<32
        && ((tail+32-head)%32)==1 && p.c.request==p.c.context+0x200+static_cast<uint64_t>(head)*0xE8;
}
static bool rotation_uncoupled(const Policy& p) {
    float coupling=1;
    return value(p.c.request+0x98,coupling) && coupling==0.0f;
}
template<class T> static T field(const uint8_t* block,unsigned offset) {
    T result{};std::memcpy(&result,block+offset,sizeof result);return result;
}
static bool address(uint64_t at) {return at>=65536 && at<0x800000000000ULL;}
// Cache the exact bounded probe prefix, so periodic validation does not repeat
// a registry scan. The native key multiplication intentionally wraps32 bits.
static bool depth_map(const uint8_t* header,uint32_t key,DepthProbe& out,uint32_t& index) {
    out.buckets=field<uint64_t>(header,0);out.cap=field<uint32_t>(header,8);
    const uint32_t empty=field<uint32_t>(header,12),mult=field<uint32_t>(header,16);
    if(!address(out.buckets) || !out.cap || out.cap>0x100000 || (out.cap&(out.cap-1)) || key==empty)return false;
    out.start=(key*mult)&(out.cap-1);out.count=0;index=UINT32_MAX;
    while(out.count<out.cap && out.count<64) {
        const uint32_t at=(out.start+out.count)&(out.cap-1);
        uint32_t n=out.cap-at;if(n>8)n=8;if(n>out.cap-out.count)n=out.cap-out.count;if(n>64-out.count)n=64-out.count;
        uint64_t rows[8]{};if(!read(out.buckets+static_cast<uint64_t>(at)*8,rows,n*8))return false;
        for(uint32_t i=0;i<n;++i) {
            const uint64_t row=rows[i];out.rows[out.count++]=row;
            const uint32_t entity=static_cast<uint32_t>(row);
            if(entity==key) {index=static_cast<uint32_t>(row>>32);return true;}
            if(entity==empty)return true;
        }
    }
    return false;
}
static bool depth_probe_valid(const DepthProbe& probe) {
    if(!probe.count || probe.count>64)return false;
    uint64_t rows[64]{};uint32_t first=probe.cap-probe.start;if(first>probe.count)first=probe.count;
    if(!read(probe.buckets+static_cast<uint64_t>(probe.start)*8,rows,first*8))return false;
    if(first<probe.count && !read(probe.buckets,rows+first,(probe.count-first)*8))return false;
    return std::memcmp(rows,probe.rows,probe.count*8)==0;
}
static bool depth_data_valid(const Policy& p,const DepthData& d) {
    uint64_t pool=0,world=0,settings=0,table=0;uint8_t bytes_[0xfc]{};float degrees=0;
    if(!pointer(p.c.game+0x2ec5140,pool) || pool!=d.pool || !pointer(p.c.game+0x2ec7478,world) || world!=d.world
        || !pointer(p.c.game+0x2ec4730,settings) || settings!=d.settings
        || !read(pool+0x30,bytes_,sizeof d.pool_bytes) || std::memcmp(bytes_,d.pool_bytes,sizeof d.pool_bytes)
        || !depth_probe_valid(d.primary) || !depth_probe_valid(d.overrides)
        || !read(d.parameters,bytes_,16) || std::memcmp(bytes_,d.parameter_bytes,16)
        || !read(d.data+0x74,bytes_,sizeof d.data_bytes) || std::memcmp(bytes_,d.data_bytes,sizeof d.data_bytes)
        || !value(settings+0xae4f8,degrees) || degrees!=d.degrees)return false;
    if(d.resource_row && (!pointer(world+0xf79580,table) || table!=d.resource_table
        || !read(d.resource_row,bytes_,16) || std::memcmp(bytes_,d.resource_bytes,16)))return false;
    return true;
}
static bool depth_data(const Policy& p,DepthData& d,uint32_t& selected) {
    if(!pointer(p.c.game+0x2ec5140,d.pool) || !pointer(p.c.game+0x2ec7478,d.world)
        || !pointer(p.c.game+0x2ec4730,d.settings) || !read(d.pool+0x30,d.pool_bytes,sizeof d.pool_bytes))return false;
    uint32_t wi=UINT32_MAX,di=UINT32_MAX;
    if(!depth_map(d.pool_bytes,p.c.weapon,d.primary,wi) || wi>=4096
        || !depth_map(d.pool_bytes+0x40,p.c.weapon,d.overrides,di))return false;
    const uint64_t descriptors=field<uint64_t>(d.pool_bytes,0x18);
    uint64_t descriptor=0;if(!address(descriptors) || !pointer(descriptors+static_cast<uint64_t>(wi)*8,descriptor)
        || descriptor!=p.c.weapon_descriptor)return false;
    if(di!=UINT32_MAX) {
        const uint64_t data=field<uint64_t>(d.pool_bytes,0x80);
        if(!address(data) || di>=4096)return false;
        d.data=data+static_cast<uint64_t>(di)*0x4F8;
    } else {
        uint64_t resource=0;std::memcpy(&resource,p.weapon_bytes,8);
        if(!resource || !pointer(d.world+0xf79580,d.resource_table))return false;
        const uint32_t bucket=static_cast<uint32_t>(resource%792);
        for(uint32_t n=0;n<792;) {
            const uint32_t at=(bucket+n)%792;uint32_t count=792-at;if(count>16)count=16;if(count>792-n)count=792-n;
            uint8_t rows[256]{};if(!read(d.resource_table+static_cast<uint64_t>(at)*16,rows,count*16))return false;
            for(uint32_t i=0;i<count;++i,++n) {
                const uint64_t key=field<uint64_t>(rows,i*16);if(!key)return false;
                if(key==resource) {
                    di=field<uint32_t>(rows,i*16+8);if(di>=792)return false;
                    d.resource_row=d.resource_table+static_cast<uint64_t>(at+i)*16;
                    std::memcpy(d.resource_bytes,rows+i*16,16);break;
                }
            }
            if(d.resource_row)break;
        }
        if(!d.resource_row)return false;
        d.data=d.resource_table+0x3180+static_cast<uint64_t>(di)*0x4F8;
    }
    const uint64_t parameters=field<uint64_t>(d.pool_bytes,0x28),packed=field<uint64_t>(d.pool_bytes,0x30);
    if(!address(parameters) || !address(packed))return false;
    d.parameters=parameters+static_cast<uint64_t>(wi)*0x3F0+0x350;d.packed=packed+static_cast<uint64_t>(wi)*12+4;
    uint32_t bits=0;
    if(!read(d.parameters,d.parameter_bytes,16) || !value(d.packed,bits)
        || !read(d.data+0x74,d.data_bytes,sizeof d.data_bytes) || !value(d.settings+0xae4f8,d.degrees))return false;
    unsigned matches=0;for(unsigned i=0;i<4;++i)if(field<uint32_t>(d.parameter_bytes,i*4)==1)++matches;
    if(matches!=1)return false;selected=(bits>>4)&3;if(selected>2)return false;
    for(unsigned i=0;i<3;++i) {
        d.zoom[i]=field<float>(d.data_bytes,i*4);d.coefficient[i]=field<float>(d.data_bytes,0xE8+i*4);
        if(!std::isfinite(d.zoom[i]) || d.zoom[i]<.1f || d.zoom[i]>100
            || !std::isfinite(d.coefficient[i]) || d.coefficient[i]<.0001f || d.coefficient[i]>100)return false;
    }
    d.near_term[0]=field<float>(d.data_bytes,0xF4);d.near_term[1]=field<float>(d.data_bytes,0xF8);
    if(!std::isfinite(d.degrees) || d.degrees<10 || d.degrees>170
        || !std::isfinite(d.near_term[0]) || !std::isfinite(d.near_term[1]) || std::fabs(d.near_term[0])>1 || std::fabs(d.near_term[1])>1)return false;
    return depth_data_valid(p,d);
}
static bool depth_code(const NADSE_Config& c) {
    // Current-build weapon overrides and resource rows use 0x4F8 records (0x4D8 on 26568081).
    // Pin the owning getters as well as the evaluator frame we consume.
    return bytes(c.game+0x5373c2,"4869c0f8040000490383b00000004883c428c3")
        && bytes(c.game+0x536e2f,"4c8b908095f70048b815a8f52b056afd4a48f7e1")
        && bytes(c.game+0x536e53,"69c018030000442bc0")
        && bytes(c.game+0x536ea1,"4869c1f80400004805803100004903c2c3")
        && bytes(c.game+0x129c1f1,"f30f10442448f30f101501621501")
        && bytes(c.game+0x129c217,"f30f5c4424640f54c2f30f5ec1")
        && bytes(c.game+0x129c8d1,"f3450f58fb")
        && bytes(c.game+0x129c983,"f30f59faf3410f59cff3")
        && bytes(c.game+0x129ca44,"f3410f11774cf3450f114750");
}
static bool depth_reference(const DepthData& d,uint32_t selected,float distance,float& reference) {
    constexpr float rad=.01745329238474369f;
    // Authored zoom arrays are not ordered: the captured 3.5/2.5/1 optic
    // puts its widest lens last. Keep that lens as the presentation reference.
    unsigned widest=0;for(unsigned i=1;i<3;++i)if(d.zoom[i]<d.zoom[widest])widest=i;
    const float angle=((d.degrees/d.zoom[selected])*rad)*.5f,base=((d.degrees/d.zoom[widest])*rad)*.5f;
    if(angle<.0001f || angle>1.48f || base<.0001f || base>1.48f || !std::isfinite(distance) || std::fabs(distance)>4)return false;
    if(selected==widest) {reference=distance;return true;}
    const float denominator=std::tan(base)*d.coefficient[widest],current=std::tan(angle)*d.coefficient[selected];
    const float u=(d.degrees-45.0f)/45.0f,base_term=(1-u)*d.near_term[0]+u*d.near_term[1];
    reference=base_term+(distance-base_term)*(current/denominator);
    return std::isfinite(reference) && std::fabs(reference)<=4;
}
// The exact native caller owns these stack locals. Reading its target/current
// lens avoids replicating camera-profile/stance logic or modifying a request.
// Only the existing exact caller/node/source gates authorize this observer.
static float depth_pass(DepthState& state,uint32_t reason) {
    state.observed.supported=0;state.observed.reason=reason;state.observed.correction=0;
    if(reason==1)++state.observed.ads_bypassed;else ++state.observed.unsupported;
    return 0;
}
static float depth_delta(Policy& p,const DepthObservation& observation,uint64_t native_stack,uint64_t now) {
#if defined(NADSE_FIXTURE)
    native_stack=fixture_depth_frame;
#endif
    if(!native_stack)return 0;
    DepthState& s=p.depth;
    // The selection policy supplies the authored zoom reference to native
    // lens/depth calculations. Applying the old selected-distance inverse as
    // well would interpret that reference as a magnified distance twice.
    if(p.zoom_policy_active) {
        s.observed.supported=0;s.observed.reason=10;s.observed.correction=0;
        return 0;
    }
    if(p.full_ads)return depth_pass(s,1);
    if(!observation.ready || observation.native_stack!=native_stack || observation.request!=p.c.request
        || observation.generation!=active_generation.load(std::memory_order_relaxed)
        || observation.thread!=GetCurrentThreadId())return depth_pass(s,3);
    if(!s.checked) {s.checked=true;s.code_ok=depth_code(p.c);}
    if(!s.code_ok)return depth_pass(s,2);
    uint8_t request[0x24]{};const uint8_t* frame=observation.frame;
    if(!read(p.c.request+0x80,request,sizeof request)
        || std::memcmp(request,observation.request_state,8)
        || std::memcmp(request+0xC,observation.request_state+0xC,sizeof request-0xC))return depth_pass(s,3);
    const float current=field<float>(request,0x10),previous=field<float>(request,0x1C),prior=field<float>(request,0x20);
    const float target=field<float>(frame,0x04),lens=field<float>(frame,0x20),mix=field<float>(request,8);
    if(request[0xD]>1 || request[0xF]!=0 || frame[0]!=0 || frame[1]>1 || field<float>(request,0x18)!=0)return depth_pass(s,4);
    if(field<uint32_t>(request,4)!=field<uint32_t>(frame,0x20)
        || !std::isfinite(target) || target<.0002f || target>2.96f || !std::isfinite(lens) || lens<.0002f || lens>2.96f
        || !std::isfinite(prior) || prior<0 || prior>2.96f || !std::isfinite(current) || !std::isfinite(previous)
        || std::fabs(current)>4 || std::fabs(previous)>4 || (request[0xD] && (!std::isfinite(mix) || mix<0 || mix>1)))return depth_pass(s,5);
    const float span=std::fabs(target-prior);
    float t=span>1.1920928955078125e-7f?std::fabs(target-lens)/span:0;
    if(t>1)t=1;
    const uint32_t signature[4]={field<uint32_t>(request,0x10),field<uint32_t>(request,0x1C),
        field<uint32_t>(request,0x20),0};
    const bool changed=!s.signature_set || std::memcmp(signature,s.signature,sizeof signature)!=0;
    if(changed || (!s.valid && now>=s.retry_at)) {
        const bool old_valid=s.valid;const float old_current=s.current,old_previous=s.previous;
        const float old_reference=s.current_reference,old_previous_reference=s.previous_reference;
        const bool old_previous_known=s.previous_known;
        s.signature_set=true;std::memcpy(s.signature,signature,sizeof signature);s.valid=false;s.previous_known=false;
        s.current=current;s.previous=previous;s.retry_at=now+500;
        DepthData data{};uint32_t selected=0;++s.refreshes;
        if(!depth_data(p,data,selected) || !depth_reference(data,selected,current,s.current_reference))return depth_pass(s,6);
#if defined(NADSE_FIXTURE)
        if(fixture_depth_mutation)std::memcpy(reinterpret_cast<void*>(fixture_depth_mutation),&fixture_depth_mutation_byte,1);
#endif
        s.observed.zoom_index=selected;s.observed.zoom=data.zoom[selected];
        if(old_valid && previous==old_current) {s.previous_reference=old_reference;s.previous_known=true;}
        else if(old_valid && old_previous_known && previous==old_previous) {s.previous_reference=old_previous_reference;s.previous_known=true;}
        else if(previous==0) {s.previous_reference=0;s.previous_known=true;}
        // A missing previous event cannot be reconstructed from prior lens:
        // it may be an intermediate lens or belong to another definition.
        s.data=data;s.next_check=now+500;s.valid=true;
    } else if(s.valid && now>=s.next_check) {
        ++s.checks;s.next_check=now+500;
        if(!depth_data_valid(p,s.data)) {
            // A different definition is not the provenance of an unchanged
            // native distance. Stay passive until a new native event publishes
            // fresh distances; do not reinterpret an old result with new data.
            s.valid=false;s.retry_at=UINT64_MAX;return depth_pass(s,9);
        }
    }
    if(!s.valid)return depth_pass(s,6);
    if(t!=0 && !s.previous_known)return depth_pass(s,7);
    const float native=(1-t)*current+t*previous;
    const float reference=(1-t)*s.current_reference+(t==0?0:t*s.previous_reference);
    const float gain=request[0xD]?mix:1;
    const float delta=(reference-native)*gain;
    if(!std::isfinite(delta) || std::fabs(delta)>1)return depth_pass(s,8);
    s.observed.supported=1;s.observed.reason=0;s.observed.native_distance=native;
    s.observed.reference_distance=reference;s.observed.correction=delta;
    s.observed.target_fov=target;s.observed.current_fov=lens;s.observed.gain=gain;
    return delta;
}
// Optional native input policy. The only engine datum it changes is DWORD80
// of the exact owned camera6 request. All backing records remain pinned.
enum InputReason:uint32_t {INPUT_READY=0,INPUT_DISABLED=1,INPUT_CODE_UNAVAILABLE=2,
    INPUT_SDK_UNAVAILABLE=3,INPUT_OWNER=4,INPUT_SAMPLE=5,INPUT_MATH=6,INPUT_POOL=7,
    INPUT_FOREIGN=8,INPUT_REENTRY=9,INPUT_PENDING=10,INPUT_SOURCE_CHANGED=11,INPUT_ADS=12};
struct InputClone {
    uint64_t game=0,address=0;uint32_t original=0,index=0;
    uint8_t source[144]{};bool used=false,busy=false,quarantined=false;
};
static constexpr unsigned INPUT_CLONES=32;
static InputClone input_clones[INPUT_CLONES];
struct InputPending {
    bool ready=false,published=false,poisoned=false,interrupted=false,input_dependent=false;
    uint64_t generation=0,native_stack=0,request=0,camera=0;
    uint32_t thread=0,header[4]{},original=0,index=0,clone=0;
    NADSE_Config c{};float expected_history[3]{};
};
struct InputState {
    bool requested=false,code_ok=false,failed_closed=false;uint64_t retry_at=0;
    NADSE_InputStats stats{};InputPending pending{};
};
static InputState input_state;
#if defined(NADSE_FIXTURE)
static ZoomGainMath::ExpFn fixture_input_exp=nullptr;
static bool fixture_input_fail_read=false;
static uint32_t fixture_input_fault_after_query=0;
#endif
struct InputPin {uint32_t offset,length;uint64_t fnv;bool exe;const uint16_t* mask;uint16_t masked;};
// Whole evaluator plus both outer preset consumers close the synthetic-index
// domain. The second FOV copy cannot interpret the changed gain fields.
// 8.0.1: game pins are masked byte proofs, not exact hashes. Each hashes its bytes with every call/jump rel32 and
// RIP disp32 read as zero (INPUT_MASK_n, generated by builds/27243501/maps/gadget-kit/masked_pins.py), so the
// same instructions pass in any build and a relocation alone never fails the pin. exe pins stay exact (exe .text
// did not change).
static constexpr uint16_t INPUT_MASK_0[]={43,44,45,46,73,74,75,76,90,91,92,93,178,179,180,181,193,194,195,196,252,253,254,255,337,338,339,340,345,346,347,348,358,359,360,361,365,366,367,368,381,382,383,384,394,395,396,397,403,404,405,406,518,519,520,521,525,526,527,528,570,571,572,573,643,644,645,646,691,692,693,694,721,722,723,724,742,743,744,745,754,755,756,757,763,764,765,766,771,772,773,774,780,781,782,783,788,789,790,791,802,803,804,805,827,828,829,830,841,842,843,844,863,864,865,866,873,874,875,876,883,884,885,886,893,894,895,896,903,904,905,906,913,914,915,916,923,924,925,926,931,932,933,934,949,950,951,952,960,961,962,963,1092,1093,1094,1095,1100,1101,1102,1103,1108,1109,1110,1111,1142,1143,1144,1145,1318,1319,1320,1321,1343,1344,1345,1346,1446,1447,1448,1449,1467,1468,1469,1470,1723,1724,1725,1726,1795,1796,1797,1798,1832,1833,1834,1835,1839,1840,1841,1842,1860,1861,1862,1863,1871,1872,1873,1874,1912,1913,1914,1915,1919,1920,1921,1922,1928,1929,1930,1931,1967,1968,1969,1970,1974,1975,1976,1977,2036,2037,2038,2039,2102,2103,2104,2105,2154,2155,2156,2157,2242,2243,2244,2245,2272,2273,2274,2275,2437,2438,2439,2440,2463,2464,2465,2466,2475,2476,2477,2478,2482,2483,2484,2485,2490,2491,2492,2493,2531,2532,2533,2534,2552,2553,2554,2555,2559,2560,2561,2562,2571,2572,2573,2574,2588,2589,2590,2591,2597,2598,2599,2600,2605,2606,2607,2608,2621,2622,2623,2624,2644,2645,2646,2647,2667,2668,2669,2670,2681,2682,2683,2684,2711,2712,2713,2714,2730,2731,2732,2733,2741,2742,2743,2744,2759,2760,2761,2762,2790,2791,2792,2793,2797,2798,2799,2800,2808,2809,2810,2811,2826,2827,2828,2829,2851,2852,2853,2854,2858,2859,2860,2861,2869,2870,2871,2872,2887,2888,2889,2890,2897,2898,2899,2900,2920,2921,2922,2923,2927,2928,2929,2930,2965,2966,2967,2968,2985,2986,2987,2988,3286,3287,3288,3289,3297,3298,3299,3300,3313,3314,3315,3316,3320,3321,3322,3323,3334,3335,3336,3337,3343,3344,3345,3346,3351,3352,3353,3354,3368,3369,3370,3371,3379,3380,3381,3382,3405,3406,3407,3408,3422,3423,3424,3425,3443,3444,3445,3446,3452,3453,3454,3455,3464,3465,3466,3467,3496,3497,3498,3499,3541,3542,3543,3544,3554,3555,3556,3557,3563,3564,3565,3566,3597,3598,3599,3600,3642,3643,3644,3645,3674,3675,3676,3677,3710,3711,3712,3713,3741,3742,3743,3744,3775,3776,3777,3778,3847,3848,3849,3850,3889,3890,3891,3892,3935,3936,3937,3938,3953,3954,3955,3956,3993,3994,3995,3996,4026,4027,4028,4029,4081,4082,4083,4084,4099,4100,4101,4102,4139,4140,4141,4142,4172,4173,4174,4175,4251,4252,4253,4254,4273,4274,4275,4276,4365,4366,4367,4368,4402,4403,4404,4405,4442,4443,4444,4445,4475,4476,4477,4478,4496,4497,4498,4499,4530,4531,4532,4533,4565,4566,4567,4568,4593,4594,4595,4596,4647,4648,4649,4650,4678,4679,4680,4681,4716,4717,4718,4719,4743,4744,4745,4746,4802,4803,4804,4805,4840,4841,4842,4843,4847,4848,4849,4850,4861,4862,4863,4864,4875,4876,4877,4878,5158,5159,5160,5161,5230,5231,5232,5233,5238,5239,5240,5241,5245,5246,5247,5248,5276,5277,5278,5279,5306,5307,5308,5309,5601,5602,5603,5604,5865,5866,5867,5868,5898,5899,5900,5901,5937,5938,5939,5940,5945,5946,5947,5948,5963,5964,5965,5966,6016,6017,6018,6019,6035,6036,6037,6038,6048,6049,6050,6051,6113,6114,6115,6116,6141,6142,6143,6144,6149,6150,6151,6152,6168,6169,6170,6171,6201,6202,6203,6204,6217,6218,6219,6220,6299,6300,6301,6302,6320,6321,6322,6323,6340,6341,6342,6343,6400,6401,6402,6403,6408,6409,6410,6411,6448,6449,6450,6451,6736,6737,6738,6739,6787,6788,6789,6790,7011,7012,7013,7014,7266,7267,7268,7269,7350,7351,7352,7353,7440,7441,7442,7443,7738,7739,7740,7741,7746,7747,7748,7749,7807,7808,7809,7810,7820,7821,7822,7823,7863,7864,7865,7866,7925,7926,7927,7928,7965,7966,7967,7968,8039,8040,8041,8042,8310,8311,8312,8313,8330,8331,8332,8333,8438,8439,8440,8441,8470,8471,8472,8473,8477,8478,8479,8480,8496,8497,8498,8499,8563,8564,8565,8566,8592,8593,8594,8595,8625,8626,8627,8628,8763,8764,8765,8766,9203,9204,9205,9206,9235,9236,9237,9238,9381,9382,9383,9384,9404,9405,9406,9407,9437,9438,9439,9440,9501,9502,9503,9504,9512,9513,9514,9515,9712,9713,9714,9715};
static constexpr uint16_t INPUT_MASK_1[]={};
static constexpr uint16_t INPUT_MASK_2[]={56,57,58,59,121,122,123,124,134,135,136,137,216,217,218,219,224,225,226,227,273,274,275,276,292,293,294,295,300,301,302,303,314,315,316,317,349,350,351,352,627,628,629,630,637,638,639,640,659,660,661,662,818,819,820,821,826,827,828,829,867,868,869,870,897,898,899,900,913,914,915,916,1043,1044,1045,1046,1053,1054,1055,1056,1061,1062,1063,1064,1071,1072,1073,1074,1133,1134,1135,1136,1352,1353,1354,1355,1454,1455,1456,1457,1536,1537,1538,1539,1547,1548,1549,1550,1555,1556,1557,1558,1572,1573,1574,1575,1644,1645,1646,1647};
static constexpr uint16_t INPUT_MASK_3[]={21,22,23,24,27,28,29,30,33,34,35,36,40,41,42,43,56,57,58,59,65,66,67,68,83,84,85,86,89,90,91,92,94,95,96,97,124,125,126,127,130,131,132,133,138,139,140,141,162,163,164,165,182,183,184,185,198,199,200,201,210,211,212,213,226,227,228,229,238,239,240,241,262,263,264,265,287,288,289,290,294,295,296,297,301,302,303,304,358,359,360,361,390,391,392,393,408,409,410,411,414,415,416,417,421,422,423,424,427,428,429,430,434,435,436,437,444,445,446,447,466,467,468,469,471,472,473,474,476,477,478,479,484,485,486,487,494,495,496,497,519,520,521,522,524,525,526,527,552,553,554,555,560,561,562,563,612,613,614,615,621,622,623,624,640,641,642,643,646,647,648,649,651,652,653,654,669,670,671,672,675,676,677,678,683,684,685,686,702,703,704,705,710,711,712,713,734,735,736,737,743,744,745,746,752,753,754,755,761,762,763,764,770,771,772,773,792,793,794,795,799,800,801,802,806,807,808,809,854,855,856,857,886,887,888,889,914,915,916,917,919,920,921,922,932,933,934,935,940,941,942,943,967,968,969,970,972,973,974,975};
static constexpr uint16_t INPUT_MASK_4[]={77,78,79,80,273,274,275,276,566,567,568,569,615,616,617,618,627,628,629,630,653,654,655,656,696,697,698,699,712,713,714,715,729,730,731,732,737,738,739,740,781,782,783,784,798,799,800,801,807,808,809,810,831,832,833,834,1247,1248,1249,1250};
static constexpr uint16_t INPUT_MASK_5[]={14,15,16,17,59,60,61,62,83,84,85,86,91,92,93,94,112,113,114,115,171,172,173,174,192,193,194,195,221,222,223,224,288,289,290,291,309,310,311,312,338,339,340,341};
static constexpr uint16_t INPUT_MASK_6[]={145,146,147,148,186,187,188,189,223,224,225,226,231,232,233,234,247,248,249,250,308,309,310,311,317,318,319,320,333,334,335,336,342,343,344,345,351,352,353,354,360,361,362,363,369,370,371,372,414,415,416,417,436,437,438,439,463,464,465,466,494,495,496,497,507,508,509,510,594,595,596,597,602,603,604,605,634,635,636,637,728,729,730,731,756,757,758,759,847,848,849,850,852,853,854,855,940,941,942,943,999,1000,1001,1002,1052,1053,1054,1055,1107,1108,1109,1110,1162,1163,1164,1165,1179,1180,1181,1182,1244,1245,1246,1247,1285,1286,1287,1288,1399,1400,1401,1402,1447,1448,1449,1450,1454,1455};
static constexpr uint16_t INPUT_MASK_7[]={13,14,15,16,41,42,43,44,49,50,51,52,66,67,68,69,72,73,74,75,78,79,80,81,85,86,87,88};
static constexpr uint16_t INPUT_MASK_8[]={7,8,9,10,27,28,29,30,203,204,205,206};
static constexpr uint16_t INPUT_MASK_9[]={23,24,25,26,100,101,102,103,154,155,156,157,182,183,184,185,218,219,220,221,233,234,235,236,247,248,249,250,256,257,258,259,265,266,267,268,273,274,275,276,301,302,303,304,334,335,336,337,386,387,388,389,394,395,396,397,410,411,412,413,503,504,505,506,510,511,512,513,549,550,551,552,564,565,566,567,643,644,645,646,651,652,653,654,698,699,700,701,706,707,708,709,732,733,734,735,778,779,780,781,785,786,787,788,807,808,809,810,817,818,819,820,823,824,825,826,830,831,832,833,863,864,865,866,912,913,914,915,931,932,933,934,943,944,945,946,951,952,953,954,964,965,966,967,988,989,990,991,1006,1007,1008,1009,1013,1014,1015,1016,1020,1021,1022,1023,1031,1032,1033,1034,1063,1064,1065,1066,1070,1071,1072,1073,1077,1078,1079,1080,1088,1089,1090,1091,1120,1121,1122,1123,1135,1136,1137,1138,1229,1230,1231,1232,1257,1258,1259,1260,1362,1363,1364,1365,1388,1389,1390,1391,1432,1433,1434,1435,1457,1458,1459,1460,1471,1472,1473,1474,1483,1484,1485,1486,1490,1491,1492,1493,1516,1517,1518,1519,1547,1548,1549,1550,1575,1576,1577,1578,1606,1607,1608,1609,1641,1642,1643,1644,1648,1649,1650,1651,1716,1717,1718,1719,1724,1725,1726,1727,1742,1743,1744,1745,1782,1783,1784,1785,1810,1811,1812,1813,1843,1844,1845,1846,1900,1901,1902,1903,1927,1928,1929,1930,1964,1965,1966,1967,2003,2004,2005,2006,2013,2014,2015,2016,2023,2024,2025,2026,2052,2053,2054,2055,2097,2098,2099,2100,2104,2105,2106,2107,2131,2132,2133,2134,2145,2146,2147,2148,2153,2154,2155,2156,2160,2161,2162,2163,2184,2185,2186,2187,2227,2228,2229,2230,2235,2236,2237,2238,2246,2247,2248,2249,2344,2345,2346,2347,2356,2357,2358,2359,2363,2364,2365,2366,2391,2392,2393,2394,2429,2430,2431,2432,2468,2469,2470,2471,2512,2513,2514,2515,2519,2520,2521,2522,2545,2546,2547,2548,2612,2613,2614,2615,2824,2825,2826,2827,2831,2832,2833,2834,2864,2865,2866,2867,2898,2899,2900,2901,2973,2974,2975,2976};
static constexpr uint16_t INPUT_MASK_10[]={24,25,26,27,77,78,79,80,84,85,86,87,92,93,94,95,130,131,132,133,137,138,139,140,171,172,173,174,177,178,179,180,202,203,204,205,237,238,239,240,301,302,303,304,309,310,311,312,327,328,329,330,420,421,422,423,427,428,429,430,459,460,461,462,489,490,491,492,494,495,496,497,534,535,536,537,551,552,553,554,559,560,561,562,575,576,577,578,605,606,607,608,612,613,614,615,618,619,620,621,651,652,653,654,703,704,705,706,711,712,713,714,724,725,726,727,748,749,750,751,764,765,766,767,775,776,777,778,963,964,965,966,969,970,971,972,976,977,978,979,1003,1004,1005,1006,1069,1070,1071,1072,1123,1124,1125,1126,1131,1132,1133,1134,1160,1161,1162,1163,1167,1168,1169,1170,1174,1175,1176,1177,1188,1189,1190,1191,1194,1195,1196,1197,1227,1228,1229,1230,1279,1280,1281,1282,1287,1288,1289,1290,1297,1298,1299,1300,1305,1306,1307,1308,1318,1319,1320,1321,1346,1347,1348,1349,1377,1378,1379,1380,1408,1409,1410,1411,1439,1440,1441,1442,1579,1580,1581,1582,1586,1587,1588,1589,1618,1619,1620,1621,1625,1626,1627,1628,1684,1685,1686,1687,1692,1693,1694,1695,1728,1729,1730,1731,1795,1796,1797,1798,1803,1804,1805,1806,1828,1829,1830,1831,1859,1860,1861,1862,1868,1869,1870,1871,1877,1878,1879,1880,1938,1939,1940,1941,1946,1947,1948,1949,1960,1961,1962,1963,2008,2009,2010,2011,2081,2082,2083,2084,2110,2111,2112,2113,2129,2130,2131,2132,2140,2141,2142,2143,2153,2154,2155,2156,2171,2172,2173,2174,2188,2189,2190,2191,2197,2198,2199,2200,2236,2237,2238,2239,2244,2245,2246,2247,2260,2261,2262,2263,2292,2293,2294,2295,2307,2308,2309,2310,2315,2316,2317,2318,2362,2363,2364,2365,2371,2372,2373,2374,2378,2379,2380,2381,2405,2406,2407,2408,2450,2451,2452,2453,2458,2459,2460,2461,2470,2471,2472,2473,2478,2479,2480,2481,2488,2489,2490,2491,2496,2497,2498,2499,2507,2508,2509,2510,2561,2562,2563,2564,2590,2591,2592,2593,2604,2605,2606,2607,2615,2616,2617,2618,2635,2636,2637,2638,2642,2643,2644,2645,2675,2676,2677,2678,2738,2739,2740,2741,2753,2754,2755,2756,2758,2759,2760,2761,2766,2767,2768,2769,2777,2778,2779,2780,2784,2785,2786,2787,2789,2790,2791,2792,2797,2798,2799,2800,2808,2809,2810,2811,2815,2816,2817,2818,2889,2890,2891,2892,2929,2930,2931,2932,2936,2937,2938,2939,2957,2958,2959,2960,2979,2980,2981,2982,2988,2989,2990,2991,2995,2996,2997,2998,3060,3061,3062,3063,3068,3069,3070,3071,3101,3102,3103,3104,3108,3109,3110,3111,3187,3188,3189,3190,3195,3196,3197,3198,3220,3221,3222,3223,3268,3269,3270,3271,3331,3332,3333,3334,3339,3340,3341,3342,3389,3390,3391,3392,3396,3397,3398,3399,3417,3418,3419,3420,3424,3425,3426,3427,3457,3458,3459,3460,3465,3466,3467,3468,3474,3475,3476,3477,3482,3483,3484,3485,3489,3490,3491,3492,3652,3653,3654,3655,3661,3662,3663,3664,3840,3841,3842,3843,4030,4031,4032,4033,4045,4046,4047,4048,4055,4056,4057,4058,4063,4064,4065,4066,4073,4074,4075,4076,4081,4082,4083,4084,4091,4092,4093,4094,4099,4100,4101,4102,4107,4108,4109,4110,4116,4117,4118,4119,4169,4170,4171,4172,4185,4186,4187,4188,4441,4442,4443,4444,4817,4818,4819,4820,4825,4826,4827,4828,4889,4890,4891,4892,4899,4900,4901,4902,4938,4939,4940,4941,4982,4983,4984,4985,5015,5016,5017,5018,5025,5026,5027,5028,5132,5133,5134,5135,5143,5144,5145,5146,5251,5252,5253,5254,5312,5313,5314,5315,5390,5391,5392,5393,5542,5543,5544,5545,5549,5550,5551,5552,5558,5559,5560,5561,5585,5586,5587,5588,5630,5631,5632,5633,5638,5639,5640,5641,5649,5650,5651,5652,5663,5664,5665,5666,5711,5712,5713,5714,5721,5722,5723,5724,5729,5730,5731,5732,5736,5737,5738,5739,5765,5766,5767,5768,5775,5776,5777,5778,5782,5783,5784,5785,5818,5819,5820,5821,5885,5886,5887,5888,5897,5898,5899,5900,5938,5939,5940,5941,5950,5951,5952,5953,5980,5981,5982,5983,5991,5992,5993,5994,6193,6194,6195,6196,6206,6207,6208,6209,6213,6214,6215,6216,6220,6221,6222,6223,6240,6241,6242,6243,6247,6248,6249,6250,6261,6262,6263,6264,6270,6271,6272,6273,6278,6279,6280,6281,6287,6288,6289,6290,6303,6304,6305,6306,6338,6339,6340,6341,6350,6351,6352,6353,6362,6363,6364,6365,6376,6377,6378,6379,6385,6386,6387,6388,6393,6394,6395,6396,6402,6403,6404,6405,6418,6419,6420,6421,6453,6454,6455,6456,6460,6461,6462,6463,6489,6490,6491,6492,6497,6498,6499,6500,6504,6505,6506,6507,6545,6546,6547,6548,6607,6608,6609,6610,6619,6620,6621,6622,6660,6661,6662,6663,6672,6673,6674,6675,6702,6703,6704,6705,6713,6714,6715,6716,6924,6925,6926,6927,6929,6930,6931,6932,6948,6949,6950,6951,6980,6981,6982,6983,7093,7094,7095,7096,7122,7123,7124,7125,7157,7158,7159,7160,7227,7228,7229,7230,7485,7486,7487,7488,7496,7497,7498,7499,7516,7517,7518,7519};
static constexpr InputPin INPUT_PINS[]={
    {0x129b160,9716,0x826cd276151c9b8bULL,false,INPUT_MASK_0,828},
    {0x129d754,32,0x03a7efa6e23f97f4ULL,false,INPUT_MASK_1,0},
    {0x1297740,1724,0x36c85c8ae520c7acULL,false,INPUT_MASK_2,120},
    {0x2150ba0,1013,0xda4011a10cfd8c3cULL,false,INPUT_MASK_3,260},
    {0x128bc90,1328,0x1d470fc30968ed03ULL,false,INPUT_MASK_4,60},
    {0x128c1c0,416,0x8e54d7446c087e66ULL,false,INPUT_MASK_5,44},
    {0x128e4a0,1456,0x22e56b19d85d8723ULL,false,INPUT_MASK_6,138},
    {0x12a2680,292,0xd422fa5a0bc045b7ULL,false,INPUT_MASK_7,28},
    {0xf2b870,220,0x86bf9556e980582cULL,false,INPUT_MASK_8,12},
    {0x1292ad0,2992,0x5942cb44703d7d4eULL,false,INPUT_MASK_9,400},
    {0x1293680,7536,0xb801ea50e3543b51ULL,false,INPUT_MASK_10,928},
    {0x1f2ed0,51,0x4459a69fa3139a76ULL,true,nullptr,0},
    {0x1f2f10,76,0xd48266df5c6327acULL,true,nullptr,0},
    {0x1f2f60,47,0xc366e8f5e36a2dbbULL,true,nullptr,0},
    {0x1f2100,51,0xd164b9deb0f1e9e8ULL,true,nullptr,0},
    {0x28d540,5,0x86a7f411c046a30cULL,true,nullptr,0}};
static bool input_code(const NADSE_Config& c) {
    for(const auto& pin:INPUT_PINS) {
        uint64_t hash=0xcbf29ce484222325ULL;uint32_t done=0,masked=0;
        while(done<pin.length) {
            uint8_t block[512];uint32_t length=pin.length-done;if(length>sizeof block)length=sizeof block;
            if(!read((pin.exe?c.exe:c.game)+pin.offset+done,block,length))return false;
            for(uint32_t i=0;i<length;++i) {
                uint8_t byte=block[i];
                if(masked<pin.masked && pin.mask[masked]==done+i){byte=0;++masked;}
                hash=(hash^byte)*0x100000001b3ULL;
            }
            done+=length;
        }
        if(hash!=pin.fnv)return false;
    }
    const struct {uint32_t offset,bits;} constants[]={
        {0x23ecfd4,0x3f800000},{0x23ee324,0xbf800000},{0x23ed9f0,0x42652ee0},
        {0x23ee358,0xbfc90fdb},{0x23ed1b4,0x3fc90fdb},{0x23ee540,0xc2960000}};
    for(const auto& row:constants){uint32_t bits=0;if(!value(c.game+row.offset,bits)||bits!=row.bits)return false;}
    uint64_t one=0;return value(c.game+0x23ed330,one)&&one==0x3ff0000000000000ULL;
}
static void input_check_code() {
    if(!input_mode || input_state.failed_closed || input_state.code_ok || tick()<input_state.retry_at)return;
    input_state.retry_at=tick()+250;
    input_state.code_ok=input_code(policy.c);
    input_state.stats.active=input_state.code_ok?1:0;
    input_state.stats.reason=input_state.code_ok?INPUT_READY:INPUT_CODE_UNAVAILABLE;
}
static bool input_sdk(const NADSE_Config& c,Getter& original,uint64_t& slot) {
    uint64_t root=0,api=0,current=0;
    if(!pointer(c.game+0x2ec46e0,root)||!pointer(root+0x18,api))return false;
    slot=api+0x90;
    if(!writable_slot(slot,c.exe)||!slot_read(slot,current))return false;
#if defined(NADSE_FIXTURE)
    if(current!=reinterpret_cast<uint64_t>(fixture_targets[3]))return false;
#else
    if(current!=c.exe+0x1f2f60)return false;
#endif
    // The native callsite is covered by the lazy whole-evaluator fingerprint.
    // Reading it here would prevent automatic activation on a cold code page.
    if(!bytes(c.exe+0x1f2f60,"40534883ec204863dae8e2d6eaff488bc84c8b0041ff90e8000000488bcb48c1e10648034828488bc14883c4205bc3"))return false;
    original=reinterpret_cast<Getter>(current);return executable(current);
}
static bool input_dispatch() {
    uint64_t root=0,api=0,current=0;
    return pointer(policy.c.game+0x2ec46e0,root)&&pointer(root+0x18,api)
        &&api+0x90==input_slot&&slot_read(input_slot,current)
        &&current==reinterpret_cast<uint64_t>(&NADSE_Input90Thunk)&&dispatch_owned(policy.c);
}
// Bounded native uint32-key open-address lookup. Missing keys never synthesize
// a sentinel index, because that would make the native read unbounded.
static bool input_map(uint64_t owner,uint32_t offset,uint32_t key,uint32_t& result) {
    uint8_t header[20];if(!read(owner+offset,header,sizeof header))return false;
    DepthProbe proof;return depth_map(header,key,proof,result)&&result!=UINT32_MAX;
}
static bool input_steering(const NADSE_Config& c,float (&out)[2]) {
    uint64_t player=0;uint32_t count=0,avatar=0,disabled=0;
    if(!pointer(c.game+0x2ec4898,player)||!value(player+0x88,count)||!value(c.game+0x3023a0c,disabled))return false;
    if(count) {
        uint32_t entity=0;if(!value(player+0x3a8,entity))return false;
        if(entity==0x7fff){if(!value(c.game+0x30239dc,avatar))return false;}
        else {
            uint64_t world=0;uint32_t row=0;
            if(!pointer(c.game+0x2ec7478,world)||!input_map(world,0xf89888,entity,row)||row>0x100000
                ||!value(world+0xf998e0+static_cast<uint64_t>(row)*24,avatar))return false;
        }
    } else if(!value(c.game+0x302303c,avatar))return false;
    if(avatar==disabled){out[0]=out[1]=0;return true;}
    uint32_t index=0;if(avatar!=c.avatar||!input_map(c.avatar_owner,0xf8,avatar,index)||index!=c.avatar_index)return false;
    return read(c.avatar_owner+0x53e9e4+static_cast<uint64_t>(index)*0x1278,out,sizeof out);
}
struct InputSample {
    ZoomGainMath::Input math{};uint32_t original=0;uint8_t preset[144]{};
    uint64_t context=0,index=0,input_owner=0,settings=0,time=0;
    uint8_t flags[0x60]{};uint32_t device=0;
};
static bool input_sample(uint64_t native_stack,InputSample& s) {
#if defined(NADSE_FIXTURE)
    if(fixture_input_fail_read)return false;
#endif
    const auto& c=policy.c;uint8_t inhibit=0,gate=0;
    if(!value(native_stack+0x80,s.context)||s.context!=c.context||!value(native_stack+0x50,s.index)||s.index!=c.avatar_index
        ||!value(native_stack+0x90,s.math.dt_eval)||!value(c.context+0x1a9,inhibit)||inhibit
        ||!read(c.avatar_owner+0xa7c24+s.index*0xa7aec,s.math.raw,sizeof s.math.raw)
        ||!read(c.request+0x3c,s.math.history,sizeof s.math.history)||!value(c.request+0x80,s.original)
        ||!value(c.request+0x84,s.math.lens_radians)||!value(c.request+0x8c,gate)
        ||!pointer(c.game+0x300bd88,s.input_owner)||!value(s.input_owner+0x328,s.device)
        ||!read(s.input_owner+0xa7b00,s.flags,sizeof s.flags)
        ||!pointer(c.game+0x2ec4730,s.settings)||!value(s.settings+0xae4f8,s.math.tpv_degrees)
        ||!pointer(c.game+0x2ec4738,s.time)||!value(s.time,s.math.dt_global)
        ||!read(c.context+0x15c,s.math.context,sizeof s.math.context)||!input_steering(c,s.math.steering))return false;
    // Only original native presets are admitted. A foreign/private selector is
    // never recursively cloned; our own cache has a separate backing domain.
    if(s.original>255)return false;
    const uint64_t preset=c.game+0x2e921b0+static_cast<uint64_t>(s.original)*144;
    if(!read(preset,s.preset,sizeof s.preset))return false;
    std::memcpy(s.math.native_gain,s.preset+4,sizeof s.math.native_gain);s.math.pitch_gate=gate!=0;
    const bool pad=s.device==1||s.device==2;
    for(unsigned axis=0;axis<2;++axis) {
        const unsigned first=(pad?0:2)+axis,second=(pad?4:8)+axis;
        s.math.sign[axis]=(s.flags[first]? -1.0f:1.0f)*(s.flags[second]? -1.0f:1.0f);
    }
    s.math.device=field<float>(s.flags,pad?0x50:0x5c);return true;
}
static bool input_same(const InputSample& a,const InputSample& b) {
    // Deliberately exclude C++ padding from the scalar transaction proof.
    const auto& x=a.math;const auto& y=b.math;
    return a.original==b.original&&a.context==b.context&&a.index==b.index&&a.input_owner==b.input_owner
        &&a.settings==b.settings&&a.time==b.time&&a.device==b.device
        &&std::memcmp(a.preset,b.preset,sizeof a.preset)==0&&std::memcmp(a.flags,b.flags,sizeof a.flags)==0
        &&std::memcmp(x.raw,y.raw,sizeof x.raw)==0&&std::memcmp(x.history,y.history,sizeof x.history)==0
        &&std::memcmp(&x.dt_eval,&y.dt_eval,sizeof(float)*4)==0
        &&std::memcmp(x.sign,y.sign,sizeof x.sign)==0&&std::memcmp(x.steering,y.steering,sizeof x.steering)==0
        &&std::memcmp(x.context,y.context,sizeof x.context)==0&&std::memcmp(x.native_gain,y.native_gain,sizeof x.native_gain)==0
        &&std::memcmp(&x.dt_global,&y.dt_global,sizeof(float))==0&&x.pitch_gate==y.pitch_gate;
}
static InputClone* input_clone(const InputSample& s,unsigned& selected) {
    const auto& c=policy.c;
    for(unsigned i=0;i<INPUT_CLONES;++i) {
        auto& clone=input_clones[i];
        if(clone.used&&clone.game==c.game&&clone.original==s.original&&std::memcmp(clone.source,s.preset,144)==0
            &&!clone.busy&&!clone.quarantined){selected=i;return &clone;}
    }
    unsigned free=INPUT_CLONES;for(unsigned i=0;i<INPUT_CLONES;++i)if(!input_clones[i].used){free=i;break;}
    if(free==INPUT_CLONES)return nullptr;
    const uint64_t table=c.game+0x2e921b0,limit=table+0x9000000000ULL;
    uint64_t at=(table+0x1ffff)&~0xffffULL;
    for(unsigned tries=0;tries<4096&&at+0x10000<limit;++tries) {
        MEMORY_BASIC_INFORMATION region{};
        if(VirtualQuery(reinterpret_cast<void*>(at),&region,sizeof region)!=sizeof region)return nullptr;
        uint64_t end=reinterpret_cast<uint64_t>(region.BaseAddress)+region.RegionSize;
        if(end<=at)return nullptr;
        if(region.State==MEM_FREE) {
            const uint64_t base=(at+0xffff)&~0xffffULL;
            if(base+0x10000<=end) {
                void* memory=VirtualAlloc(reinterpret_cast<void*>(base),0x10000,MEM_RESERVE|MEM_COMMIT,PAGE_READWRITE);
                if(memory) {
                    const uint64_t start=reinterpret_cast<uint64_t>(memory);
                    const uint64_t record=start+(144-(start-table)%144)%144;
                    const uint64_t index=(record-table)/144;
                    if(record<table||record+144>start+0x10000||index>UINT32_MAX||table+index*144!=record)return nullptr;
                    auto& clone=input_clones[free];clone.game=c.game;clone.address=record;clone.original=s.original;
                    clone.index=static_cast<uint32_t>(index);std::memcpy(clone.source,s.preset,144);
                    std::memcpy(reinterpret_cast<void*>(record),s.preset,144);clone.used=true;
                    ++input_state.stats.cache_entries;selected=free;return &clone;
                }
            }
        }
        at=(end+0xffff)&~0xffffULL;
    }
    return nullptr;
}
static bool input_cas32(uint64_t at,uint32_t expected,uint32_t desired,uint32_t& observed) {
    if((at&3)||!address(at))return false;
    MEMORY_BASIC_INFORMATION region{};
    if(VirtualQuery(reinterpret_cast<void*>(at),&region,sizeof region)!=sizeof region||region.State!=MEM_COMMIT
        ||!writable_pe_protection(region.Protect)||at+4>reinterpret_cast<uint64_t>(region.BaseAddress)+region.RegionSize)return false;
#if defined(NADSE_FIXTURE)
    if(fixture_input_fault_after_query) {
        const uint32_t mode=fixture_input_fault_after_query;fixture_input_fault_after_query=0;DWORD old=0;
        if(mode==3){if(!VirtualFree(reinterpret_cast<void*>(at&~0xfffULL),0,MEM_RELEASE))return false;}
        else if(!VirtualProtect(reinterpret_cast<void*>(at&~0xfffULL),0x1000,mode==2?PAGE_NOACCESS:PAGE_READONLY,&old))return false;
    }
#endif
    return NADSE_InputCompareExchange(at,expected,desired,&observed)!=0;
}
// Cleanup is narrower than admission: changing the equipped gun does not
// revoke an old live row's exact-owned index. No unit/weapon memory is written.
static bool input_row(const InputPending& p) {
    uint64_t context=0;uint32_t ring[2]{},header[4]{};
    if(!pointer(p.c.game+0x300be00,context)||context!=p.c.context
        ||!read(context+0x1f8,ring,sizeof ring)||ring[0]>=32||ring[1]>=32)return false;
    const uint64_t first=context+0x200;
    if(p.request<first||p.request>=first+32*0xe8||(p.request-first)%0xe8)return false;
    const uint32_t row=static_cast<uint32_t>((p.request-first)/0xe8),count=(ring[1]+32-ring[0])%32;
    if(!count||((row+32-ring[0])%32)>=count)return false;
    return read(p.request,header,sizeof header)&&std::memcmp(header,p.header,sizeof header)==0;
}
static bool input_abort(InputPending& p,bool native_witness=false) {
    if(!p.published)return true;
    if(!native_witness)p.interrupted=true;
    uint32_t current=0;if(!value(p.request+0x80,current))return false;
    if(current!=p.index){p.published=false;++input_state.stats.foreign_wins;return true;}
    if(native_witness) {
        uint32_t header[4]{};if(!read(p.request,header,sizeof header)||std::memcmp(header,p.header,sizeof header)!=0)return false;
    } else if(!input_row(p))return false;
    uint32_t observed=0;if(!input_cas32(p.request+0x80,p.index,p.original,observed))return false;
    p.published=false;
    if(observed==p.index)++input_state.stats.restored;else ++input_state.stats.foreign_wins;
    return true;
}
static void input_quarantine(InputPending& p) {
    auto& clone=input_clones[p.clone];
    if(!clone.quarantined){clone.quarantined=true;++input_state.stats.quarantined;}
}
static void input_complete(uint64_t generation,uint64_t native_stack,uint64_t request) {
    auto& p=input_state.pending;
    if(!p.ready||p.poisoned||generation!=p.generation||p.thread!=GetCurrentThreadId()
        ||p.native_stack!=native_stack||p.request!=request)return;
    uint64_t context=0;if(!value(native_stack+0x80,context)||context!=p.c.context)return;
    uint32_t current_index=0;
    const bool counted=p.published&&!p.interrupted&&value(p.request+0x80,current_index)&&current_index==p.index;
    if(!input_abort(p,true)){input_quarantine(p);input_state.stats.reason=INPUT_PENDING;return;}
    float history[3]{};
    if(!read(p.request+0x3c,history,sizeof history)||std::memcmp(history,p.expected_history,sizeof history)!=0) {
        ++input_state.stats.unsupported;input_state.stats.reason=INPUT_SOURCE_CHANGED;
        if(p.input_dependent){input_state.failed_closed=true;input_state.code_ok=false;input_state.stats.active=0;}
    } else if(counted)++input_state.stats.normalized;
    else ++input_state.stats.unsupported;
    input_clones[p.clone].busy=false;p=InputPending{};input_state.stats.pending=0;
}
extern "C" const float* NADSE_Input90Call(uint32_t unit,uint32_t node,uint64_t request,uint64_t native_stack,uint64_t caller) {
    const Getter original=input_original.load(std::memory_order_acquire);
    const uint64_t generation=active_generation.load(std::memory_order_acquire);
    const uint64_t lease_generation=input_lease_generation.load(std::memory_order_acquire);
    const bool eligible=input_mode.load(std::memory_order_acquire)&&caller==input_return.load(std::memory_order_relaxed)
        &&request==input_watched_request.load(std::memory_order_relaxed);
    const float* result=original(unit,node);
    if(!eligible)return result; // No lock, counters or RPM for unrelated SDK calls.
    AcquireSRWLockExclusive(&policy_lock);struct Unlock{~Unlock(){ReleaseSRWLockExclusive(&policy_lock);}}unlock;
    if(!lease_generation||lease_generation!=input_lease_generation.load(std::memory_order_relaxed))return result;
    ++input_state.stats.observed;
    auto& pending=input_state.pending;
    if(pending.ready) {
        if(!input_abort(pending))input_quarantine(pending);
        if(pending.thread==GetCurrentThreadId()&&pending.native_stack==native_stack) {
            pending.poisoned=true;input_quarantine(pending);
        }
        ++input_state.stats.unsupported;input_state.stats.reason=INPUT_REENTRY;return result;
    }
    if(!armed.load(std::memory_order_acquire)||generation!=active_generation.load(std::memory_order_relaxed))return result;
    input_check_code();
    if(!input_state.code_ok||input_state.failed_closed)return result;
    if(request!=policy.c.request||!native_stack||(policy.deadline&&tick()>=policy.deadline)) {
        ++input_state.stats.unsupported;input_state.stats.reason=INPUT_OWNER;return result;
    }
    // In the sights the game's own gains stay: a scope's zoom level is meant to scale look input there, and
    // normalising it left up/down aim dead in full ADS (live). Bit 48 covers the frames where the aim-view
    // keeper has cleared the controller's active byte.
    if(ownership(policy,false)&&(policy.full_ads||policy.native_aiming)) {input_state.stats.reason=INPUT_ADS;return result;}
    InputSample sample{};if(!input_sample(native_stack,sample)) {
        ++input_state.stats.unsupported;input_state.stats.reason=INPUT_SAMPLE;return result;
    }
    ZoomGainMath::Prepared prepared{};
    auto exp=reinterpret_cast<ZoomGainMath::ExpFn>(policy.c.game+0x2150ba0);
#if defined(NADSE_FIXTURE)
    exp=fixture_input_exp;
#endif
    const auto reason=ZoomGainMath::prepare(sample.math,exp,prepared);
    input_state.stats.ratio=prepared.ratio;
    if(!ZoomGainMath::accepted(reason)) {++input_state.stats.unsupported;input_state.stats.reason=0x100+static_cast<uint32_t>(reason);return result;}
    if(!prepared.changed){input_state.stats.reason=INPUT_READY;return result;}
    unsigned selected=0;auto* clone=input_clone(sample,selected);
    if(!clone){++input_state.stats.unsupported;input_state.stats.reason=INPUT_POOL;return result;}
    // Nongain bytes are never repurposed, even after completion: outer camera
    // readers can still have captured this private index and consume +8C.
    std::memcpy(reinterpret_cast<void*>(clone->address+4),prepared.gains,sizeof prepared.gains);
    // Allocation and math precede the terminal proof. The index-only policy
    // does not edit a rig, so pose callbacks keep their own graph guards.
    InputSample closing{};
    if(!input_sample(native_stack,closing)||!input_same(sample,closing)
        ||!ownership(policy,false)||!input_dispatch()) {
        ++input_state.stats.unsupported;input_state.stats.reason=INPUT_SOURCE_CHANGED;return result;
    }
    InputPending next{};next.ready=true;next.input_dependent=prepared.input_dependent;next.generation=generation;next.native_stack=native_stack;next.request=request;
    next.thread=GetCurrentThreadId();next.camera=policy.camera;next.c=policy.c;next.original=sample.original;
    next.index=clone->index;next.clone=selected;std::memcpy(next.expected_history,prepared.native_history,sizeof next.expected_history);
    if(!read(request,next.header,sizeof next.header)||!input_row(next)||!armed.load(std::memory_order_acquire)
        ||generation!=active_generation.load(std::memory_order_relaxed))return result;
    uint32_t observed=0;if(!input_cas32(request+0x80,next.original,next.index,observed)||observed!=next.original) {
        ++input_state.stats.foreign_wins;input_state.stats.reason=INPUT_FOREIGN;return result;
    }
    next.published=true;clone->busy=true;pending=next;input_state.stats.pending=1;
    input_state.stats.yaw_gain=prepared.gains[0];input_state.stats.pitch_gain=prepared.gains[1];input_state.stats.reason=INPUT_READY;
    return result;
}

// No counters, locks or memory walks for unrelated getter callers. The narrow
// observation forwards the original arguments/return pointer exactly, under
// the same drain lock as End. It reads the native lens locals (rsp+0x44..0x67 on 26926980)
// before the evaluator reuses them for orientation scratch, and is consumed once by the paired setter.
static const float* position_getter_call(uint32_t unit,uint32_t node,uint64_t native_stack,uint64_t native_request,uint64_t caller) {
    const Getter original=reinterpret_cast<Getter>(originals[3].load(std::memory_order_acquire));
    if(caller!=getter_return.load(std::memory_order_relaxed)
        ||(!armed.load(std::memory_order_acquire)&&!input_mode))return original(unit,node);
    const uint64_t generation=active_generation.load(std::memory_order_relaxed);
    const uint64_t completion_generation=input_lease_generation.load(std::memory_order_relaxed);
    AcquireSRWLockExclusive(&policy_lock);
    struct Unlock {~Unlock(){ReleaseSRWLockExclusive(&policy_lock);}} unlock;
    if(input_mode) {
        // The pending generation survives End's disarm. Actual R15, not the
        // current configured request, proves which evaluation reached post00.
        input_complete(completion_generation,native_stack,native_request);
    }
    if(!armed.load(std::memory_order_acquire)||generation!=active_generation.load(std::memory_order_relaxed))return original(unit,node);
    policy.observation.ready=false;
    policy.carrier.ready=false;
    const float* result=original(unit,node);
    if(input_mode)input_check_code();
    if(armed.load(std::memory_order_acquire) && generation==active_generation.load(std::memory_order_relaxed)
        && unit==policy.c.viewmodel && node==50 && native_stack) {
        auto& observation=policy.observation;
        observation.native_stack=native_stack;observation.thread=GetCurrentThreadId();
        observation.generation=generation;observation.request=policy.c.request;
        observation.ready=read(native_stack+0x44,observation.frame,sizeof observation.frame)
            && read(policy.c.request+0x80,observation.request_state,sizeof observation.request_state);
    }
    return result;
}
static const float* position_getter_hook(uint32_t unit,uint32_t node) {
    uint64_t native_stack=reinterpret_cast<uint64_t>(_AddressOfReturnAddress())+8;
#if defined(NADSE_FIXTURE)
    native_stack=fixture_depth_frame;
#endif
    return position_getter_call(unit,node,native_stack,0,reinterpret_cast<uint64_t>(_ReturnAddress()));
}
extern "C" const float* NADSE_Input00Call(uint32_t unit,uint32_t node,uint64_t request,uint64_t native_stack,uint64_t caller) {
    return position_getter_call(unit,node,native_stack,request,caller);
}
// policy_lock is held. Never replay a cached pose into a different owner/rig.
static void restore_rig_if_owned() {
    const bool owned=(policy.rig_shifted || policy.rotation_shifted || policy.carrier_shifted)
        && ownership(policy,false) && graph(policy,false) && dispatch_owned(policy.c);
    if(policy.rig_shifted && owned) {
        alignas(16) float native[4];std::memcpy(native,policy.baseline,16);
        originals[0].load(std::memory_order_acquire)(policy.c.viewmodel,RIG_NODE,native);
        zero_restores.fetch_add(1,std::memory_order_relaxed);
    }
    if(policy.rotation_shifted && owned && sole_request(policy)) {
        alignas(16) float native[4];std::memcpy(native,policy.rotation_baseline,16);
        originals[2].load(std::memory_order_acquire)(policy.c.viewmodel,RIG_NODE,native);
        zero_restores.fetch_add(1,std::memory_order_relaxed);
    }
    if(policy.carrier_shifted && owned && sole_request(policy)) {
        // The original position setter queues its write. Replay only if that
        // exact write is now the live owned node0 pose; another writer or a
        // replaced pose array wins. Never restore unconditionally into root0.
        uint64_t poses=0;float current[3]{};
        if(pointer(policy.object+0x80,poses) && poses==policy.carrier_poses
            && read(poses+0x24,current,sizeof current)
            && std::memcmp(current,policy.carrier_written,sizeof current)==0) {
            alignas(16) float native[4];std::memcpy(native,policy.carrier_baseline,16);
            originals[0].load(std::memory_order_acquire)(policy.c.viewmodel,0,native);
            zero_restores.fetch_add(1,std::memory_order_relaxed);
        }
    }
    policy.rig_shifted=false;
    policy.rotation_shifted=false;
    policy.carrier_shifted=false;policy.carrier.ready=false;
}
static bool finite_pose(const float (&pose)[4]) {
    for(unsigned i=0;i<3;++i)if(!std::isfinite(pose[i]))return false;
    return true;
}
static void forward_position(uint32_t unit,uint32_t node,const float* pose) {
    forwarded[0].fetch_add(1,std::memory_order_relaxed);
    originals[0].load(std::memory_order_acquire)(unit,node,pose);
}
static bool quaternion(const float (&q)[4],float tolerance);
static void carrier_position(uint64_t caller,uint32_t unit,uint32_t node,const float* pose,uint64_t native_stack) {
#if defined(NADSE_FIXTURE)
    native_stack=fixture_depth_frame;
#endif
    AcquireSRWLockExclusive(&policy_lock);
    struct Unlock {~Unlock(){ReleaseSRWLockExclusive(&policy_lock);}} unlock;
    const CarrierPending pending=policy.carrier;policy.carrier.ready=false;
    if(unit==policy.c.viewmodel && node==0)policy.carrier_shifted=false;
    if(!armed.load(std::memory_order_acquire) || caller!=carrier_return.load(std::memory_order_relaxed)
        || unit!=policy.c.viewmodel || node!=0 || !pending.ready) {forward_position(unit,node,pose);return;}
    const auto& observation=pending.observation;
    if(!native_stack || observation.native_stack!=native_stack || observation.request!=policy.c.request
        || observation.generation!=active_generation.load(std::memory_order_relaxed)
        || observation.thread!=GetCurrentThreadId() || reinterpret_cast<uint64_t>(pose)!=native_stack+0x250) {
        forward_position(unit,node,pose);return;
    }
    if(!policy.carrier_checked) {
        policy.carrier_checked=true;
        policy.carrier_code_ok=bytes(policy.c.game+0x129b165,"5556574154415541564157488dac24e0fcffff4881ec20040000")
            && bytes(policy.c.game+0x129d5d7,"4c8d8550010000f2410f11475433")
            && bytes(policy.c.game+0x129d620,"4c8d8540010000");
    }
    if(!policy.carrier_code_ok || !sole_request(policy)) {forward_position(unit,node,pose);return;}
    uint32_t failure=OK;
    if(!ownership(policy,false))failure=OWNER_MISMATCH;
    else if(!graph(policy,false))failure=GRAPH_MISMATCH;
    else if(!dispatch_owned(policy.c))failure=API_MISMATCH;
    if(failure!=OK || (policy.deadline!=0 && tick()>=policy.deadline)) {
        armed.store(0,std::memory_order_release);
        if(failure!=OK)error(failure);else expired.store(1,std::memory_order_release);
        forward_position(unit,node,pose);return;
    }
    uint8_t request[0x24]{};
    if(policy.full_ads || !read(policy.c.request+0x80,request,sizeof request)
        || std::memcmp(request,observation.request_state,8)
        || std::memcmp(request+0xC,observation.request_state+0xC,sizeof request-0xC)) {
        forward_position(unit,node,pose);return;
    }
    // Same-invocation final quaternion, after all native solve passes. Native
    // root contains -rotate(q,+Y*D); cancel only our paired node5 depth term.
    // This does not change the native quaternion or its zoom-dependent solve.
    alignas(16) float source[8]{},q[4]{},shifted[4]{};uint64_t poses=0;
    if(!read(reinterpret_cast<uint64_t>(pose)-0x10,source,sizeof source)) {forward_position(unit,node,pose);return;}
    std::memcpy(q,source,16);std::memcpy(shifted,source+4,16);
    if(!quaternion(q,.002f) || !finite_pose(shifted) || !pointer(policy.object+0x80,poses)) {
        forward_position(unit,node,pose);return;
    }
    const float x=q[0],y=q[1],z=q[2],w=q[3];
    const float forward[3]={2*(x*y-z*w),w*w+y*y-x*x-z*z,2*(y*z+x*w)};
    for(unsigned i=0;i<3;++i)shifted[i]-=pending.delta*forward[i];
    if(!finite_pose(shifted)) {forward_position(unit,node,pose);return;}
    std::memcpy(policy.carrier_baseline,source+4,16);std::memcpy(policy.carrier_written,shifted,12);
    policy.carrier_poses=poses;policy.carrier_shifted=std::memcmp(shifted,source+4,12)!=0;
    if(policy.carrier_shifted)forward_position(unit,node,shifted);else forward_position(unit,node,pose);
}
// Draw animation: for the first entry_animation_ms of a steady lease the rig starts lowered (and slightly
// pulled back) and rises to its placement with an ease-out, so the weapon comes up into view instead of
// appearing in place. It is a pure offset on node 5 added after everything else; full ADS is never offset.
#if defined(NADSE_FIXTURE)
static std::atomic<uint32_t> entry_animation_ms{0}; // the older fixture cases assert exact positions
#else
static std::atomic<uint32_t> entry_animation_ms{220};
#endif
static std::atomic<float> entry_animation_drop{.35f},entry_animation_back{.06f};
static_assert(std::atomic<float>::is_always_lock_free,"draw animation settings");
// Remaining share of the offset: 1 at arming, 0 once the animation is over.
static float entry_animation_remaining(uint64_t armed_at,uint64_t now) {
    const uint32_t duration=entry_animation_ms.load(std::memory_order_relaxed);
    if(!duration || !armed_at || now<armed_at)return 0;
    const float t=static_cast<float>(now-armed_at)/static_cast<float>(duration);
    if(t>=1)return 0;
    const float left=1-t;return left*left*left;
}
static void entry_position_remember(uint32_t viewmodel,uint32_t weapon,const float* pose);
static void position_call(uint64_t caller,uint32_t unit,uint32_t node,const float* pose,uint64_t native_stack=0) {
    // Only this owned unit's root can need invalidation; all other global
    // position setters keep the exact no-lock/no-read forwarding path.
    if((node==0 && unit==watched_viewmodel.load(std::memory_order_relaxed))
        || (armed.load(std::memory_order_acquire) && caller==carrier_return.load(std::memory_order_relaxed))) {
        carrier_position(caller,unit,node,pose,native_stack);return;
    }
    if(!armed.load(std::memory_order_acquire) || caller!=rig_return.load(std::memory_order_relaxed)) {
        forward_position(unit,node,pose);return;
    }
    AcquireSRWLockExclusive(&policy_lock);
    struct Unlock {~Unlock(){ReleaseSRWLockExclusive(&policy_lock);}} unlock;
    if(!armed.load(std::memory_order_acquire)) {
        forward_position(unit,node,pose);return;
    }
    // Destroyed before Unlock, after the original setter completes or refuses.
    struct Publish {~Publish(){publish_diagnostics(policy);}} publish;
    if(unit!=policy.c.viewmodel || node!=RIG_NODE) {forward_position(unit,node,pose);return;}
    const DepthObservation observation=policy.observation;policy.observation.ready=false;policy.carrier.ready=false;
    if(reinterpret_cast<uint64_t>(pose)!=policy.c.request+0x48) {
        // Fading native ring records legitimately use this same callsite/unit.
        // Their fresh writes supersede our cache, but do not end our lease.
        policy.rig_shifted=false;
        forward_position(unit,node,pose);return;
    }
    uint32_t failure=OK,sight=0;
    const uint64_t now=tick();
    if(!ownership(policy,false))failure=OWNER_MISMATCH;
    else if(!graph(policy,false))failure=GRAPH_MISMATCH;
    else if(!dispatch_owned(policy.c))failure=API_MISMATCH;
    else if(!value(policy.c.request+0x18,sight) || sight==0)failure=SIGHT_NODE_UNAVAILABLE;
    alignas(16) float native[4]{};
    if(failure==OK && (!read(reinterpret_cast<uint64_t>(pose),native,16) || !finite_pose(native)))failure=POSE_INVALID;
    if(failure!=OK || (policy.deadline!=0 && now>=policy.deadline)) {
        // This very call supplies a fresh native baseline. Forward it exactly,
        // rather than replaying an older cached baseline before or after it.
        if(policy.rig_shifted && failure!=OWNER_MISMATCH && failure!=GRAPH_MISMATCH && failure!=POSE_INVALID)
            zero_restores.fetch_add(1,std::memory_order_relaxed);
        policy.rig_shifted=false;armed.store(0,std::memory_order_release);
        if(failure!=OK)error(failure);else expired.store(1,std::memory_order_release);
        forward_position(unit,node,pose);return;
    }
    // A shared phase changes only our common rig modifier. Every callback
    // still consumes the current native arm/weapon animation without filtering.
    const float target=policy.full_ads?0.0f:1.0f;
    if(policy.shared.matches(policy.full_ads,now)){
        policy.weight+=(target-policy.weight)*policy.shared.step(policy.full_ads);
        policy.target=target;policy.start_weight=policy.weight;policy.blend_start=now;
    }else{
        const float u=static_cast<float>(now-policy.blend_start)/static_cast<float>(policy.c.blend_ms);
        const float t=u<0?0:(u>1?1:u),eased=t*t*(3-2*t);
        policy.weight=policy.start_weight+(policy.target-policy.start_weight)*eased;
        if(target!=policy.target) {policy.start_weight=policy.weight;policy.target=target;policy.blend_start=now;}
    }
    alignas(16) float shifted[4];std::memcpy(shifted,native,16);
    if(policy.weight!=0) {
        shifted[0]+=(policy.c.offset_x+policy.motion[0])*policy.weight;
        shifted[1]+=(policy.c.offset_y+policy.motion[1])*policy.weight;
        shifted[2]+=(policy.c.offset_z+policy.motion[2])*policy.weight;
    }
    // Optional user-authored ADS placement; zero retains native sight pose.
    if(policy.full_ads)for(unsigned axis=0;axis<3;++axis)shifted[axis]+=policy.ads_placement[axis];
    // This presentation-only term is independent of saved placement/shoulder
    // weight. Full native ADS bypasses it immediately inside depth_delta.
    const uint64_t depth_reads=policy.depth.refreshes+policy.depth.checks;
    float depth=depth_delta(policy,observation,native_stack,now);
    if(depth_reads!=policy.depth.refreshes+policy.depth.checks) {
        uint32_t changed=OK;
        if(!ownership(policy,false))changed=OWNER_MISMATCH;
        else if(!graph(policy,false))changed=GRAPH_MISMATCH;
        else if(!dispatch_owned(policy.c))changed=API_MISMATCH;
        if(changed!=OK) {
            depth_pass(policy.depth,9);
            policy.rig_shifted=false;armed.store(0,std::memory_order_release);error(changed);
            forward_position(unit,node,pose);return;
        }
        if(policy.full_ads) {depth=0;depth_pass(policy.depth,1);}
    }
    float applied_depth=0;
    if(depth!=0) {
        const float before=shifted[1];shifted[1]+=depth;
        if(shifted[1]!=before) {++policy.depth.observed.applied;applied_depth=shifted[1]-before;}
    }
    if(!finite_pose(shifted)) {
        policy.rig_shifted=false;armed.store(0,std::memory_order_release);error(POSE_INVALID);
        forward_position(unit,node,pose);return;
    }
    std::memcpy(policy.baseline,native,16);
    if(applied_depth!=0) {policy.carrier.observation=observation;policy.carrier.delta=applied_depth;policy.carrier.ready=true;}
    policy.rig_shifted=std::memcmp(shifted,native,16)!=0;
    if(!policy.entry_position_seen && !policy.full_ads && policy.weight==1) {
        policy.entry_position_seen=true;entry_position_remember(policy.c.viewmodel,policy.c.weapon,shifted);
    }
    if(policy.steady && !policy.full_ads) {
        const float remaining=entry_animation_remaining(policy.armed_at,now);
        if(remaining>0) {
            shifted[1]-=entry_animation_back.load(std::memory_order_relaxed)*remaining;
            shifted[2]-=entry_animation_drop.load(std::memory_order_relaxed)*remaining;
            policy.rig_shifted=true;
        }
    }
    if(policy.rig_shifted) {
        weapon_updates.fetch_add(1,std::memory_order_relaxed);
        forward_position(unit,node,shifted);
    } else forward_position(unit,node,pose);
}
static void position_hook(uint32_t unit,uint32_t node,const float* pose) {
    seen[0].fetch_add(1,std::memory_order_relaxed);
    position_call(reinterpret_cast<uint64_t>(_ReturnAddress()),unit,node,pose,
        reinterpret_cast<uint64_t>(_AddressOfReturnAddress())+8);
}
static bool quaternion(const float (&q)[4],float tolerance);
static bool identity(const float (&q)[4]);
static std::atomic<uint32_t> rotation_guard_enabled{1};
// Live on build 26568081 (per-frame probe and three write traces): the first
// frame of a freshly entered native view is drawn with the rig's previous node
// 5 rotation and is correct. The game then writes node 5 every frame, starting
// from a rotation unrelated to the view (56 to 94 degrees of local yaw were
// seen) and halving the error each frame until it is back at the settled
// rotation: arms and weapon swing out of view and take about eight frames to
// return.
//
// Within the first ENTRY_GUARD_MS of a lease, while the game's branch-rotation
// write to node 5 is more than ENTRY_GUARD_DEGREES from the rig's last settled
// rotation, that settled rotation is forwarded in its place. The settled
// rotation is the last write forwarded unchanged, carried across leases on the
// same rig; the first lease on a rig has none and is not guarded. Once the
// game's value is back inside the limit, has stopped changing (it settled
// somewhere else: two successive writes within a quarter degree), or the
// window ends, every write is forwarded as given. With a 12 degree limit the
// release itself showed as an 8 degree nudge live, hence the tight limit. Every write in the window is traced with its caller.
// "Settled" means ENTRY_GUARD_STABLE consecutive unchanged writes that were
// forwarded as given, so a rotation caught mid-animation when a lease ends is
// never taken as the reference. policy_lock is held.
static constexpr uint64_t ENTRY_GUARD_MS=300;
static constexpr float ENTRY_GUARD_COSINE_HALF=.99991f; // cos(1.5 degrees / 2)
static constexpr float ENTRY_GUARD_STILL=.999998f;      // cos(0.25 degrees / 2)
static constexpr uint32_t ENTRY_GUARD_STABLE=8;static constexpr float ENTRY_GUARD_SAME=.99999f; // about half a degree
static float guard_reference[4]{0,0,0,1},guard_candidate[4]{0,0,0,1};
static uint32_t guard_reference_unit=0,guard_candidate_unit=0,guard_candidate_count=0;
// Live on build 26568081: the frame on which a lease is armed renders before the game writes node 5 for the
// new weapon, so the rig is drawn at the previous weapon's position for one frame (the new weapon appears out
// of place, then jumps). The first position this helper forwards in each lease is remembered per rig and
// weapon, and written when a later steady lease for the same pair is armed.
struct EntryPosition {uint32_t viewmodel=0,weapon=0;float pose[4]{};};
static EntryPosition entry_positions[16];static uint32_t entry_position_next=0,entry_position_writes=0;
#if defined(NADSE_FIXTURE)
static std::atomic<uint32_t> entry_position_enabled{0}; // the older fixture cases assert a write-free arming
#else
static std::atomic<uint32_t> entry_position_enabled{1};
#endif
static EntryPosition* entry_position_find(uint32_t viewmodel,uint32_t weapon) {
    for(auto& entry:entry_positions)if(entry.viewmodel==viewmodel && entry.weapon==weapon && weapon)return &entry;
    return nullptr;
}
static void entry_position_remember(uint32_t viewmodel,uint32_t weapon,const float* pose) {
    if(!viewmodel || !weapon)return;
    EntryPosition* entry=entry_position_find(viewmodel,weapon);
    if(!entry) {entry=&entry_positions[entry_position_next++%16];entry->viewmodel=viewmodel;entry->weapon=weapon;}
    std::memcpy(entry->pose,pose,16);
}
static void entry_trace(unsigned which,uint64_t caller,const float* q,uint64_t now,bool held) {
    if(policy.trace_count>=NADSE_ROTATION_TRACE_ROWS)return;
    auto& row=policy.trace[policy.trace_count++];
    row.slot=which+1;row.ms=static_cast<uint32_t>(now-policy.armed_at);row.replaced=held?1:0;
    const uint64_t game=policy.c.game,exe=policy.c.exe;
    row.caller=caller>=game && caller-game<0x40000000?static_cast<uint32_t>(caller-game)
        :caller>=exe && caller-exe<0x40000000?static_cast<uint32_t>(caller-exe)|0x80000000u:0xffffffffu;
    std::memcpy(row.q,q,16);
}
// True: forward `held` (the settled rotation) in place of this write.
static bool entry_rotation(uint64_t caller,const float* pose,float (&held)[4]) {
    // The setter about to run dereferences this same pointer; copying it here
    // adds no fault the forwarded call would not have.
    alignas(16) float q[4]{};
    if(!pose)return false;
    std::memcpy(q,pose,16);
    if(!quaternion(q,.02f))return false;
    const uint64_t now=tick();
    const bool window=policy.armed_at && now>=policy.armed_at && now-policy.armed_at<=ENTRY_GUARD_MS;
    bool hold=false;
    if(window) {
        const bool known=guard_reference_unit==policy.c.viewmodel;
        const float dot=std::fabs(guard_reference[0]*q[0]+guard_reference[1]*q[1]+guard_reference[2]*q[2]+guard_reference[3]*q[3]);
        // Once released in a lease the guard stays released: it bridges the
        // game's recovery, it does not filter later motion.
        const float* previous=policy.guard_previous;
        const bool still=policy.guard_seen && std::fabs(previous[0]*q[0]+previous[1]*q[1]+previous[2]*q[2]+previous[3]*q[3])>=ENTRY_GUARD_STILL;
        policy.guard_still=still?policy.guard_still+1:0;
        std::memcpy(policy.guard_previous,q,16);policy.guard_seen=true;
        hold=known && !policy.guard_have[1] && rotation_guard_enabled.load(std::memory_order_relaxed) && dot<ENTRY_GUARD_COSINE_HALF
            && policy.guard_still<2
            && ownership(policy,false) && graph(policy,false) && dispatch_owned(policy.c);
        entry_trace(1,caller,q,now,hold);
    }
    if(hold) {std::memcpy(held,guard_reference,16);++policy.guarded;return true;}
    policy.guard_have[1]=true;
    const float same=std::fabs(guard_candidate[0]*q[0]+guard_candidate[1]*q[1]+guard_candidate[2]*q[2]+guard_candidate[3]*q[3]);
    if(guard_candidate_unit==policy.c.viewmodel && same>=ENTRY_GUARD_SAME)++guard_candidate_count;
    else {std::memcpy(guard_candidate,q,16);guard_candidate_unit=policy.c.viewmodel;guard_candidate_count=1;}
    if(guard_candidate_count>=ENTRY_GUARD_STABLE) {std::memcpy(guard_reference,q,16);guard_reference_unit=policy.c.viewmodel;}
    return false;
}
static void rotation_hook(uint32_t unit,uint32_t node,const float* pose) {
    seen[1].fetch_add(1,std::memory_order_relaxed);
    // Every actor and bone uses this setter: only the watched rig node of an
    // armed lease takes the lock, and only to trace its entry window.
    if(node==RIG_NODE && pose && armed.load(std::memory_order_acquire) && unit==watched_viewmodel.load(std::memory_order_relaxed)) {
        const uint64_t caller=reinterpret_cast<uint64_t>(_ReturnAddress());
        AcquireSRWLockExclusive(&policy_lock);
        const uint64_t now=tick();
        if(armed.load(std::memory_order_acquire) && unit==policy.c.viewmodel && policy.armed_at && now>=policy.armed_at
            && now-policy.armed_at<=ENTRY_GUARD_MS) {alignas(16) float q[4];std::memcpy(q,pose,16);entry_trace(0,caller,q,now,false);}
        ReleaseSRWLockExclusive(&policy_lock);
    }
    forwarded[1].fetch_add(1,std::memory_order_relaxed);originals[1].load(std::memory_order_acquire)(unit,node,pose);
}
static void forward_branch_rotation(uint32_t unit,uint32_t node,const float* pose) {
    forwarded[1].fetch_add(1,std::memory_order_relaxed);
    originals[2].load(std::memory_order_acquire)(unit,node,pose);
}
static bool quaternion(const float (&q)[4],float tolerance) {
    float norm=0;
    for(float v:q) {if(!std::isfinite(v))return false;norm+=v*v;}
    return std::isfinite(norm) && std::fabs(norm-1.0f)<=tolerance;
}
static bool identity(const float (&q)[4]) {return q[0]==0 && q[1]==0 && q[2]==0 && q[3]==1;}
static void branch_rotation_call(uint64_t caller,uint32_t unit,uint32_t node,const float* pose) {
    // This API is used by every actor/bone. Unrelated work must not serialize
    // behind the FPS rig's lock, including while its original setter runs.
    // Keep a matching owned node from a different caller on the locked path:
    // that writer must retire our cached rotation before it is forwarded.
    const uint64_t generation=active_generation.load(std::memory_order_acquire);
    if(!armed.load(std::memory_order_acquire) || !generation
        || unit!=watched_viewmodel.load(std::memory_order_relaxed) || node!=RIG_NODE) {
        forward_branch_rotation(unit,node,pose);return;
    }
#if defined(NADSE_FIXTURE)
    if(fixture_rotation_before_policy_reached) {
        SetEvent(fixture_rotation_before_policy_reached);WaitForSingleObject(fixture_rotation_continue_policy,INFINITE);
    }
#endif
    AcquireSRWLockExclusive(&policy_lock);
    struct Unlock {~Unlock(){ReleaseSRWLockExclusive(&policy_lock);}} unlock;
    // End and a complete re-arm may finish while this invocation waits. It
    // must never apply the replacement generation's delta to an older solve.
    if(!armed.load(std::memory_order_acquire) || generation!=active_generation.load(std::memory_order_acquire)
        || unit!=policy.c.viewmodel || node!=RIG_NODE) {
        forward_branch_rotation(unit,node,pose);return;
    }
    if(caller!=rotation_return.load(std::memory_order_relaxed)) {
        // Another writer owns this newer pose. Do not replay our older cache.
        policy.rotation_shifted=false;forward_branch_rotation(unit,node,pose);return;
    }
    // Entry guard: the rig's settled rotation stands in for the game's write
    // while that write is still recovering from its wild starting value.
    alignas(16) float held[4]{};
    if(entry_rotation(caller,pose,held))pose=held;
    // No owned rotation remains to restore, and the input will be forwarded
    // untouched. Do not walk ownership/graph metadata for a no-write path.
    // The next nonidentity delta still performs the complete live guards.
    if(identity(policy.rotation) && !policy.rotation_shifted) {
        forward_branch_rotation(unit,node,pose);return;
    }
    uint32_t failure=OK;
    if(!ownership(policy,false))failure=OWNER_MISMATCH;
    else if(!graph(policy,false))failure=GRAPH_MISMATCH;
    else if(!dispatch_owned(policy.c))failure=API_MISMATCH;
    if(failure!=OK) {
        policy.rotation_shifted=false;policy.rig_shifted=false;armed.store(0,std::memory_order_release);
        error(failure);forward_branch_rotation(unit,node,pose);return;
    }
    const bool sole=sole_request(policy);
    if(policy.deadline!=0 && tick()>=policy.deadline) {
        // The current call already supplies the new native rotation.
        if(policy.rotation_shifted && sole)zero_restores.fetch_add(1,std::memory_order_relaxed);
        policy.rotation_shifted=false;restore_rig_if_owned();armed.store(0,std::memory_order_release);
        expired.store(1,std::memory_order_release);forward_branch_rotation(unit,node,pose);return;
    }
    // Nonzero coupling makes the earlier native sight solver depend on weapon
    // world orientation. The supported live capture has coupling zero. Remain
    // passive for every other value, fading request and full ADS. Generic
    // shoulder aim permits the sampler's smooth return to an identity delta.
    if(!sole || !rotation_uncoupled(policy) || (policy.full_ads && !policy.authored_ads_rotation) || identity(policy.rotation)) {
        if(policy.rotation_shifted && sole)zero_restores.fetch_add(1,std::memory_order_relaxed);
        policy.rotation_shifted=false;forward_branch_rotation(unit,node,pose);return;
    }
    alignas(16) float native[4],shifted[4];
    if(!read(reinterpret_cast<uint64_t>(pose),native,16) || !quaternion(native,.02f)) {
        policy.rotation_shifted=false;armed.store(0,std::memory_order_release);error(POSE_INVALID);
        forward_branch_rotation(unit,node,pose);return;
    }
    const float* a=policy.rotation;const float* b=native;
    // Parent-local delta * fresh native local rotation; no graph readback.
    shifted[0]=a[3]*b[0]+a[0]*b[3]+a[1]*b[2]-a[2]*b[1];
    shifted[1]=a[3]*b[1]-a[0]*b[2]+a[1]*b[3]+a[2]*b[0];
    shifted[2]=a[3]*b[2]+a[0]*b[1]-a[1]*b[0]+a[2]*b[3];
    shifted[3]=a[3]*b[3]-a[0]*b[0]-a[1]*b[1]-a[2]*b[2];
    if(!quaternion(shifted,.025f)) {
        policy.rotation_shifted=false;armed.store(0,std::memory_order_release);error(POSE_INVALID);
        forward_branch_rotation(unit,node,pose);return;
    }
    std::memcpy(policy.rotation_baseline,native,16);policy.rotation_shifted=true;
    weapon_updates.fetch_add(1,std::memory_order_relaxed);
    forward_branch_rotation(unit,node,shifted);
}
static void branch_rotation_hook(uint32_t unit,uint32_t node,const float* pose) {
    seen[1].fetch_add(1,std::memory_order_relaxed);
    branch_rotation_call(reinterpret_cast<uint64_t>(_ReturnAddress()),unit,node,pose);
}
static bool pin(const void* address) {
    HMODULE module=nullptr;return GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS|GET_MODULE_HANDLE_EX_FLAG_PIN,
        reinterpret_cast<LPCWSTR>(address),&module)!=0;
}
static uint64_t callback(unsigned which) {
    if(which==3)return input_mode?reinterpret_cast<uint64_t>(&NADSE_Input00Thunk):reinterpret_cast<uint64_t>(position_getter_hook);
    return reinterpret_cast<uint64_t>(which==2?branch_rotation_hook:(which?rotation_hook:position_hook));
}
// control_lock is held; callbacks have already been disarmed and drained.
static bool restore_slots() {
    AcquireSRWLockExclusive(&policy_lock);
    struct UnlockPolicy{~UnlockPolicy(){ReleaseSRWLockExclusive(&policy_lock);}}unlock_policy;
    bool pending=false;
    // No callback is removed while a native evaluation can still read a
    // private record or needs the matched post00 restoration callback.
    if(input_state.pending.ready)return false;
    if(input_possible) {
        uint64_t current=0;
        if(!slot_read(input_slot,current))pending=true;
        else if(current==reinterpret_cast<uint64_t>(&NADSE_Input90Thunk)) {
            uint64_t observed=0;
            if(!writable_slot(input_slot,slot_image)||!cas(input_slot,current,reinterpret_cast<uint64_t>(input_original.load()),observed))pending=true;
            else input_possible=false;
        } else input_possible=false;
    }
    for(unsigned i=0;i<SLOT_COUNT;++i)if(possible[i]) {
        uint64_t current=0;
        if(!slot_read(slots[i],current)) {pending=true;continue;}
        if(current==callback(i)) {
            if(!writable_slot(slots[i],slot_image)) {pending=true;continue;}
            uint64_t observed=0;
            if(!cas(slots[i],callback(i),reinterpret_cast<uint64_t>(originals[i].load()),observed)) {pending=true;continue;}
            // A foreign replacement won the CAS race: preserve it unchanged.
        }
        possible[i]=false;
    }
    installed.store(pending?1U:0U,std::memory_order_release);
    if(!pending) {
        retired_generation=owned_generation;owned_generation=0;
        stats_deadline=0;
        reserved.store(0,std::memory_order_release);
        input_mode=false;input_state.stats.installed=0;input_state.stats.active=0;
        input_lease_generation.store(0,std::memory_order_relaxed);input_watched_request.store(0,std::memory_order_relaxed);
    }
    return !pending;
}
static bool write_generation(uint64_t* output,uint64_t generation) {
    SIZE_T actual=0;
    return WriteProcessMemory(GetCurrentProcess(),output,&generation,sizeof generation,&actual)!=0 && actual==sizeof generation;
}
static uint32_t failed_begin(uint32_t cause,uint64_t* output) {
    armed.store(0,std::memory_order_release);
    AcquireSRWLockExclusive(&policy_lock);ReleaseSRWLockExclusive(&policy_lock);
    if(!restore_slots()) {error(CLEANUP_PENDING);return 2;}
    write_generation(output,0);error(cause);return 0;
}
static bool copy_config(const NADSE_Config* input,NADSE_Config& c) {
    if(!read(reinterpret_cast<uint64_t>(input),&c,sizeof c) || c.size!=sizeof c || c.abi!=2 || c.reserved!=0
        || c.duration_ms>30500 || c.avatar_index>=8 || c.avatar==0 || c.weapon==0 || c.body==0
        || c.viewmodel==0 || c.viewmodel==0xffffffff || c.weapon_unit==0 || c.weapon_unit==0xffffffff
        || c.weapon_unit==c.viewmodel || c.weapon_unit==c.body || c.weapon_descriptor<65536
        || c.blend_ms==0 || c.blend_ms>1000 || !std::isfinite(c.offset_x) || !std::isfinite(c.offset_y) || !std::isfinite(c.offset_z)
        || std::fabs(c.offset_x)>0.5f || std::fabs(c.offset_y)>0.5f || std::fabs(c.offset_z)>0.5f)return reject(INVALID_CONFIG);
    return true;
}
NADSE_EXPORT uint32_t NADSE_Validate(const NADSE_Config* input) {
    AcquireSRWLockExclusive(&control_lock);
    struct Unlock {~Unlock(){ReleaseSRWLockExclusive(&control_lock);}} unlock;
    NADSE_Config c{};if(!copy_config(input,c))return 0;
    if(reserved.load(std::memory_order_acquire))return reject(BUSY);
    Policy checked{};checked.c=c;Setter setters[SLOT_COUNT]{};uint64_t addresses[SLOT_COUNT]{};
    if(!ownership(checked,true))return reject(OWNER_MISMATCH);
    if(!graph(checked,true))return reject(GRAPH_MISMATCH);
    if(!contract(c,setters,addresses))return 0;
    if(!ownership(checked,true))return reject(OWNER_MISMATCH);
    if(!graph(checked,false))return reject(GRAPH_MISMATCH);
    error(OK);return 1;
}
static uint32_t begin_pose(const NADSE_Config* input,uint64_t* output,bool steady,bool normalize_input=false) {
    AcquireSRWLockExclusive(&control_lock);
    struct Unlock {~Unlock(){ReleaseSRWLockExclusive(&control_lock);}} unlock;
    if(!write_generation(output,0))return reject(INVALID_CONFIG);
    NADSE_Config c{};if(!copy_config(input,c))return 0;
    if(reserved.load(std::memory_order_acquire))return reject(BUSY);
    Policy next{};next.c=c;Setter verified[SLOT_COUNT]{};uint64_t addresses[SLOT_COUNT]{};
    if(!ownership(next,true))return reject(OWNER_MISMATCH);
    if(!graph(next,true))return reject(GRAPH_MISMATCH);
    if(!contract(c,verified,addresses))return 0;
    Getter optional_original=nullptr;uint64_t optional_slot=0;
    bool optional_sdk=normalize_input&&input_sdk(c,optional_original,optional_slot);
    for(unsigned i=0;i<SLOT_COUNT;++i)if(originals[i].load() && originals[i].load()!=verified[i])return reject(API_MISMATCH);
    if(!pin(reinterpret_cast<const void*>(&NADSE_Begin)))return reject(PIN_FAILED);
#if !defined(NADSE_FIXTURE)
    if(!pin(reinterpret_cast<const void*>(c.exe)))return reject(PIN_FAILED);
    if(optional_sdk&&!pin(reinterpret_cast<const void*>(c.game)))optional_sdk=false;
#endif
    AcquireSRWLockExclusive(&policy_lock);
    input_mode.store(optional_sdk,std::memory_order_release);input_possible=false;input_state=InputState{};
    input_state.requested=normalize_input;input_state.stats.size=sizeof(NADSE_InputStats);input_state.stats.abi=1;
    for(const auto& clone:input_clones)if(clone.used)++input_state.stats.cache_entries;
    input_state.stats.reason=normalize_input?(optional_sdk?INPUT_CODE_UNAVAILABLE:INPUT_SDK_UNAVAILABLE):INPUT_DISABLED;
    ReleaseSRWLockExclusive(&policy_lock);
    if(optional_sdk){input_original.store(optional_original,std::memory_order_release);input_slot=optional_slot;}
    for(unsigned i=0;i<SLOT_COUNT;++i) {originals[i].store(verified[i],std::memory_order_release);slots[i]=addresses[i];possible[i]=false;}
    if(++generation_counter==0)++generation_counter;
    if(!write_generation(output,generation_counter))return reject(INVALID_CONFIG);
    owned_generation=generation_counter;slot_image=c.exe;reserved.store(1,std::memory_order_release);
    input_lease_generation.store(owned_generation,std::memory_order_relaxed);input_watched_request.store(c.request,std::memory_order_relaxed);
    stats_deadline=0;display_cache=Display{};publish_diagnostics(next);
    // Original callbacks are visible before either pointer is published. Until
    // the final arm store, even a cached or in-flight callback only forwards.
    for(unsigned i=0;i<SLOT_COUNT;++i) {
        possible[i]=true;uint64_t observed=0;
        if(!writable_slot(slots[i],c.exe))return failed_begin(SLOT_NOT_WRITABLE,output);
        if(!cas(slots[i],reinterpret_cast<uint64_t>(verified[i]),callback(i),observed))return failed_begin(CAS_FAULT,output);
        if(observed!=reinterpret_cast<uint64_t>(verified[i])) {possible[i]=false;return failed_begin(CAS_MISMATCH,output);}
        installed.store(1,std::memory_order_release);
    }
    if(optional_sdk) {
        input_possible=true;uint64_t observed=0;
        if(!writable_slot(input_slot,c.exe))return failed_begin(SLOT_NOT_WRITABLE,output);
        if(!cas(input_slot,reinterpret_cast<uint64_t>(optional_original),reinterpret_cast<uint64_t>(&NADSE_Input90Thunk),observed))return failed_begin(CAS_FAULT,output);
        if(observed!=reinterpret_cast<uint64_t>(optional_original)){input_possible=false;return failed_begin(CAS_MISMATCH,output);}
        input_state.stats.installed=1;
    }
    if(!ownership(next,true))return failed_begin(OWNER_MISMATCH,output);
    if(!graph(next,false))return failed_begin(GRAPH_MISMATCH,output);
    for(unsigned i=0;i<SLOT_COUNT;++i) {
        uint64_t current=0;
        if(!slot_read(slots[i],current) || current!=callback(i))return failed_begin(CAS_MISMATCH,output);
    }
    if(optional_sdk) {uint64_t current=0;if(!slot_read(input_slot,current)||current!=reinterpret_cast<uint64_t>(&NADSE_Input90Thunk))return failed_begin(CAS_MISMATCH,output);}
#if defined(NADSE_FIXTURE)
    if(fixture_before_arm_reached) {SetEvent(fixture_before_arm_reached);WaitForSingleObject(fixture_continue_arm,INFINITE);}
#endif
    // Persistent first person applies saved placement to the first fresh pose
    // of the incoming gun. Its native draw animation supplies the transition;
    // replaying an extra zero-to-offset ramp makes every weapon swap slide.
    if(steady)next.weight=next.start_weight=next.target=1;
    next.steady=steady;
    AcquireSRWLockExclusive(&policy_lock);policy=next;
    // Owner, graph and all four slots were proven directly above. Through the
    // hook-free original, like the helper's own restores.
    if(steady && entry_position_enabled.load(std::memory_order_relaxed)) {
        if(const EntryPosition* entry=entry_position_find(c.viewmodel,c.weapon)) {
            alignas(16) float pose[4];std::memcpy(pose,entry->pose,16);
            // With the draw animation on, the remembered position starts fully lowered.
            if(entry_animation_ms.load(std::memory_order_relaxed)) {
                pose[1]-=entry_animation_back.load(std::memory_order_relaxed);pose[2]-=entry_animation_drop.load(std::memory_order_relaxed);
            }
            verified[0](c.viewmodel,RIG_NODE,pose);++entry_position_writes;
        }
    }
    policy.deadline=c.duration_ms?tick()+c.duration_ms:0;policy.blend_start=tick();policy.armed_at=policy.blend_start?policy.blend_start:1;
    stats_deadline=policy.deadline;publish_diagnostics(policy);
    for(unsigned i=0;i<2;++i) {seen[i].store(0);forwarded[i].store(0);}
    weapon_updates.store(0);zero_restores.store(0);
    rig_return.store(c.game+RIG_CALL+4,std::memory_order_relaxed);
    rotation_return.store(c.game+ROTATION_CALL+4,std::memory_order_relaxed);
    getter_return.store(c.game+OBSERVE_CALL+3,std::memory_order_relaxed);
    input_return.store(c.game+0x129b42e,std::memory_order_relaxed);
    carrier_return.store(c.game+CALLS[0]+4,std::memory_order_relaxed);watched_viewmodel.store(c.viewmodel,std::memory_order_relaxed);
    active_generation.store(owned_generation,std::memory_order_relaxed);
    expired.store(0,std::memory_order_release);armed.store(1,std::memory_order_release);ReleaseSRWLockExclusive(&policy_lock);
    error(OK);return 1;
}
NADSE_EXPORT uint32_t NADSE_Begin(const NADSE_Config* input,uint64_t* output) {return begin_pose(input,output,false);}
NADSE_EXPORT uint32_t NADSE_BeginSteady(const NADSE_Config* input,uint64_t* output) {return begin_pose(input,output,true);}
NADSE_EXPORT uint32_t NADSE_ValidateInput(const NADSE_Config* input) {return NADSE_Validate(input);}
NADSE_EXPORT uint32_t NADSE_BeginInput(const NADSE_Config* input,uint64_t* output) {return begin_pose(input,output,false,true);}
NADSE_EXPORT uint32_t NADSE_BeginSteadyInput(const NADSE_Config* input,uint64_t* output) {return begin_pose(input,output,true,true);}
NADSE_EXPORT uint32_t NADSE_SetTransition(uint64_t generation,uint64_t epoch,float progress,uint32_t ads) {
    AcquireSRWLockExclusive(&control_lock);struct UnlockControl{~UnlockControl(){ReleaseSRWLockExclusive(&control_lock);}}control;
    if(!generation||!reserved.load(std::memory_order_acquire)||generation!=owned_generation)return reject(TOKEN_MISMATCH);
    AcquireSRWLockExclusive(&policy_lock);struct UnlockPolicy{~UnlockPolicy(){ReleaseSRWLockExclusive(&policy_lock);}}lock;
    if(!armed.load(std::memory_order_acquire)||!policy.shared.publish(epoch,progress,ads,tick()))return reject(INVALID_CONFIG);
    error(OK);return 1;
}
static uint32_t set_offsets(uint64_t generation,float x,float y,float z,bool motion,const float* rotation=nullptr,bool ads=false,bool authored_ads=false) {
    AcquireSRWLockExclusive(&control_lock);
    struct UnlockControl {~UnlockControl(){ReleaseSRWLockExclusive(&control_lock);}} unlock_control;
    if(!generation || !reserved.load(std::memory_order_acquire) || generation!=owned_generation)return reject(TOKEN_MISMATCH);
    const float limit=motion?0.15f:0.5f;
    if(!std::isfinite(x) || !std::isfinite(y) || !std::isfinite(z)
        || std::fabs(x)>limit || std::fabs(y)>limit || std::fabs(z)>limit)return reject(INVALID_CONFIG);
    alignas(16) float normalized[4]{0,0,0,1};
    if(rotation) {
        std::memcpy(normalized,rotation,16);
        if(!quaternion(normalized,.002f))return reject(INVALID_CONFIG);
        const float norm=std::sqrt(normalized[0]*normalized[0]+normalized[1]*normalized[1]
            +normalized[2]*normalized[2]+normalized[3]*normalized[3]);
        for(float& v:normalized)v/=norm;
        if(normalized[3]<0)for(float& v:normalized)v=-v;
        if(normalized[3]<.5f)return reject(INVALID_CONFIG); // cos(120 degrees / 2)
    }
    AcquireSRWLockExclusive(&policy_lock);
    struct UnlockPolicy {~UnlockPolicy(){ReleaseSRWLockExclusive(&policy_lock);}} unlock_policy;
    if(!armed.load(std::memory_order_acquire))return reject(expired.load()?DEADLINE_EXPIRED:OWNER_MISMATCH);
    uint32_t failure=OK,sight=0;
    if(policy.deadline!=0 && tick()>=policy.deadline) {
        restore_rig_if_owned();armed.store(0,std::memory_order_release);expired.store(1,std::memory_order_release);
        return reject(DEADLINE_EXPIRED);
    }
    if(!ownership(policy,false))failure=OWNER_MISMATCH;
    else if(!graph(policy,false))failure=GRAPH_MISMATCH;
    else if(!dispatch_owned(policy.c))failure=API_MISMATCH;
    else if(!value(policy.c.request+0x18,sight) || sight==0)failure=SIGHT_NODE_UNAVAILABLE;
    if(failure!=OK) {
        if(failure!=OWNER_MISMATCH && failure!=GRAPH_MISMATCH)restore_rig_if_owned();
        policy.rig_shifted=false;policy.rotation_shifted=false;armed.store(0,std::memory_order_release);return reject(failure);
    }
    // Store all axes together. The next matching native call applies them to
    // its fresh baseline; neither editing nor observing extends the deadline.
    if(ads) {policy.ads_placement[0]=x;policy.ads_placement[1]=y;policy.ads_placement[2]=z;}
    else if(motion) {policy.motion[0]=x;policy.motion[1]=y;policy.motion[2]=z;}
    else {policy.c.offset_x=x;policy.c.offset_y=y;policy.c.offset_z=z;}
    if(rotation) {std::memcpy(policy.rotation,normalized,16);policy.authored_ads_rotation=authored_ads;}
    error(OK);return 1;
}
NADSE_EXPORT uint32_t NADSE_SetPlacement(uint64_t generation,float x,float y,float z) {
    return set_offsets(generation,x,y,z,false);
}
NADSE_EXPORT uint32_t NADSE_SetADSPlacement(uint64_t generation,float x,float y,float z) {
    return set_offsets(generation,x,y,z,false,nullptr,true);
}
NADSE_EXPORT uint32_t NADSE_SetMotion(uint64_t generation,float dx,float dy,float dz) {
    return set_offsets(generation,dx,dy,dz,true);
}
NADSE_EXPORT uint32_t NADSE_SetTransform(uint64_t generation,float dx,float dy,float dz,float qx,float qy,float qz,float qw) {
    const float rotation[4]={qx,qy,qz,qw};return set_offsets(generation,dx,dy,dz,true,rotation);
}
NADSE_EXPORT uint32_t NADSE_SetAuthoredTransform(uint64_t generation,float dx,float dy,float dz,float qx,float qy,float qz,float qw) {
    const float rotation[4]={qx,qy,qz,qw};return set_offsets(generation,dx,dy,dz,true,rotation,false,true);
}
NADSE_EXPORT uint32_t NADSE_SetZoomPolicy(uint64_t generation,uint32_t active) {
    if(active>1)return reject(INVALID_CONFIG);
    AcquireSRWLockExclusive(&control_lock);
    struct UnlockControl {~UnlockControl(){ReleaseSRWLockExclusive(&control_lock);}} unlock_control;
    if(!generation || !reserved.load(std::memory_order_acquire) || generation!=owned_generation)return reject(TOKEN_MISMATCH);
    AcquireSRWLockExclusive(&policy_lock);
    struct UnlockPolicy {~UnlockPolicy(){ReleaseSRWLockExclusive(&policy_lock);}} unlock_policy;
    if(!armed.load(std::memory_order_acquire))return reject(expired.load()?DEADLINE_EXPIRED:OWNER_MISMATCH);
    if(policy.deadline!=0 && tick()>=policy.deadline) {
        restore_rig_if_owned();armed.store(0,std::memory_order_release);expired.store(1,std::memory_order_release);
        return reject(DEADLINE_EXPIRED);
    }
    uint32_t failure=OK,sight=0;
    if(!ownership(policy,false))failure=OWNER_MISMATCH;
    else if(!graph(policy,false))failure=GRAPH_MISMATCH;
    else if(!dispatch_owned(policy.c))failure=API_MISMATCH;
    else if(!value(policy.c.request+0x18,sight) || sight==0)failure=SIGHT_NODE_UNAVAILABLE;
    if(failure!=OK) {
        if(failure!=OWNER_MISMATCH && failure!=GRAPH_MISMATCH)restore_rig_if_owned();
        policy.rig_shifted=false;policy.rotation_shifted=false;armed.store(0,std::memory_order_release);return reject(failure);
    }
    if(policy.zoom_policy_active!=(active!=0)) {
        policy.zoom_policy_active=active!=0;
        policy.depth.valid=false;policy.depth.signature_set=false;policy.depth.previous_known=false;
        policy.depth.retry_at=0;policy.depth.next_check=0;
        policy.observation.ready=false;policy.carrier.ready=false;
        // Keep all saved/native baselines: End must still restore a previous
        // modified pose if no fresh native setter runs before cleanup.
    }
    error(OK);return 1;
}
NADSE_EXPORT uint32_t NADSE_End(uint64_t generation) {
    AcquireSRWLockExclusive(&control_lock);
    struct Unlock {~Unlock(){ReleaseSRWLockExclusive(&control_lock);}} unlock;
    if(!generation)return reject(TOKEN_MISMATCH);
    if(!reserved.load(std::memory_order_acquire)) {
        if(generation!=retired_generation)return reject(TOKEN_MISMATCH);
        error(OK);return 1;
    }
    if(generation!=owned_generation)return reject(TOKEN_MISMATCH);
    armed.store(0,std::memory_order_release);
    active_generation.store(0,std::memory_order_relaxed);
    AcquireSRWLockExclusive(&policy_lock);restore_rig_if_owned();
    if(input_state.pending.ready) {
        if(!input_abort(input_state.pending))input_quarantine(input_state.pending);
    }
    policy.observation.ready=false;policy.depth.valid=false;
    std::memset(policy.motion,0,sizeof policy.motion);std::memset(policy.rotation,0,sizeof policy.rotation);policy.rotation[3]=1;
    ReleaseSRWLockExclusive(&policy_lock);
    watched_viewmodel.store(0,std::memory_order_relaxed);
    if(!restore_slots())return reject(CLEANUP_PENDING);
    error(OK);return 1;
}
NADSE_EXPORT uint32_t NADSE_Error(void) {return last_error.load(std::memory_order_acquire);}
NADSE_EXPORT uint32_t NADSE_ReadStats(uint64_t generation,NADSE_Stats* output) {
    AcquireSRWLockExclusive(&control_lock);
    struct UnlockControl {~UnlockControl(){ReleaseSRWLockExclusive(&control_lock);}} unlock_control;
    if(reserved.load(std::memory_order_acquire)?(!generation || generation!=owned_generation):generation!=0)return reject(TOKEN_MISMATCH);
    NADSE_Stats s{};
    if(!read(reinterpret_cast<uint64_t>(output),&s,sizeof s) || s.size!=sizeof s || s.abi!=2)return reject(INVALID_CONFIG);
    if(armed.load(std::memory_order_acquire) && stats_deadline!=0 && tick()>=stats_deadline) {
        AcquireSRWLockExclusive(&policy_lock);
        if(armed.load(std::memory_order_acquire) && policy.deadline!=0 && tick()>=policy.deadline) {
            restore_rig_if_owned();armed.store(0,std::memory_order_release);expired.store(1,std::memory_order_release);
        }
        ReleaseSRWLockExclusive(&policy_lock);
    }
    read_diagnostics(s);
    s.installed=installed.load();s.armed=armed.load();s.expired=expired.load();s.error=last_error.load();
    s.seen_position=seen[0].load();s.seen_rotation=seen[1].load();s.weapon_updates=weapon_updates.load();s.zero_restores=zero_restores.load();
    s.forwarded_position=forwarded[0].load();s.forwarded_rotation=forwarded[1].load();
    SIZE_T actual=0;return WriteProcessMemory(GetCurrentProcess(),output,&s,sizeof s,&actual)!=0 && actual==sizeof s;
}
NADSE_EXPORT uint32_t NADSE_ReadDepthStats(uint64_t generation,NADSE_DepthStats* output) {
    AcquireSRWLockExclusive(&control_lock);
    struct UnlockControl {~UnlockControl(){ReleaseSRWLockExclusive(&control_lock);}} unlock_control;
    if(reserved.load(std::memory_order_acquire)?(!generation || generation!=owned_generation):generation!=0)return reject(TOKEN_MISMATCH);
    NADSE_DepthStats s{};
    if(!read(reinterpret_cast<uint64_t>(output),&s,sizeof s) || s.size!=sizeof s || s.abi!=1 || s.reserved)return reject(INVALID_CONFIG);
    AcquireSRWLockExclusive(&policy_lock);
    s=policy.depth.observed;s.cache_refreshes=policy.depth.refreshes;s.cache_checks=policy.depth.checks;
    ReleaseSRWLockExclusive(&policy_lock);
    s.size=sizeof s;s.abi=1;s.installed=installed.load();s.armed=armed.load();
    SIZE_T actual=0;return WriteProcessMemory(GetCurrentProcess(),output,&s,sizeof s,&actual)!=0 && actual==sizeof s;
}
NADSE_EXPORT uint32_t NADSE_ReadInputStats(uint64_t generation,NADSE_InputStats* output) {
    AcquireSRWLockExclusive(&control_lock);struct UnlockControl{~UnlockControl(){ReleaseSRWLockExclusive(&control_lock);}}control;
    if(reserved.load(std::memory_order_acquire)?(!generation||generation!=owned_generation):generation!=0)return reject(TOKEN_MISMATCH);
    NADSE_InputStats request{};
    if(!read(reinterpret_cast<uint64_t>(output),&request,sizeof request)||request.size!=sizeof request||request.abi!=1||request.reserved)return reject(INVALID_CONFIG);
    AcquireSRWLockExclusive(&policy_lock);NADSE_InputStats s=input_state.stats;
    s.size=sizeof s;s.abi=1;s.pending=input_state.pending.ready?1:0;
    uint64_t current=0;
    s.installed=input_possible&&slot_read(input_slot,current)&&current==reinterpret_cast<uint64_t>(&NADSE_Input90Thunk)?1:0;
    s.active=s.installed&&input_state.code_ok&&!input_state.failed_closed&&armed.load()?1:0;
    if(input_possible&&!s.installed)s.reason=INPUT_SDK_UNAVAILABLE;
    ReleaseSRWLockExclusive(&policy_lock);
    SIZE_T actual=0;return WriteProcessMemory(GetCurrentProcess(),output,&s,sizeof s,&actual)!=0&&actual==sizeof s;
}

// Diagnostics for the entry rotation guard. No generation: read-only copy of
// the current or last lease's trace; the switch only selects pass-through.
NADSE_EXPORT uint32_t NADSE_RotationTrace49(NADSE_RotationTraceData* output) {
    AcquireSRWLockExclusive(&control_lock);struct Unlock {~Unlock(){ReleaseSRWLockExclusive(&control_lock);}} unlock;
    NADSE_RotationTraceData data{};data.size=sizeof data;
    AcquireSRWLockShared(&policy_lock);
    data.count=policy.trace_count;data.guarded=policy.guarded;data.enabled=rotation_guard_enabled.load(std::memory_order_relaxed);
    std::memcpy(data.rows,policy.trace,sizeof data.rows);
    ReleaseSRWLockShared(&policy_lock);
    SIZE_T done=0;return WriteProcessMemory(GetCurrentProcess(),output,&data,sizeof data,&done)&&done==sizeof data?1:0;
}
NADSE_EXPORT uint32_t NADSE_SetRotationGuard49(uint32_t enabled) {
    rotation_guard_enabled.store(enabled?1:0,std::memory_order_relaxed);return 1;
}

NADSE_EXPORT uint32_t NADSE_EntryPositionStats50(NADSE_EntryPositionData* output) {
    AcquireSRWLockExclusive(&control_lock);struct Unlock {~Unlock(){ReleaseSRWLockExclusive(&control_lock);}} unlock;
    NADSE_EntryPositionData data{};data.size=sizeof data;data.enabled=entry_position_enabled.load(std::memory_order_relaxed);
    AcquireSRWLockShared(&policy_lock);
    data.writes=entry_position_writes;for(const auto& entry:entry_positions)if(entry.weapon)++data.remembered;
    ReleaseSRWLockShared(&policy_lock);
    SIZE_T done=0;return WriteProcessMemory(GetCurrentProcess(),output,&data,sizeof data,&done)&&done==sizeof data?1:0;
}
NADSE_EXPORT uint32_t NADSE_SetEntryPosition50(uint32_t enabled) {
    entry_position_enabled.store(enabled?1:0,std::memory_order_relaxed);return 1;
}

// Draw animation settings: duration 0 switches it off; drop and back are metres (0 to 1).
NADSE_EXPORT uint32_t NADSE_SetEntryAnimation50(uint32_t milliseconds,float drop,float back) {
    if(milliseconds>1000 || !std::isfinite(drop) || drop<0 || drop>1 || !std::isfinite(back) || back<0 || back>1)return 0;
    entry_animation_ms.store(milliseconds,std::memory_order_relaxed);
    entry_animation_drop.store(drop,std::memory_order_relaxed);entry_animation_back.store(back,std::memory_order_relaxed);return 1;
}
