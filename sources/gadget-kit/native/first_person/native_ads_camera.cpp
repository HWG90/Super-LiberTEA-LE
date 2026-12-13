// Native FPV is forwarded exactly. Qualified normal-camera eye correction only. No Unit writes.
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <intrin.h>
#include "native_memory.h"
#include <atomic>
#include <cstdint>
#include <cstring>
#include <cmath>
#include "native_ads_camera.h"
#include "free_aim_math.h"
#include "camera_correction.h"
#include "camera_handoff.h"
using Setter=void (*)(void*,uint32_t,const float*);
static SRWLOCK control_lock=SRWLOCK_INIT,policy_lock=SRWLOCK_INIT;
static std::atomic<Setter> original{nullptr};
static std::atomic<uint32_t> installed{0},armed{0},reserved{0},last_error{0};
static std::atomic<uint64_t> callback_generation{0};
static std::atomic<uint64_t> seen{0},forwarded{0},replaced{0},native6_forwarded{0},resets{0},return_address{0};
static uint64_t slot=0,slot_image=0,generation_counter=0,owned_generation=0,retired_generation=0;
static bool possible=false;
static constexpr uint32_t SETTER=0x2dd880,CALL=0x128ec65,GRAPH_GETTER=0x28d540;
enum Error:uint32_t {OK=0,INVALID_CONFIG=1,BUSY=2,READ_FAILED=3,IMAGE_MISMATCH=4,
    CODE_MISMATCH=5,API_MISMATCH=6,OWNER_MISMATCH=7,UNIT_MISMATCH=8,PIN_FAILED=9,
    SLOT_NOT_WRITABLE=10,CAS_MISMATCH=11,CAS_FAULT=12,CLEANUP_PENDING=13,
    POSE_INVALID=14,SPACE_INVALID=15,GRAPH_MISMATCH=16,TOKEN_MISMATCH=17,ON_FOOT_REQUIRED=18};
struct Policy {
    float side=0;
    uint32_t profile_remaining=0,profile_count=0;double profile_times[1000]{};
    CameraCorrection::State correction{};
    float last_relative[3]{};double last_relative_tick=0;bool relative_valid=false;
    LARGE_INTEGER profile_frequency{};bool presentation_enabled=false;float motion[6]{};uint32_t current_weapon=0;
    FreeAim::State free_aim{};uint64_t free_until=0,free_previous=0,free_applied=0,free_ads=0;uint32_t free_gate=0;
    uint64_t observe_until=0,observe_samples=0,observe_rejected=0;float observe_max_degrees=0;
    bool full_ads=false,shoulder=false,fire=false,kick_enabled=false,kick_fire_previous=false;
    float kick_angle=0;uint64_t kick_previous=0,kick_pulses=0,kick_frames=0;uint64_t free_measured=0;double free_total_us=0,free_max_us=0;
    NADSC_Config c{};uint64_t controller=0,descriptor=0,registry=0,units=0,generations=0;
    uint64_t body_object=0,camera_object=0,hashes=0,links=0,sampled_worlds=0;uint32_t count=0,head_node=0;
    uint64_t foot_instance=0,foot_graph=0,foot_array=0,foot_current=0,foot_definition=0;
    uint8_t descriptor_bytes[20]{};bool safe=false,fallback_safe=false,tracking=false,native6_seen=false;double previous=0,native6_at=0;
    float relative_head[3]{},blend=0,head_distance=0,last_dt=0;
    // Opt-in handoff eases (NADSC_SetHandoff49); zero keeps both cuts exact.
    float handoff_entry_ms=0,handoff_rotation_ms=0;
    CameraHandoff::Position entry{};CameraHandoff::Rotation turn{};CameraHandoff::Proof rotation_proof{};
    FreeAim::Q forwarded_q{};double forwarded_q_tick=0;bool forwarded_q_valid=false;
    uint64_t entry_started=0,entry_frames=0,entry_rejected=0,turn_started=0,turn_frames=0,turn_rejected=0;
    // The view the last native6 frame was rendered with (track_native_rotation).
    FreeAim::Q native_q{};double native_q_tick=0;bool native_q_valid=false;
    // Diagnostics: why native6 frames were not sampled, and how many native6
    // frames passed after the head camera before the first sampled one.
    uint32_t sample_reasons[8]{},entry_delay_frames=0,entry_last_delay=0,entry_max_delay=0;bool entry_waiting=false;
    // First native6 frame: [0] camera not linked yet, rig taken from the avatar; [1] camera linked, rig proof
    // incomplete; [2] no usable rig; [3] rig changed before use.
    uint32_t pending_paths[4]{};float turn_start_gap=0;
    // Exit hold (NADSC_SetCutHold50): the last native6 position argument, replayed for the normal4 frames on
    // which the camera is still linked to the first-person rig. Entry trace: the first native6 frames after
    // the head camera, read-only.
    bool hold_exit=false,last_native_valid=false;float last_native[4]{},last_head_world[3]{};
    // Eye hold (NADSC_SetCutHold50 bit 1): the offset from the head-camera eye to the native6 eye, in body-root
    // coordinates, taken as the native view drops and kept while the head camera stands in for it, so the
    // returning native view has almost nowhere to jump. Measured live, that return moved the eye 0.13 to 0.44 m.
    bool hold_eye=false,native_eye_valid=false,eye_delta_active=false;
    float native_eye[3]{},eye_delta[3]{};double native_eye_tick=0,eye_hold_started=0,eye_swap_tick=0;uint32_t control_mask=0,eye_hold_frames=0;
    // The wielded weapon as Lua sees it (NADSC_SetWeaponKey50), and the one the current native6 stretch
    // settled on. Each weapon's eye offset is remembered, so during a swap the held eye can glide to where
    // the incoming weapon's native view will put it (live, two weapons' eyes were 0.2 m apart).
    uint32_t weapon_key=0,native_weapon_key=0,stretch_key=0,stretch_key_frames=0,eye_glides=0;
    bool guard_only=false,guard_grace=false;double last_view_tick=0;uint32_t guard_grace_frames=0;
    // Aim-release anchor (NADSC_SetCutHold50 bit 2). Releasing aim makes the game replace the native view
    // with a normal one, and the kit needs two frames to bring the native view back; in those frames the
    // third-person weapon showed about 0.3 m from where the sights had been (live). While that gap lasts the
    // camera is placed so that weapon sits where this weapon's root was in the aimed native view.
    bool hold_seated=false,seated_now=false,anchor_ads=false,native_full_ads=false,ads_gap_active=false;double ads_gap_started=0;uint32_t ads_gap_frames=0,ads_learned=0;double last_native_tick=0;uint32_t exit_holds=0;
    uint32_t seated_frames=0,entry_trace_frame=0;FreeAim::Q seated_q{};bool seated_q_valid=false;uint32_t entry_trace_pad=0,entry_trace_count=0;NADSC_EntryTraceRow entry_trace[NADSC_ENTRY_TRACE_ROWS]{};
};
static Policy policy;
struct EyeMemory {uint32_t key=0;float delta[3]{};
    // Where this weapon's root sits in camera space (right, forward, up) while fully aiming, once it has
    // been seen unchanged for a few frames; and the candidate still being confirmed.
    bool ads_known=false;float ads[3]{},ads_candidate[3]{};uint32_t ads_frames=0;
    // The body node this weapon hangs from in the third-person view (its root has no offset from that node).
    // On the first frame after aim release the weapon's own matrix still holds its first-person place, while
    // the body's node is already where the weapon is about to be drawn.
    bool tpv_known=false;uint32_t tpv_node=0;};
static EyeMemory eye_memory[16];static uint32_t eye_memory_next=0; // policy_lock; kept across leases
static EyeMemory* eye_memory_find(uint32_t key) {
    if(key)for(auto& entry:eye_memory)if(entry.key==key)return &entry;
    return nullptr;
}
static EyeMemory* eye_memory_entry(uint32_t key) {
    if(!key)return nullptr;
    EyeMemory* entry=eye_memory_find(key);
    if(!entry){entry=&eye_memory[eye_memory_next++%16];*entry=EyeMemory{};entry->key=key;}
    return entry;
}
static void eye_memory_store(uint32_t key,const float* delta) {
    if(EyeMemory* entry=eye_memory_entry(key))std::memcpy(entry->delta,delta,12);
}
// A single bounded atomic snapshot keeps display diagnostics independent of
// the renderer's setter lock. Health and generation ownership stay separate.
struct Display {float blend=0,head_distance=0,last_dt=0;};
static Display display_cache; // control_lock only; never touched by callbacks.
static std::atomic<uint32_t> display_sequence{0};
static std::atomic<float> display_blend{0},display_head_distance{0},display_last_dt{0};
static_assert(std::atomic<float>::is_always_lock_free,"Camera diagnostics require lock-free floats");
static void publish_diagnostics(const Policy& p) {
    display_sequence.fetch_add(1,std::memory_order_seq_cst);
    display_blend.store(p.blend,std::memory_order_seq_cst);
    display_head_distance.store(p.head_distance,std::memory_order_seq_cst);
    display_last_dt.store(p.last_dt,std::memory_order_seq_cst);
    display_sequence.fetch_add(1,std::memory_order_seq_cst);
}
static void read_diagnostics(NADSC_Stats& s) {
    const uint32_t before=display_sequence.load(std::memory_order_seq_cst);
    if((before&1)==0) {
        const Display next{display_blend.load(std::memory_order_seq_cst),display_head_distance.load(std::memory_order_seq_cst),
            display_last_dt.load(std::memory_order_seq_cst)};
        if(before==display_sequence.load(std::memory_order_seq_cst))display_cache=next;
    }
    s.blend=display_cache.blend;s.head_distance=display_cache.head_distance;s.last_dt=display_cache.last_dt;
}
#if defined(NADSC_FIXTURE)
static Setter fixture_target=nullptr;
static uint32_t fixture_cas_calls=0,fixture_cas_fail_at=0,fixture_foreign_cas_at=0;
static uint64_t fixture_foreign_value=0;static double fixture_time=1000;
static uint64_t fixture_mutate_after_cas=0;static uint32_t fixture_mutation_value=0;
static uint64_t fixture_bridge_mutation=0;static uint32_t fixture_bridge_value=0;
static uint64_t fixture_before_commit_mutation=0;static uint32_t fixture_before_commit_value=0;
static uint64_t fixture_before_history_mutation=0;static uint32_t fixture_before_history_value=0;
static uint64_t fixture_registry_close_mutation=0;static uint32_t fixture_registry_close_value=0;
static uint64_t fixture_rpm_failure_at=0,fixture_rpm_failures=0;
static uint32_t fixture_rpm_failure_remaining=0;
static bool fixture_rpm_restore_readable=true;
static bool fixture_slot_unreadable=false,fixture_slot_readonly=false;
static HANDLE fixture_before_policy_reached=nullptr,fixture_continue_policy=nullptr;
static HANDLE fixture_begin_display_reached=nullptr,fixture_continue_begin=nullptr;
#endif
static double now() {
#if defined(NADSC_FIXTURE)
    return static_cast<double>(fixture_time);
#else
    // QPC provides sub-millisecond phase at high refresh rates; its frequency
    // is process-lifetime constant and is queried only once, never per frame.
    static const double ticks_per_ms=[](){LARGE_INTEGER frequency{};
        return QueryPerformanceFrequency(&frequency)&&frequency.QuadPart>0?static_cast<double>(frequency.QuadPart)/1000.0:0.0;}();
    LARGE_INTEGER sample{};
    return ticks_per_ms>0&&QueryPerformanceCounter(&sample)?static_cast<double>(sample.QuadPart)/ticks_per_ms
        :static_cast<double>(GetTickCount64());
#endif
}
// Fault evidence belongs to one explicit owner-data guard. Successful reads
// take the original RPM path; only an actual failure queries memory mappings.
// Optional history/code/diagnostic reads outside this scope cannot taint it.
struct OwnerReadProbe;
static thread_local OwnerReadProbe* owner_read_probe=nullptr;
struct OwnerReadProbe {
    OwnerReadProbe* previous;bool transport=false,unsafe=false;
    OwnerReadProbe():previous(owner_read_probe){owner_read_probe=this;}
    ~OwnerReadProbe(){owner_read_probe=previous;}
    OwnerReadProbe(const OwnerReadProbe&)=delete;
    OwnerReadProbe& operator=(const OwnerReadProbe&)=delete;
};
static bool readable_span(uint64_t at,size_t length) {
    const uint64_t end=at+length;uint64_t cursor=at;
    for(unsigned regions=0;cursor<end && regions<4;++regions) {
        MEMORY_BASIC_INFORMATION region{};
        if(VirtualQuery(reinterpret_cast<const void*>(cursor),&region,sizeof region)!=sizeof region
            || region.State!=MEM_COMMIT || (region.Protect&(PAGE_GUARD|PAGE_NOACCESS)))return false;
        const DWORD protection=region.Protect&0xff;
        if(protection!=PAGE_READONLY && protection!=PAGE_READWRITE && protection!=PAGE_WRITECOPY
            && protection!=PAGE_EXECUTE_READ && protection!=PAGE_EXECUTE_READWRITE && protection!=PAGE_EXECUTE_WRITECOPY)return false;
        const uint64_t base=reinterpret_cast<uint64_t>(region.BaseAddress),next=base+region.RegionSize;
        if(base>cursor || next<=cursor || next>0x800000000000ULL)return false;
        cursor=next<end?next:end;
    }
    return cursor==end;
}
static bool read(uint64_t at,void* out,size_t length) {
    if(at<65536 || at>=0x800000000000ULL || length==0 || length>4096 || at+length>=0x800000000000ULL) {
        if(owner_read_probe)owner_read_probe->unsafe=true;return false;
    }
#if defined(NADSC_FIXTURE)
    // Real OS failure on a private fixture data page, never the game/stack.
    DWORD fixture_old_protection=0;
    const bool fixture_fault=fixture_rpm_failure_remaining && at==fixture_rpm_failure_at;
    const bool fixture_protected=fixture_fault && (--fixture_rpm_failure_remaining,
        VirtualProtect(reinterpret_cast<void*>(at),length,PAGE_NOACCESS,&fixture_old_protection)!=0);
#endif
    SIZE_T actual=0;
    const bool complete=ReadProcessMemory(GetCurrentProcess(),reinterpret_cast<const void*>(at),out,length,&actual)!=0 && actual==length;
#if defined(NADSC_FIXTURE)
    if(fixture_protected) {
        if(!complete)++fixture_rpm_failures;
        if(fixture_rpm_restore_readable) {DWORD ignored=0;VirtualProtect(reinterpret_cast<void*>(at),length,fixture_old_protection,&ignored);}
    }
#endif
    if(complete)return true;
    if(owner_read_probe) {
        if(readable_span(at,length))owner_read_probe->transport=true;
        else owner_read_probe->unsafe=true;
    }
    return false;
}
template<class T> static bool value(uint64_t at,T& out) {return read(at,&out,sizeof out);}
static bool pointer(uint64_t at,uint64_t& out) {
    if(!value(at,out))return false;
    if(out>=65536 && out<0x800000000000ULL)return true;
    if(owner_read_probe)owner_read_probe->unsafe=true;return false;
}
static void error(uint32_t code) {last_error.store(code,std::memory_order_release);}
static uint32_t reject(uint32_t code) {error(code);return 0;}
static bool image(uint64_t base,uint32_t stamp,uint32_t length) {
    IMAGE_DOS_HEADER dos{};IMAGE_NT_HEADERS64 nt{};
    return read(base,&dos,sizeof dos) && dos.e_magic==IMAGE_DOS_SIGNATURE && dos.e_lfanew>=64 && dos.e_lfanew<=4096
        && read(base+dos.e_lfanew,&nt,sizeof nt) && nt.Signature==IMAGE_NT_SIGNATURE
        && nt.FileHeader.Machine==IMAGE_FILE_MACHINE_AMD64 && nt.OptionalHeader.Magic==IMAGE_NT_OPTIONAL_HDR64_MAGIC
        && (stamp==0||nt.FileHeader.TimeDateStamp==stamp)/*any build when 0: every address is proven by its own bytes*/
        && (length==0?nt.OptionalHeader.SizeOfImage>=0x1000000:nt.OptionalHeader.SizeOfImage==length);
}
static bool bytes(uint64_t at,const char* hex) {
    uint8_t actual[64]{};const size_t count=std::strlen(hex)/2;
    if(!count || count>sizeof actual || !read(at,actual,count))return false;
    for(size_t i=0;i<count;++i) {
        auto digit=[](char c)->uint8_t{return static_cast<uint8_t>(c<='9'?c-'0':c-'a'+10);};
        if(actual[i]!=static_cast<uint8_t>((digit(hex[i*2])<<4)|digit(hex[i*2+1])))return false;
    }return true;
}
static bool executable(uint64_t at) {
    MEMORY_BASIC_INFORMATION r{};
    if(VirtualQuery(reinterpret_cast<const void*>(at),&r,sizeof r)!=sizeof r || r.State!=MEM_COMMIT || !pe_section_mapping(r))return false;
    return r.Protect==PAGE_EXECUTE_READ || r.Protect==PAGE_EXECUTE_READWRITE || r.Protect==PAGE_EXECUTE_WRITECOPY;
}
static bool finite3(const float* p) {return std::isfinite(p[0]) && std::isfinite(p[1]) && std::isfinite(p[2]);}
static float distance(const float* a,const float* b) {
    const float x=a[0]-b[0],y=a[1]-b[1],z=a[2]-b[2];return std::sqrt(x*x+y*y+z*z);
}
static bool orthonormal(const float* right,const float* forward,const float* up) {
    if(!finite3(right) || !finite3(forward) || !finite3(up))return false;
    auto dot=[](const float* a,const float* b){return a[0]*b[0]+a[1]*b[1]+a[2]*b[2];};
    const float cross[3]{right[1]*forward[2]-right[2]*forward[1],right[2]*forward[0]-right[0]*forward[2],right[0]*forward[1]-right[1]*forward[0]};
    return std::fabs(dot(right,right)-1)<.02f && std::fabs(dot(forward,forward)-1)<.02f && std::fabs(dot(up,up)-1)<.02f
        && std::fabs(dot(right,forward))<.02f && std::fabs(dot(right,up))<.02f && std::fabs(dot(forward,up))<.02f
        && dot(cross,up)>.98f;
}
static bool resolve(const Policy& p,uint32_t ref,uint64_t& object,uint32_t capacity=0) {
    const uint32_t index=ref&0x3fffff;uint8_t first=0,last=0;uint64_t again=0;
    return (capacity || value(p.registry+0x98,capacity)) && capacity>0 && capacity<=0x400000 && index<capacity
        && value(p.generations+index,first) && first==static_cast<uint8_t>(ref>>22)
        && pointer(p.units+static_cast<uint64_t>(index)*8,object)
        && value(p.generations+index,last) && last==first
        && pointer(p.units+static_cast<uint64_t>(index)*8,again) && again==object;
}
struct RegistryBlock {uint64_t units,padding;uint32_t capacity,padding2;uint64_t generations;};
static_assert(sizeof(RegistryBlock)==32,"registry read span");
static bool registry_block(uint64_t registry,RegistryBlock& b) {
    return read(registry+0x88,&b,sizeof b) && b.units>=65536 && b.units<0x800000000000ULL
        && b.generations>=65536 && b.generations<0x800000000000ULL && b.capacity>0 && b.capacity<=0x400000;
}
static bool owner(Policy& p,bool capture) {
    const auto& c=p.c;uint64_t ctx=0,camera=0,avatar_owner=0,controller=0,descriptor=0,registry=0,units=0,generations=0;
    uint32_t count=0,camera_unit=0;uint8_t d[20]{},flags[24]{},controls[6]{},context[12]{};RegistryBlock block{};
    if(!pointer(c.game+0x300be00,ctx) || ctx!=c.context || !read(ctx,context,sizeof context)
        || (std::memcpy(&camera,context,8),camera!=c.camera)
        || (std::memcpy(&camera_unit,context+8,4),camera_unit!=c.camera_unit)
        || !pointer(c.game+0x2ec5180,avatar_owner) || avatar_owner!=c.avatar_owner
        || !pointer(c.game+0x301c108,controller) || !read(controller,controls,6)
        || !value(avatar_owner+0x6C,count) || count==0 || count>8 || c.avatar_index>=count
        || !pointer(avatar_owner+0x110+static_cast<uint64_t>(c.avatar_index)*8,descriptor) || !read(descriptor,d,20)
        || !read(avatar_owner+0x53e8c0+static_cast<uint64_t>(c.avatar_index)*0x1278,flags,24)
        || !pointer(c.exe+0x1ac08b8,registry) || !registry_block(registry,block))return false;
    units=block.units;generations=block.generations;
    uint32_t avatar=0,body=0,mask=0;std::memcpy(&avatar,d+8,4);std::memcpy(&body,d+12,4);std::memcpy(&mask,controls,4);
    p.control_mask=mask;
    if(avatar!=c.avatar || body!=c.body)return false;
    if(capture) {p.controller=controller;p.descriptor=descriptor;p.registry=registry;p.units=units;p.generations=generations;std::memcpy(p.descriptor_bytes,d,20);}
    else if(controller!=p.controller || descriptor!=p.descriptor || registry!=p.registry || units!=p.units
        || generations!=p.generations || std::memcmp(d,p.descriptor_bytes,20)!=0)return false;
    uint64_t body_object=0,camera_object=0;
    if(!resolve(p,c.body,body_object,block.capacity) || !resolve(p,c.camera_unit,camera_object,block.capacity))return false;
#if defined(NADSC_FIXTURE)
    if(fixture_registry_close_mutation) {std::memcpy(reinterpret_cast<void*>(fixture_registry_close_mutation),&fixture_registry_close_value,4);fixture_registry_close_mutation=0;}
#endif
    // Both references used the single bounded header read. Close that header
    // after their generation/object double-checks; never reuse a changed bound.
    RegistryBlock closing{};
    if(!registry_block(registry,closing) || closing.units!=block.units || closing.generations!=block.generations || closing.capacity!=block.capacity)return false;
    if(capture) {p.body_object=body_object;p.camera_object=camera_object;}
    else if(body_object!=p.body_object || camera_object!=p.camera_object)return false;
    // Arming retains the original mask0/2 gate. The captured on-foot vault
    // uses exact mask0x20 with normal4, so only an existing stable camera lease
    // may anchor that fallback after its on-foot and world-space checks pass.
    p.fire=(flags[12]&0x40)!=0;p.full_ads=controls[4]!=0;p.shoulder=!p.full_ads&&(flags[10]&4)!=0&&(flags[15]&32)!=0;
    const bool seated=(flags[14]&4)!=0,available=controls[5]==0 && !seated;
    p.safe=(mask==0 || mask==2) && available;
    p.fallback_safe=(mask==0 || mask==2 || mask==0x20) && available;
    // Seated interactions (turning a valve): the game takes the camera for itself and swung it 68 degrees up
    // into the sky (live). With NADSC_SetCutHold50 bit 3 the already-owned head camera stays, as long as no
    // action mask or guard objects. It never arms a lease: p.safe keeps its exclusion.
    p.seated_now=seated;
    if(p.hold_seated && seated && mask==0 && controls[5]==0)p.fallback_safe=true;
    // The controller guard (byte 5) is raised for a frame or two when, for one, an expendable launcher
    // fires. Refusing the already-owned head camera on those frames showed the raw third-person camera
    // 2.7 m behind the player (live). A guard that is the only objection is tolerated for GUARD_GRACE_MS
    // after the last ordinary first-person frame; a guard that stays keeps its old meaning.
    // Only with no action mask at all: a guarded vault or swap keeps its exclusion.
    p.guard_only=mask==0 && controls[5]!=0 && (flags[14]&4)==0;
    return true;
}
// Only this guard can translate an observed transport failure into code3.
// Semantic identity mismatches and invalid/unreadable address spans stay unsafe.
static uint32_t owner_status(Policy& p,bool capture) {
    OwnerReadProbe probe;
    if(owner(p,capture))return OK;
    return probe.transport && !probe.unsafe?READ_FAILED:OWNER_MISMATCH;
}
static bool top(Policy& p,uint32_t& kind) {
    uint32_t ring[2]{},r[4]{};
    if(!read(p.c.context+0x1F8,ring,sizeof ring) || ring[0]>=32 || ring[1]>=32)return false;
    const uint32_t head=ring[0],tail=ring[1];
    const uint64_t at=head==tail?p.c.context+0x1F00:p.c.context+0x200+((tail+31)%32)*0xE8;
    if(!read(at,r,16) || r[1]!=p.c.avatar)return false;kind=r[0]&0xffff;if(kind==6)p.current_weapon=r[2];
    return kind!=6 || (head!=tail && r[3]==p.c.body);
}
static bool graph(Policy& p,bool capture) {
    uint64_t vt=0,getter=0,hashes=0,links=0;uint32_t count=0;uint8_t header[56]{};
    if(!pointer(p.body_object,vt) || !pointer(vt+0xE8,getter) || getter!=p.c.exe+GRAPH_GETTER
        || !bytes(getter,"488d4160c3") || !read(p.body_object+0x70,header,sizeof header))return false;
    std::memcpy(&count,header,4);std::memcpy(&links,header+0x28,8);std::memcpy(&hashes,header+0x30,8);
    if(count==0 || count>512 || links<65536 || links>=0x800000000000ULL || hashes<65536 || hashes>=0x800000000000ULL)return false;
#if !defined(NADSC_FIXTURE)
    if(!executable(getter))return false;
#endif
    if(capture) {
        uint32_t found=UINT32_MAX;
        for(uint32_t i=0;i<count;++i) {uint32_t h=0;if(!value(hashes+static_cast<uint64_t>(i)*4,h))return false;
            if(h==0x8C5570C9) {if(found!=UINT32_MAX)return false;found=i;}}
        if(found==UINT32_MAX)return false;p.hashes=hashes;p.links=links;p.count=count;p.head_node=found;
    } else if(hashes!=p.hashes || links!=p.links || count!=p.count)return false;
    uint32_t head_hash=0,link=0,parent_hash=0;const uint64_t offset=static_cast<uint64_t>(p.head_node)*4;
    if(!value(hashes+offset,head_hash) || head_hash!=0x8C5570C9 || !value(links+offset,link)
        || (link&0xffff)!=1 || (link>>16)>=count || !value(hashes+static_cast<uint64_t>(link>>16)*4,parent_hash)
        || parent_hash!=0xE9ECCA21)return false;
    return true;
}
static bool points(Policy& p,float* root,float* head,float* root_basis=nullptr) {
    float matrix[16]{};uint64_t matrices=0;if(!graph(p,false) || !pointer(p.body_object+0x88,matrices)
        || !read(matrices,matrix,64) || !read(matrices+static_cast<uint64_t>(p.head_node)*0x40+0x30,head,12)
        || !orthonormal(matrix,matrix+4,matrix+8) || !finite3(matrix+12) || !finite3(head))return false;
    p.sampled_worlds=matrices;std::memcpy(root,matrix+12,12);
    if(root_basis)for(unsigned i=0;i<3;++i)std::memcpy(root_basis+i*3,matrix+i*4,12);
    p.head_distance=distance(root,head);return std::isfinite(p.head_distance) && p.head_distance>=.05f && p.head_distance<=3.0f;
}
// Positive current-build on-foot state, rather than an inferred death bit.
// Bridge state3 additionally requires the actual combat role and ship scene;
// ordinary ship role4 never gains a head-camera exception.
// The native state getter maps resource-relative state pointers to indices.
static bool on_foot(Policy& p) {
    uint64_t vt=0,getter=0,resource=0,instance=0,g=0,array=0,current=0;
    uint32_t layers=0,table_offset=0,layer_offset=0,count=0,state_offset=0;
    if(!pointer(p.body_object,vt) || !pointer(vt+0x1B0,getter) || getter!=p.c.exe+0x28d690
        || !bytes(getter,"488b8178010000c3") || !value(p.body_object+0x358,resource) || resource!=0x4D1C334D294DFA97ULL
        || !pointer(p.body_object+0x178,instance) || !pointer(instance+0x28,g) || !value(g+4,layers) || layers!=31
        || !value(g+8,table_offset) || table_offset<12 || table_offset>0x10000)return false;
    const uint64_t table=g+table_offset;
    if(!value(table+4+13*4,layer_offset) || layer_offset<12 || layer_offset>0x1000000)return false;
    const uint64_t definition=table+layer_offset;
    if(!value(definition+8,count) || count<=36 || count>2048 || !value(definition+12+36*4,state_offset)
        || state_offset<12 || state_offset>0x1000000 || !pointer(instance+0x50,array)
        || !pointer(array+13*8,current))return false;
    uint32_t state=36,role=0;uint64_t settings=0;
    const uint64_t role_address=p.c.avatar_owner+0x53e8c0+static_cast<uint64_t>(p.c.avatar_index)*0x1278;
    if(current!=definition+state_offset) {
        state=3;
        uint32_t scene=0;
        if(!value(definition+12+3*4,state_offset) || state_offset<12 || state_offset>0x1000000
            || current!=definition+state_offset || !value(role_address,role) || (role&6)!=2
            || !pointer(p.c.game+0x2ec4730,settings) || !value(settings+0xae30c,scene) || scene!=3)return false;
    }
    // Match the native first-index lookup even when resources alias states.
    uint32_t prefix[37]{};
    if(!read(definition+12,prefix,(state+1)*sizeof(uint32_t)) || prefix[state]!=state_offset)return false;
    for(uint32_t i=0;i<state;++i)if(prefix[i]<12 || prefix[i]>0x1000000 || prefix[i]==state_offset)return false;
#if defined(NADSC_FIXTURE)
    if(state==3 && fixture_bridge_mutation) {
        std::memcpy(reinterpret_cast<void*>(fixture_bridge_mutation),&fixture_bridge_value,4);fixture_bridge_mutation=0;
    }
#endif
    uint64_t again=0;uint32_t check=0;
    const bool stable=pointer(p.body_object+0x178,again) && again==instance && pointer(instance+0x28,again) && again==g
        && pointer(instance+0x50,again) && again==array && pointer(array+13*8,again) && again==current
        && value(g+4,check) && check==layers && value(g+8,check) && check==table_offset
        && value(table+4+13*4,check) && check==layer_offset && value(definition+8,check) && check==count
        && value(definition+12+static_cast<uint64_t>(state)*4,check) && check==state_offset;
    if(!stable)return false;
    p.foot_instance=instance;p.foot_graph=g;p.foot_array=array;p.foot_current=current;p.foot_definition=definition;
    if(state==36)return true;
    // The bridge exception is live state, never a cached mod toggle. Recheck
    // the role, scene owner and current body generation before substituting.
    uint32_t current_role=0,scene=0;uint64_t current_resource=0;
    return value(role_address,current_role) && current_role==role
        && pointer(p.c.game+0x2ec4730,again) && again==settings && value(settings+0xae30c,scene) && scene==3
        && pointer(p.c.exe+0x1ac08b8,again) && again==p.registry
        && resolve(p,p.c.body,again) && again==p.body_object
        && value(p.body_object+0x358,current_resource) && current_resource==resource;
}
// Local/world coincidence is mandatory: native kind6 uses another parent space.
static bool unparented(const Policy& p) {
    uint64_t parent=1,g=0,locals=0,worlds=0;uint32_t index=0,count=0;float a[3]{},b[3]{};
    if(!value(p.camera_object+0x1D0,parent) || parent!=0 || !pointer(p.c.camera+0x18,g) || g!=p.camera_object+0x60
        || !value(p.c.camera+0x20,index) || !value(g+0x10,count) || count==0 || count>512 || index>=count
        || !pointer(g+0x20,locals) || !pointer(g+0x28,worlds)
        || !read(locals+static_cast<uint64_t>(index)*0x40+0x24,a,12)
        || !read(worlds+static_cast<uint64_t>(index)*0x40+0x30,b,12) || !finite3(a) || !finite3(b))return false;
    return distance(a,b)<=.01f;
}
static bool held_axes(FreeAim::Q q,float* forward,float* up) {
    const float y[3]{0,1,0},z[3]{0,0,1};FreeAim::rotate(q,y,forward);FreeAim::rotate(q,z,up);
    return finite3(forward) && finite3(up);
}
static bool basis(const Policy& p,float* forward,float* up) {
    float frame[11]{};
    if(!read(p.c.context+0x0C,frame,sizeof frame))return false;
    std::memcpy(forward,frame+4,12);std::memcpy(up,frame+8,12);
    return orthonormal(frame,forward,up);
}
static void reset(Policy& p,bool keep_native6=false) {
    p.tracking=false;p.blend=0;p.last_dt=0;p.forwarded_q_valid=false;
    if(!keep_native6){p.native6_seen=false;p.correction.reset();p.relative_valid=false;p.entry.reset();p.turn.reset();p.native_q_valid=false;p.entry_waiting=false;
        p.native_eye_valid=false;p.eye_delta_active=false;}
    resets.fetch_add(1,std::memory_order_relaxed);
}
static bool writable_slot(uint64_t at,uint64_t exe) {
    if((at&7)!=0)return false;
#if defined(NADSC_FIXTURE)
    if(fixture_slot_readonly)return false;(void)exe;
#endif
    MEMORY_BASIC_INFORMATION r{};
    if(VirtualQuery(reinterpret_cast<const void*>(at),&r,sizeof r)!=sizeof r || r.State!=MEM_COMMIT || !writable_pe_protection(r.Protect)
        || at+8>reinterpret_cast<uint64_t>(r.BaseAddress)+r.RegionSize)return false;
#if !defined(NADSC_FIXTURE)
    return pe_section_mapping(r) && reinterpret_cast<uint64_t>(r.AllocationBase)==exe;
#else
    return r.Type==MEM_PRIVATE;
#endif
}
static bool slot_read(uint64_t at,uint64_t& out) {
#if defined(NADSC_FIXTURE)
    if(fixture_slot_unreadable)return false;
#endif
    return value(at,out);
}
static bool cas(uint64_t expected,uint64_t desired,uint64_t& observed) {
#if defined(NADSC_FIXTURE)
    if(++fixture_cas_calls==fixture_cas_fail_at)return false;
    if(fixture_cas_calls==fixture_foreign_cas_at)InterlockedExchangePointer(reinterpret_cast<PVOID volatile*>(slot),reinterpret_cast<void*>(fixture_foreign_value));
#endif
    __try {observed=reinterpret_cast<uint64_t>(InterlockedCompareExchangePointer(reinterpret_cast<PVOID volatile*>(slot),
        reinterpret_cast<void*>(desired),reinterpret_cast<void*>(expected)));
#if defined(NADSC_FIXTURE)
        if(fixture_mutate_after_cas)std::memcpy(reinterpret_cast<void*>(fixture_mutate_after_cas),&fixture_mutation_value,4);
#endif
        return true;
    } __except(EXCEPTION_EXECUTE_HANDLER) {return false;}
}
static uint64_t callback();
static bool dispatch_owned(const Policy& p) {
    uint64_t root=0,api=0,target=0;
    return pointer(p.c.game+0x2ec46e0,root) && pointer(root+0x20,api) && api+0x20==slot
        && slot_read(slot,target) && target==callback();
}
// The game consumes quaternion(native+64) at CameraAPI+28. This helper observes
// the current parent read-only; it never edits caller scratch, Units, context,
// input, weapon, muzzle, aim target or projectiles. No extra callback is installed.
// Read the actual external camera parent in the current rig pose. Camera world
// readback can still belong to the preceding frame at this pre-setter stage.
struct ParentProof {uint64_t parent=0,poses=0,links=0,hashes=0,parent_links=0;uint32_t ref=0,link=0;};
static bool parent_current(const Policy& p,const ParentProof& proof) {
    uint64_t again=0;uint32_t check=0;
    return value(p.c.camera+0x20,check)&&check==0
        &&pointer(p.camera_object+0x98,again)&&again==proof.links
        &&value(proof.parent+0x70,check)&&check==63
        &&pointer(p.camera_object+0x1D0,again)&&again==proof.parent
        &&pointer(p.camera_object+0x78,again)&&again==proof.poses
        &&value(proof.links,check)&&check==proof.link
        &&value(p.c.avatar_owner+0x53e9f8+static_cast<uint64_t>(p.c.avatar_index)*0x1278,check)&&check==proof.ref
        &&resolve(p,proof.ref,again)&&again==proof.parent
        &&pointer(proof.parent+0x88,again)&&again==proof.poses
        &&pointer(proof.parent+0x98,again)&&again==proof.parent_links
        &&pointer(proof.parent+0xA0,again)&&again==proof.hashes
        &&value(proof.hashes+50*4,check)&&check==0x60ED8C39
        &&value(proof.parent_links+50*4,check)&&check==0x40001;
}
static bool direct_camera_parent(Policy& p,FreeAim::Q& out,float* position=nullptr,ParentProof* proof=nullptr,float* matrix_basis=nullptr) {
    uint64_t links=0,parent=0,expected=0,poses=0,external=0,hashes=0,parent_links=0;
    uint32_t link=0,ref=0,count=0,hash=0,parent_link=0,index=0;uint8_t header[56]{};
    if(!value(p.c.camera+0x20,index)||index!=0
       ||!pointer(p.camera_object+0x98,links)||!value(links,link)||link!=0x00320002
       ||!pointer(p.camera_object+0x1D0,parent)
       ||!value(p.c.avatar_owner+0x53e9f8+static_cast<uint64_t>(p.c.avatar_index)*0x1278,ref)
       ||!resolve(p,ref,expected)||expected!=parent
       ||!read(parent+0x70,header,sizeof header))return false;
    std::memcpy(&count,header,4);std::memcpy(&poses,header+0x18,8);
    std::memcpy(&parent_links,header+0x28,8);std::memcpy(&hashes,header+0x30,8);
    if(count!=63 || hashes<65536 || hashes>=0x800000000000ULL || parent_links<65536 || parent_links>=0x800000000000ULL
       || poses<65536 || poses>=0x800000000000ULL || !value(hashes+50*4,hash)||hash!=0x60ED8C39
       ||!value(parent_links+50*4,parent_link)||parent_link!=0x40001
       ||!pointer(p.camera_object+0x78,external)||external!=poses)return false;
    float matrix[16]{};
    if(!read(poses+50*64,matrix,64) || !finite3(matrix+12))return false;
    if(matrix_basis) {
        if(!orthonormal(matrix,matrix+4,matrix+8))return false;
        for(unsigned axis=0;axis<3;++axis)std::memcpy(matrix_basis+axis*3,matrix+axis*4,12);
    }else if(!FreeAim::matrix_q(matrix,out))return false;
    if(position)std::memcpy(position,matrix+12,12);
    const ParentProof sampled{parent,poses,links,hashes,parent_links,ref,link};
    if(proof){*proof=sampled;return true;} // caller closes after its remaining sampled reads
    return parent_current(p,sampled);
}
// The first native6 frame after the head camera reaches this setter before the
// camera's link to the first-person rig is complete, so the strict proof above
// cannot pass on it. The rig the frame will render under is still identifiable:
// the camera's own parent when already linked, else the avatar's rig reference.
// It must be the 63-node rig with the proven camera node 50. Used only to ease
// the eye on that single frame; never for history.
struct PendingParent {uint64_t parent=0,poses=0;uint32_t path=2;};
static bool pending_camera_parent(Policy& p,float* position,float* matrix_basis,PendingParent& out) {
    uint64_t parent=0,poses=0,hashes=0,parent_links=0;uint32_t count=0,hash=0,parent_link=0,index=0,ref=0;uint8_t header[56]{};
    out=PendingParent{};
    if(!value(p.c.camera+0x20,index)||index!=0||!value(p.camera_object+0x1D0,parent))return false;
    uint32_t path=1;
    if(parent==0) {path=0;
        if(!value(p.c.avatar_owner+0x53e9f8+static_cast<uint64_t>(p.c.avatar_index)*0x1278,ref)||!resolve(p,ref,parent))return false;
    }else if(parent<65536||parent>=0x800000000000ULL)return false;
    if(!read(parent+0x70,header,sizeof header))return false;
    std::memcpy(&count,header,4);std::memcpy(&poses,header+0x18,8);
    std::memcpy(&parent_links,header+0x28,8);std::memcpy(&hashes,header+0x30,8);
    float matrix[16]{};
    if(count!=63 || hashes<65536 || hashes>=0x800000000000ULL || parent_links<65536 || parent_links>=0x800000000000ULL
       || poses<65536 || poses>=0x800000000000ULL || !value(hashes+50*4,hash)||hash!=0x60ED8C39
       ||!value(parent_links+50*4,parent_link)||parent_link!=0x40001
       ||!read(poses+50*64,matrix,64)||!finite3(matrix+12)||!orthonormal(matrix,matrix+4,matrix+8))return false;
    for(unsigned axis=0;axis<3;++axis)std::memcpy(matrix_basis+axis*3,matrix+axis*4,12);
    std::memcpy(position,matrix+12,12);out=PendingParent{parent,poses,path};return true;
}
// The wielded weapon's root world position, through the generation-checked unit registry. Read-only.
static bool weapon_position(Policy& p,uint32_t ref,float* position) {
    uint64_t object=0,worlds=0;
    if(!ref || ref==UINT32_MAX || ref==p.c.body || ref==p.c.camera_unit || !resolve(p,ref,object)
        || !pointer(object+0x88,worlds) || !read(worlds+0x30,position,12) || !finite3(position))return false;
    uint64_t again=0;return resolve(p,ref,again) && again==object;
}
// Which body node the weapon is linked to while the third-person body holds it. Read-only.
static bool weapon_body_node(Policy& p,uint32_t ref,uint32_t& node) {
    uint64_t object=0,parent=0,links=0,again=0;uint32_t link=0;
    if(!ref || ref==UINT32_MAX || !resolve(p,ref,object) || !value(object+0x1D0,parent) || parent!=p.body_object
        || !pointer(object+0x98,links) || !value(links,link) || (link&0xffff)!=2 || (link>>16)>=p.count)return false;
    node=link>>16;return resolve(p,ref,again) && again==object;
}
// Where the weapon is about to be drawn in the third-person view: its body node when known, else its own matrix.
static bool anchor_source(Policy& p,const EyeMemory& known,uint32_t ref,float* position) {
    if(known.tpv_known && known.tpv_node<p.count) {
        uint64_t matrices=0;
        if(pointer(p.body_object+0x88,matrices) && matrices==p.sampled_worlds
            && read(matrices+static_cast<uint64_t>(known.tpv_node)*0x40+0x30,position,12) && finite3(position))return true;
    }
    return weapon_position(p,ref,position);
}
// Read-only native6 reference. The FP parent is current-generation proven;
// the pre-setter camera world matrix is deliberately never used as history.
// Returns an explicit fault only for loss of the lease owner/dispatch. Unsupported or
// changing parent/request spaces merely discard optional positional history.
// reason: 1 input/root read, 2 parent proof, 3 owner, 4 unsafe mask, 5 request, 6 weapon/ADS changed, 7 late parent/root change.
struct NativeSample {bool valid=false,allow_pending=false,pending=false;uint32_t reason=0;float relative[3]{},root[16]{},parent_position[3]{},parent_basis[9]{};};
static uint32_t remember_native(Policy& p,const float* native,double tick,bool capture=true,NativeSample* sample=nullptr) {
    FreeAim::Q parent{};float parent_position[3]{},local[3]{},root[16]{},parent_basis[9]{};uint64_t matrices=0;ParentProof proof{};
    const uint32_t weapon=p.current_weapon;uint8_t full_ads=0;
    const bool inputs=capture && value(p.controller+4,full_ads)
        && read(reinterpret_cast<uint64_t>(native),local,12) && finite3(local)
        && pointer(p.body_object+0x88,matrices) && read(matrices,root,64)
        && orthonormal(root,root+4,root+8) && finite3(root+12);
    bool sampled=inputs && direct_camera_parent(p,parent,parent_position,&proof,parent_basis);
    PendingParent pending{};bool use_pending=false;
    if(inputs && !sampled && sample && sample->allow_pending) {
        use_pending=sampled=pending_camera_parent(p,parent_position,parent_basis,pending);
        ++p.pending_paths[pending.path&3];
    }
    if(sample)sample->reason=!inputs?1:!sampled?2:0;
#if defined(NADSC_FIXTURE)
    if(fixture_before_history_mutation) {std::memcpy(reinterpret_cast<void*>(fixture_before_history_mutation),&fixture_before_history_value,4);fixture_before_history_mutation=0;}
#endif
    // Read-only sample addresses belong to this lease but may have retired.
    // Nothing is admitted until a single complete fresh owner/dispatch proof;
    // passive owner-loss health is retained even when optional sampling fails.
    const uint32_t ownership=owner_status(p,false);
    if(ownership!=OK || !dispatch_owned(p)) {p.correction.reset();if(sample)sample->reason=3;return ownership!=OK?ownership:OWNER_MISMATCH;}
    uint64_t again=0;uint32_t kind=0;
    if(sample && !sample->reason) {
        if(!p.safe)sample->reason=4;
        else if(!top(p,kind) || kind!=6)sample->reason=5;
        else if(p.current_weapon!=weapon || p.full_ads!=(full_ads!=0))sample->reason=6;
        else if(!pointer(p.body_object+0x88,again) || again!=matrices)sample->reason=7;
        else if(!use_pending && !parent_current(p,proof))sample->reason=7;
    }
    if(use_pending) {
        // Close the single-frame rig read: same rig, same pose table, same node.
        PendingParent closing{};float ignored_position[3]{},ignored_basis[9]{};
        const bool same=pending_camera_parent(p,ignored_position,ignored_basis,closing) && closing.parent==pending.parent && closing.poses==pending.poses;
        if(!same){++p.pending_paths[3];if(!sample->reason)sample->reason=7;}
        if(!same || !p.safe || !top(p,kind) || kind!=6 || p.current_weapon!=weapon || p.full_ads!=(full_ads!=0)
            || !pointer(p.body_object+0x88,again) || again!=matrices) {p.correction.reset();return OK;}
        float offset[3]{},relative[3]{};
        for(unsigned component=0;component<3;++component)for(unsigned axis=0;axis<3;++axis)
            offset[component]+=local[axis]*parent_basis[axis*3+component];
        for(unsigned axis=0;axis<3;++axis)for(unsigned component=0;component<3;++component)
            relative[axis]+=(parent_position[component]+offset[component]-root[12+component])*root[axis*4+component];
        // No history is recorded from an unproven link.
        p.correction.reset();
        if(CameraCorrection::finite_relative(relative)) {
            sample->valid=sample->pending=true;std::memcpy(sample->relative,relative,12);std::memcpy(sample->root,root,64);
            std::memcpy(sample->parent_position,parent_position,12);std::memcpy(sample->parent_basis,parent_basis,36);
        }
        return OK;
    }
    if(!sampled || !p.safe || !top(p,kind) || kind!=6 || p.current_weapon!=weapon || p.full_ads!=(full_ads!=0)
        || !pointer(p.body_object+0x88,again) || again!=matrices || !parent_current(p,proof)) {p.correction.reset();return OK;}
    float offset[3]{},relative[3]{};
    for(unsigned component=0;component<3;++component)for(unsigned axis=0;axis<3;++axis)
        offset[component]+=local[axis]*parent_basis[axis*3+component];
    for(unsigned axis=0;axis<3;++axis)for(unsigned component=0;component<3;++component)
        relative[axis]+=(parent_position[component]+offset[component]-root[12+component])*root[axis*4+component];
    std::memcpy(p.native_eye,relative,12);p.native_eye_tick=tick;p.native_eye_valid=CameraCorrection::finite_relative(relative);
    if(sample && p.correction.remember(relative,p.current_weapon,tick)) {
        sample->valid=true;std::memcpy(sample->relative,relative,12);std::memcpy(sample->root,root,64);
        std::memcpy(sample->parent_position,parent_position,12);std::memcpy(sample->parent_basis,parent_basis,36);
    }else if(!sample)p.correction.remember(relative,p.current_weapon,tick);
    return OK;
}
// Eye ease into native6. The sample was closed by remember_native's complete
// owner/dispatch/request/parent proof on this callback. The eased body-root
// position is expressed back in the proven parent's space; full ADS, a missing
// sample and a target more than a metre away keep the game's frame exact.
static bool ease_native_entry(Policy& p,const NativeSample& sample,const float* native,double tick,bool from_head,const float* head_relative,float* adjusted) {
    if(p.handoff_entry_ms<=0 || !sample.valid || p.full_ads) {
        if(p.entry.active()||from_head)++p.entry_rejected;
        p.entry.reset();return false;
    }
    if(from_head) {if(p.entry.begin(head_relative,tick,p.handoff_entry_ms))++p.entry_started;else ++p.entry_rejected;}
    if(!p.entry.active())return false;
    float presented[3]{},world[3]{},local[3]{};
    if(!p.entry.apply(sample.relative,tick,p.c.max_gap_ms,presented))return false;
    for(unsigned component=0;component<3;++component) {world[component]=sample.root[12+component];
        for(unsigned axis=0;axis<3;++axis)world[component]+=presented[axis]*sample.root[axis*4+component];}
    for(unsigned axis=0;axis<3;++axis)for(unsigned component=0;component<3;++component)
        local[axis]+=(world[component]-sample.parent_position[component])*sample.parent_basis[axis*3+component];
    if(!read(reinterpret_cast<uint64_t>(native),adjusted,16) || !finite3(local)) {p.entry.reset();++p.entry_rejected;return false;}
    std::memcpy(adjusted,local,12);
    // A quick exit continues from what was shown, not from the native eye.
    if(!sample.pending)p.correction.remember(presented,p.current_weapon,tick);
    ++p.entry_frames;return true;
}
static bool rendered_rotation(const Policy& p,FreeAim::Q& rendered) {
    float world[16]{};uint64_t g=0,worlds=0;uint32_t index=0,count=0;
    return pointer(p.c.camera+0x18,g) && g==p.camera_object+0x60 && value(p.c.camera+0x20,index)
        && value(g+0x10,count) && count>0 && count<=512 && index<count && pointer(g+0x28,worlds)
        && read(worlds+static_cast<uint64_t>(index)*0x40,world,64) && FreeAim::matrix_q(world,rendered);
}
// Read-only: the view the previous native6 frame was rendered with, taken
// from the camera's world matrix while it is still linked to the rig. The rig
// pose read at this setter is not final (it differed from the rendered camera
// on every live frame), and the matrix is no longer the native6 view once the
// first normal4 frame arrives, so this is the one faithful record.
static void track_native_rotation(Policy& p,double tick) {
    FreeAim::Q rendered{};
    if(!rendered_rotation(p,rendered)) {p.native_q_valid=false;return;}
    p.native_q=CameraHandoff::normalised(rendered);p.native_q_tick=tick;p.native_q_valid=true;
}
// View-direction ease out of native6. The caller's frame holds the rotation
// the game hands to CameraAPI+0x28 directly after this setter (the call pair
// is witnessed by NADSC_SetPresentation47). It is rewritten only after
// rotation_proof has shown that argument is the camera's world rotation.
static void ease_normal_rotation(Policy& p,const float* native,double tick,bool from_native) {
    if(p.handoff_rotation_ms<=0) {p.turn.reset();p.forwarded_q_valid=false;return;}
    FreeAim::Q desired{},rendered{};
    static_assert(sizeof(FreeAim::Q)==16,"quaternion argument layout");
    if(!read(reinterpret_cast<uint64_t>(native)+64,&desired,16) || !FreeAim::valid(desired)) {
        if(p.turn.active()||from_native)++p.turn_rejected;
        p.turn.reset();p.forwarded_q_valid=false;return;
    }
    const bool have_rendered=rendered_rotation(p,rendered);
    // The camera's world matrix is not a reliable native6 record on the first
    // normal4 frame; start from the view recorded on the last native6 frame.
    const bool have_native=p.native_q_valid && tick>=p.native_q_tick && tick-p.native_q_tick<=p.c.max_gap_ms;
    if(p.forwarded_q_valid && have_rendered && tick>=p.forwarded_q_tick && tick-p.forwarded_q_tick<=p.c.max_gap_ms)
        p.rotation_proof.sample(p.forwarded_q,rendered);
    FreeAim::Q out=desired;
    if(!p.rotation_proof.proven) {if(from_native)++p.turn_rejected;p.turn.reset();}
    else {
        if(from_native) {
            if(have_native && p.turn.begin(p.native_q,tick,p.handoff_rotation_ms)) {++p.turn_started;
                p.turn_start_gap=have_rendered?CameraHandoff::degrees_between(p.native_q,rendered):-1;}
            else ++p.turn_rejected;
        }
        if(p.turn.active() && p.turn.apply(desired,tick,p.c.max_gap_ms,out)) {
            std::memcpy(const_cast<float*>(native)+16,&out,16);++p.turn_frames;
        }else out=desired;
    }
    p.forwarded_q=out;p.forwarded_q_tick=tick;p.forwarded_q_valid=true;p.native_q_valid=false;
}
// Final mutable proof; code/vtable fingerprints were already checked during
// this callback. Repeat owner/generation/request checks and the sampled graph
// identity, topology and world-space parent immediately before fallback use.
static bool commit_current(Policy& p,uint32_t expected_kind,uint32_t& failure) {
#if defined(NADSC_FIXTURE)
    if(fixture_before_commit_mutation) {std::memcpy(reinterpret_cast<void*>(fixture_before_commit_mutation),&fixture_before_commit_value,4);fixture_before_commit_mutation=0;}
#endif
    uint32_t kind=0,count=0,hash=0,link=0,parent_hash=0;uint64_t hashes=0,links=0,matrices=0,parent=1;
    uint8_t header[56]{};uint64_t foot=0;failure=OWNER_MISMATCH;
    if(!pointer(p.body_object+0x178,foot) || foot!=p.foot_instance
        || !pointer(p.foot_instance+0x28,foot) || foot!=p.foot_graph
        || !pointer(p.foot_instance+0x50,foot) || foot!=p.foot_array
        || !pointer(p.foot_array+13*8,foot) || foot!=p.foot_current)return false;
    const uint32_t ownership=owner_status(p,false);if(ownership!=OK){failure=ownership;return false;}
    if(!(p.fallback_safe || (p.guard_grace && p.guard_only)) || !dispatch_owned(p) || !top(p,kind) || kind!=expected_kind
        || !read(p.body_object+0x70,header,sizeof header))return false;
    std::memcpy(&count,header,4);std::memcpy(&matrices,header+0x18,8);
    std::memcpy(&links,header+0x28,8);std::memcpy(&hashes,header+0x30,8);
    return count==p.count && matrices==p.sampled_worlds && links==p.links && hashes==p.hashes
        && value(hashes+static_cast<uint64_t>(p.head_node)*4,hash) && hash==0x8C5570C9
        && value(links+static_cast<uint64_t>(p.head_node)*4,link) && (link&0xffff)==1 && (link>>16)<count
        && value(hashes+static_cast<uint64_t>(link>>16)*4,parent_hash) && parent_hash==0xE9ECCA21
        && value(p.camera_object+0x1D0,parent) && parent==0;
}
static void observe_camera_parent(Policy& p,double tick){
    if(!p.observe_until)return;if(tick>=p.observe_until){p.observe_until=0;return;}
    FreeAim::Q direct{},local{},world{};float l[16]{},w[16]{},basis[16]{};
    uint64_t g=0,locals=0,worlds=0;
    if(!direct_camera_parent(p,direct)||!pointer(p.c.camera+0x18,g)||g!=p.camera_object+0x60
      ||!pointer(g+0x20,locals)||!pointer(g+0x28,worlds)
      ||!read(locals,l,64)||!read(worlds,w,64)||!FreeAim::matrix_q(w,world)){++p.observe_rejected;return;}
    for(unsigned a=0;a<3;++a)for(unsigned b=0;b<3;++b)basis[a*4+b]=l[a*3+b];
    if(!FreeAim::matrix_q(basis,local)){++p.observe_rejected;return;}
    auto inferred=FreeAim::mul(world,FreeAim::inv(local));
    const float dot=std::fabs(direct.x*inferred.x+direct.y*inferred.y+direct.z*inferred.z+direct.w*inferred.w);
    const float degrees=2*std::acos(std::min(1.0f,dot))*180/FreeAim::PI;
    p.observe_max_degrees=fmaxf(p.observe_max_degrees,degrees);++p.observe_samples;
}
static void setter_hook(void* camera,uint32_t unit,const float* native) {
    seen.fetch_add(1,std::memory_order_relaxed);
    const uint64_t entered_generation=callback_generation.load(std::memory_order_acquire);
    if(!armed.load(std::memory_order_acquire) || reinterpret_cast<uint64_t>(_ReturnAddress())!=return_address.load(std::memory_order_relaxed)) {
        forwarded.fetch_add(1,std::memory_order_relaxed);original.load(std::memory_order_acquire)(camera,unit,native);return;
    }
#if defined(NADSC_FIXTURE)
    if(fixture_before_policy_reached) {SetEvent(fixture_before_policy_reached);WaitForSingleObject(fixture_continue_policy,INFINITE);}
#endif
    AcquireSRWLockExclusive(&policy_lock);struct Unlock {~Unlock(){ReleaseSRWLockExclusive(&policy_lock);}} unlock;
    LARGE_INTEGER profile_start{};const bool profiling=policy.profile_remaining>0;if(profiling)QueryPerformanceCounter(&profile_start);
    const float* output=native;alignas(16) float adjusted[4]{};bool diagnostics_changed=false;
    if(entered_generation && entered_generation==callback_generation.load(std::memory_order_acquire)
       && armed.load(std::memory_order_acquire) && reinterpret_cast<uint64_t>(camera)==policy.c.camera && unit==policy.c.camera_unit) {
        diagnostics_changed=true;
        uint32_t kind=0;const double tick=now();
        if(policy.native6_seen && (tick<policy.native6_at || tick-policy.native6_at>policy.c.max_gap_ms))policy.native6_seen=false;
        const bool supported=top(policy,kind)&&(kind==4||kind==6);
        if(supported && kind==6) {
            // Read-only sampling can precede the terminal lease proof because
            // this branch ALWAYS forwards the game's entire native frame.
            NativeSample sample{};float head_relative[3]{};
            const bool from_head_frame=policy.relative_valid && tick>=policy.last_relative_tick && tick-policy.last_relative_tick<=policy.c.max_gap_ms;
            const bool handoff=policy.handoff_entry_ms>0 || policy.handoff_rotation_ms>0 || policy.anchor_ads;
            const bool from_head=handoff && policy.relative_valid && tick>=policy.last_relative_tick
                && tick-policy.last_relative_tick<=policy.c.max_gap_ms;
            if(from_head)std::memcpy(head_relative,policy.last_relative,12);
            sample.allow_pending=from_head && policy.handoff_entry_ms>0;
            const uint32_t current=remember_native(policy,native,tick,policy.presentation_enabled,handoff?&sample:nullptr);
            native6_forwarded.fetch_add(1,std::memory_order_relaxed);
            if(current!=OK){armed.store(0,std::memory_order_release);reset(policy);error(current);}
            else {reset(policy,true);policy.native6_seen=true;policy.native6_at=tick;policy.relative_valid=false;policy.turn.reset();
                policy.eye_delta_active=false;
                policy.native_full_ads=policy.full_ads;policy.ads_gap_active=false;
                if(policy.anchor_ads && policy.full_ads && sample.valid && !sample.pending && policy.native_weapon_key
                    && policy.native_weapon_key==policy.weapon_key) {
                    float weapon[3]{},seen[3]{};
                    if(weapon_position(policy,policy.native_weapon_key,weapon)) {
                        // In the native view the camera sits on the proven rig node: its basis rows are right, forward, up.
                        for(unsigned axis=0;axis<3;++axis)for(unsigned component=0;component<3;++component)
                            seen[axis]+=(weapon[component]-sample.parent_position[component])*sample.parent_basis[axis*3+component];
                        if(EyeMemory* entry=eye_memory_entry(policy.native_weapon_key)) {
                            float square=0;for(unsigned axis=0;axis<3;++axis){const float d=seen[axis]-entry->ads_candidate[axis];square+=d*d;}
                            if(finite3(seen) && square<=.005f*.005f){if(++entry->ads_frames>=5 && seen[0]*seen[0]+seen[1]*seen[1]+seen[2]*seen[2]<=1.0f){
                                    if(!entry->ads_known)++policy.ads_learned;std::memcpy(entry->ads,seen,12);entry->ads_known=true;}}
                            else {std::memcpy(entry->ads_candidate,seen,12);entry->ads_frames=1;}
                        }
                    }
                }
                // The weapon this native stretch belongs to: the key Lua has reported unchanged for five frames.
                if(policy.weapon_key!=policy.stretch_key){policy.stretch_key=policy.weapon_key;policy.stretch_key_frames=1;}
                else if(++policy.stretch_key_frames>=5)policy.native_weapon_key=policy.stretch_key;
                // Read-only records for the exit hold and the entry trace.
                if(from_head_frame){policy.entry_trace_frame=0;policy.entry_trace_count=0;}
                if(policy.entry_trace_frame<4 && policy.entry_trace_count<NADSC_ENTRY_TRACE_ROWS) {
                    auto& row=policy.entry_trace[policy.entry_trace_count++];row=NADSC_EntryTraceRow{};
                    row.frame=policy.entry_trace_frame++;uint64_t parent=0,g=0,worlds=0,locals=0;
                    read(reinterpret_cast<uint64_t>(native),row.argument,12);
                    row.linked=value(policy.camera_object+0x1D0,parent)&&parent!=0?1u:0u;
                    if(pointer(policy.c.camera+0x18,g)&&pointer(g+0x28,worlds)&&pointer(g+0x20,locals)) {
                        read(worlds+0x30,row.camera_world,12);read(locals+0x24,row.camera_local,12);}
                    PendingParent pending{};float basis[9]{};
                    row.rig_known=pending_camera_parent(policy,row.rig_world,basis,pending)?1u:0u;
                    std::memcpy(row.head_world,policy.last_head_world,12);
                }else if(policy.entry_trace_frame<4)++policy.entry_trace_frame;
                policy.last_view_tick=tick;
                policy.last_native_valid=read(reinterpret_cast<uint64_t>(native),policy.last_native,16)&&finite3(policy.last_native);
                policy.last_native_tick=tick;
                if(handoff) {
                    if(from_head){policy.entry_waiting=true;policy.entry_delay_frames=0;}
                    if(!sample.valid){++policy.sample_reasons[sample.reason&7];if(policy.entry_waiting)++policy.entry_delay_frames;}
                    else if(policy.entry_waiting){policy.entry_waiting=false;policy.entry_last_delay=policy.entry_delay_frames;
                        if(policy.entry_delay_frames>policy.entry_max_delay)policy.entry_max_delay=policy.entry_delay_frames;}
                    if(policy.handoff_rotation_ms>0)track_native_rotation(policy,tick);
                    if(policy.handoff_entry_ms>0 && ease_native_entry(policy,sample,native,tick,from_head,head_relative,adjusted))output=adjusted;
                }
                observe_camera_parent(policy,tick);error(OK);}
        }else if(const uint32_t current=owner_status(policy,false);current!=OK || !dispatch_owned(policy)) {
            armed.store(0,std::memory_order_release);reset(policy);error(current!=OK?current:OWNER_MISMATCH);
        }else if(!supported){policy.free_aim.reset();policy.free_previous=0;reset(policy);}
        else if(!policy.fallback_safe && !(policy.guard_grace=policy.guard_only && policy.last_view_tick>0
                && tick>=policy.last_view_tick && tick-policy.last_view_tick<=250.0)){policy.free_aim.reset();policy.free_previous=0;reset(policy);}
        else if(!on_foot(policy)) {reset(policy);error(ON_FOOT_REQUIRED);}
        else {
            policy.free_aim.reset();policy.free_previous=0;policy.kick_angle=0;policy.kick_fire_previous=policy.fire;
            float root[3]{},head[3]{},forward[3]{},up[3]{},root_basis[9]{};
            // A seated interaction (turning a valve): the game's camera argument is no longer a world-space
            // view of the player (live: refused as 8 m from the head for 1.5 s, then accepted pointing 68
            // degrees up into the sky). With NADSC_SetCutHold50 bit 3 the view stays at the head: the position
            // is worked out from the head as usual and the game's position is ignored; the direction starts as
            // the view recorded when the interaction began and glides to the game's own (see below). The Lua
            // side detaches the camera from the first-person rig when the state begins; until then the exit
            // hold applies.
            const bool seated_view=policy.hold_seated && policy.seated_now && policy.presentation_enabled;
            if(!seated_view)policy.seated_q_valid=false;
            else if(!policy.seated_q_valid) {
                FreeAim::Q seen{};
                if(rendered_rotation(policy,seen) && FreeAim::valid(seen)) {policy.seated_q=CameraHandoff::normalised(seen);policy.seated_q_valid=true;}
            }
            const bool held_view=seated_view && policy.seated_q_valid;
            if(!points(policy,root,head,root_basis)) {reset(policy);error(GRAPH_MISMATCH);}
            else if(!unparented(policy)) {
                // The request is already normal4 but the camera is still linked to the first-person rig, so the
                // game's world-space position would be applied in the rig's space (one frame of the character's
                // back, or a view hundreds of metres away, live). While that link is the proven one, repeat the
                // last native6 argument: the view stays where the previous frame had it.
                FreeAim::Q parent{};
                if(policy.hold_exit && policy.native6_seen && policy.last_native_valid && tick>=policy.last_native_tick
                    && tick-policy.last_native_tick<=policy.c.max_gap_ms && direct_camera_parent(policy,parent)
                    && read(reinterpret_cast<uint64_t>(native),adjusted,16)) {
                    std::memcpy(adjusted,policy.last_native,12);output=adjusted;++policy.exit_holds;
                    policy.last_native_tick=tick;
                }
                reset(policy,true);error(SPACE_INVALID);
            }
            else if(!read(reinterpret_cast<uint64_t>(native),adjusted,16) || !finite3(adjusted)
                || (held_view?!held_axes(policy.seated_q,forward,up)
                    :(!basis(policy,forward,up) || distance(adjusted,head)>8 || distance(adjusted,root)>10))) {
                reset(policy);error(POSE_INVALID);
            } else {
                // The game's argument is not a usable start for the blend in the held view.
                if(held_view) {policy.blend=1;std::memcpy(adjusted,head,12);}
                // Remove current body-root rotation before damping animation.
                // Fresh root translation/rotation is restored after filtering.
                float local_head[3]{};
                for(unsigned axis=0;axis<3;++axis)for(unsigned component=0;component<3;++component)
                    local_head[axis]+=(head[component]-root[component])*root_basis[axis*3+component];
                float dt=0;
                if(policy.tracking && tick>=policy.previous && tick-policy.previous<=policy.c.max_gap_ms)dt=static_cast<float>(tick-policy.previous)/1000;
                else {reset(policy,policy.native6_seen);std::memcpy(policy.relative_head,local_head,12);}
                policy.tracking=true;policy.previous=tick;policy.last_dt=dt;
                const float k=policy.c.smoothing_ms>0?1-std::exp(-dt*1000/policy.c.smoothing_ms):1;
                for(unsigned i=0;i<3;++i)policy.relative_head[i]+=(local_head[i]-policy.relative_head[i])*k;
                float lag[3]{};
                for(unsigned component=0;component<3;++component) {
                    lag[component]=root[component]-head[component];
                    for(unsigned axis=0;axis<3;++axis)lag[component]+=policy.relative_head[axis]*root_basis[axis*3+component];
                }
                const float lag_length=std::sqrt(lag[0]*lag[0]+lag[1]*lag[1]+lag[2]*lag[2]);
                if(lag_length>.06f)for(unsigned i=0;i<3;++i)lag[i]*=.06f/lag_length;
                policy.blend=policy.c.blend_ms>0?fminf(1,policy.blend+dt*1000/policy.c.blend_ms):1;
                // Native6 arguments are parent-local. Never reuse those values
                // for a world-space bridge or expose a TPV frame on retirement.
                const bool from_native=policy.native6_seen;policy.entry.reset();
                if(policy.native6_seen) {policy.blend=1;policy.native6_seen=false;}
                const float weight=policy.blend*policy.blend*(3-2*policy.blend);
                // Pitching/rolling the look direction must not orbit the eye
                // vertically into the helmet. At a vertical look use body yaw.
                float horizontal[3]{forward[0],forward[1],0};
                float horizontal_length=std::sqrt(horizontal[0]*horizontal[0]+horizontal[1]*horizontal[1]);
                if(horizontal_length<.0001f) {
                    horizontal[0]=root_basis[3];horizontal[1]=root_basis[4];
                    horizontal_length=std::sqrt(horizontal[0]*horizontal[0]+horizontal[1]*horizontal[1]);
                }
                if(horizontal_length<.0001f) {reset(policy);error(POSE_INVALID);}
                else {
                    horizontal[0]/=horizontal_length;horizontal[1]/=horizontal_length;
                    for(unsigned i=0;i<3;++i) {
                        const float target=head[i]+lag[i]+horizontal[i]*policy.c.forward+(i==0?horizontal[1]*policy.side:i==1?-horizontal[0]*policy.side:policy.c.up);
                        adjusted[i]+=(target-adjusted[i])*weight;
                    }
                    float desired_relative[3]{},relative[3]{};
                    for(unsigned axis=0;axis<3;++axis)for(unsigned component=0;component<3;++component)
                        desired_relative[axis]+=(adjusted[component]-root[component])*root_basis[axis*3+component];
                    bool eye_held=false;
                    if(policy.hold_eye && policy.presentation_enabled) {
                        if(from_native) {
                            policy.eye_delta_active=false;
                            if(policy.native_eye_valid && tick>=policy.native_eye_tick && tick-policy.native_eye_tick<=policy.c.max_gap_ms) {
                                float square=0;
                                for(unsigned axis=0;axis<3;++axis){policy.eye_delta[axis]=policy.native_eye[axis]-desired_relative[axis];square+=policy.eye_delta[axis]*policy.eye_delta[axis];}
                                // More than a metre apart is a different view, not the same eye.
                                if(std::isfinite(square) && square<=1.0f) {
                                    policy.eye_delta_active=true;policy.eye_hold_started=tick;policy.eye_swap_tick=tick;
                                    eye_memory_store(policy.native_weapon_key,policy.eye_delta);
                                }
                            }
                        }
                        if(policy.eye_delta_active) {
                            // Kept through a weapon swap (mask 2) for at most EYE_HOLD_MS, and for 300 ms of mask 0
                            // around it. A longer mask 0 without the native view is an empty-handed action (holding
                            // a stratagem ball): the native eye is then behind the leaning body's neck (live), so the
                            // offset fades out there, as it does for a vault or dive.
                            if(policy.control_mask==2)policy.eye_swap_tick=tick;
                            const bool keep=tick-policy.eye_hold_started<=2500.0 && (policy.control_mask==2
                                || (policy.control_mask==0 && tick>=policy.eye_swap_tick && tick-policy.eye_swap_tick<=300.0));
                            // A different weapon is coming up and its eye is known: glide there during the swap.
                            const EyeMemory* incoming=keep && policy.weapon_key!=policy.native_weapon_key?eye_memory_find(policy.weapon_key):nullptr;
                            if(incoming) {
                                const float step=dt>0?1-std::exp(-dt/.07f):0;bool moved=false;
                                for(unsigned axis=0;axis<3;++axis) {
                                    const float change=(incoming->delta[axis]-policy.eye_delta[axis])*step;
                                    if(std::fabs(change)>1e-6f)moved=true;policy.eye_delta[axis]+=change;
                                }
                                if(moved)++policy.eye_glides;
                            }
                            if(!keep) {
                                const float fade=dt>0?std::exp(-dt/.08f):1;float square=0;
                                for(unsigned axis=0;axis<3;++axis){policy.eye_delta[axis]*=fade;square+=policy.eye_delta[axis]*policy.eye_delta[axis];}
                                if(square<.002f*.002f)policy.eye_delta_active=false;
                            }
                        }
                        if(policy.eye_delta_active) {
                            for(unsigned axis=0;axis<3;++axis)relative[axis]=desired_relative[axis]+policy.eye_delta[axis];
                            for(unsigned component=0;component<3;++component){adjusted[component]=root[component];
                                for(unsigned axis=0;axis<3;++axis)adjusted[component]+=relative[axis]*root_basis[axis*3+component];}
                            policy.correction.reset();eye_held=true;++policy.eye_hold_frames;
                        }
                    }
                    if(eye_held) {}
                    else if(policy.presentation_enabled && policy.correction.apply(desired_relative,policy.current_weapon,tick,relative,150,policy.c.max_gap_ms)) {
                        for(unsigned component=0;component<3;++component){adjusted[component]=root[component];
                            for(unsigned axis=0;axis<3;++axis)adjusted[component]+=relative[axis]*root_basis[axis*3+component];}
                    }else std::memcpy(relative,desired_relative,12);
                    if(policy.anchor_ads && policy.presentation_enabled) {
                        // Learned on every normal4 frame, the first one after native6 included: a weapon that has
                        // not been swapped to since the helper armed is otherwise unknown on its first aim release.
                        for(const uint32_t key:{policy.weapon_key,policy.native_weapon_key}) {
                            uint32_t node=0;
                            if(key && weapon_body_node(policy,key,node))if(EyeMemory* entry=eye_memory_entry(key)){entry->tpv_node=node;entry->tpv_known=true;}
                        }
                        if(from_native) {
                            const EyeMemory* known=policy.native_full_ads?eye_memory_find(policy.native_weapon_key):nullptr;
                            policy.ads_gap_active=known && known->ads_known;policy.ads_gap_started=tick;
                        }
                        if(policy.ads_gap_active) {
                            // Full strength for 50 ms (the kit re-enters in two frames), then it lets go.
                            const double age=tick-policy.ads_gap_started;
                            const float weight=age<=50?1.0f:static_cast<float>(std::exp(-(age-50)/50.0));
                            const EyeMemory* known=eye_memory_find(policy.native_weapon_key);float weapon[3]{},right[3]{};
                            if(weight<.02f || !known || !known->ads_known || !anchor_source(policy,*known,policy.native_weapon_key,weapon))policy.ads_gap_active=false;
                            else {
                                right[0]=forward[1]*up[2]-forward[2]*up[1];right[1]=forward[2]*up[0]-forward[0]*up[2];right[2]=forward[0]*up[1]-forward[1]*up[0];
                                float anchored[3]{},square=0;
                                for(unsigned i=0;i<3;++i){anchored[i]=weapon[i]-(right[i]*known->ads[0]+forward[i]*known->ads[1]+up[i]*known->ads[2]);
                                    const float d=anchored[i]-adjusted[i];square+=d*d;}
                                // More than 0.8 m from the ordinary eye is not this view any more.
                                if(!finite3(anchored) || square>.8f*.8f)policy.ads_gap_active=false;
                                else {
                                    for(unsigned i=0;i<3;++i)adjusted[i]+=(anchored[i]-adjusted[i])*weight;
                                    for(unsigned axis=0;axis<3;++axis){relative[axis]=0;for(unsigned component=0;component<3;++component)
                                        relative[axis]+=(adjusted[component]-root[component])*root_basis[axis*3+component];}
                                    ++policy.ads_gap_frames;
                                }
                            }
                        }
                    }
                    // Revalidate mutable ownership, request and graph after all
                    // sampling, directly before making a corrected native call.
                    uint32_t commit_error=OWNER_MISMATCH;
                    if(!commit_current(policy,kind,commit_error)) {reset(policy);if(commit_error==READ_FAILED)armed.store(0,std::memory_order_release);error(commit_error);}
                    else {std::memcpy(policy.last_relative,relative,12);policy.last_relative_tick=tick;policy.relative_valid=true;
                        std::memcpy(policy.last_head_world,adjusted,12);
                        if(policy.fallback_safe)policy.last_view_tick=tick;else ++policy.guard_grace_frames;
                        if(held_view) {
                            // The game turns its own camera towards what the interaction is about (the dish a
                            // valve aims, live: 68 degrees up). Follow that direction from the head, gliding
                            // there from the view the interaction began with; an unreadable rotation holds.
                            FreeAim::Q wanted{};
                            if(read(reinterpret_cast<uint64_t>(native)+64,&wanted,16) && FreeAim::valid(wanted) && dt>0) {
                                const FreeAim::Q next=CameraHandoff::slerp(policy.seated_q,CameraHandoff::normalised(wanted),1-std::exp(-dt/.18f));
                                if(FreeAim::valid(next))policy.seated_q=next;
                            }
                            std::memcpy(const_cast<float*>(native)+16,&policy.seated_q,16);
                            policy.turn.reset();policy.forwarded_q_valid=false;++policy.seated_frames;
                        }else if(policy.presentation_enabled)ease_normal_rotation(policy,native,tick,from_native);
                        output=adjusted;replaced.fetch_add(1,std::memory_order_relaxed);error(OK);}
                }
            }
        }

    }
    // Serialize actual adjusted call with End, not just the calculation.
    forwarded.fetch_add(1,std::memory_order_relaxed);original.load(std::memory_order_acquire)(camera,unit,output);
    if(diagnostics_changed)publish_diagnostics(policy);
    if(profiling){LARGE_INTEGER end{};QueryPerformanceCounter(&end);
        if(policy.profile_frequency.QuadPart>0&&policy.profile_count<1000)policy.profile_times[policy.profile_count++]=static_cast<double>(end.QuadPart-profile_start.QuadPart)*1e6/static_cast<double>(policy.profile_frequency.QuadPart);
        --policy.profile_remaining;
    }
}
static uint64_t callback() {return reinterpret_cast<uint64_t>(setter_hook);}
static bool contract(const NADSC_Config& c,Setter& setter,uint64_t& address) {
    if(!image(c.game,0,0) || !image(c.exe,0,0))return reject(IMAGE_MISMATCH)!=0;
    if(!bytes(c.game+CALL,"41ff5120") || !bytes(c.exe+SETTER,"48895c2408574883ec60488bd9498bf88bcae8b92ddcff4c8b4b184c8bd04c6343208b4708498bd048c1e206498b4920")
        || !bytes(c.exe+0x1f2f60,"40534883ec204863dae8e2d6eaff488bc84c8b0041ff90e8000000488bcb48c1e10648034828488bc14883c4205bc3")
        || !bytes(c.exe+GRAPH_GETTER,"488d4160c3") || !bytes(c.exe+0x28d690,"488b8178010000c3"))return reject(CODE_MISMATCH)!=0;
    uint64_t root=0,api=0,target=0;
    if(!pointer(c.game+0x2ec46e0,root) || !pointer(root+0x20,api) || !slot_read(api+0x20,target))return reject(API_MISMATCH)!=0;
    address=api+0x20;if(!writable_slot(address,c.exe))return reject(SLOT_NOT_WRITABLE)!=0;
#if defined(NADSC_FIXTURE)
    if(target!=reinterpret_cast<uint64_t>(fixture_target))return reject(API_MISMATCH)!=0;
#else
    if(target!=c.exe+SETTER)return reject(API_MISMATCH)!=0;
#endif
    if(!executable(target))return reject(API_MISMATCH)!=0;setter=reinterpret_cast<Setter>(target);return true;
}
static bool config(const NADSC_Config* input,NADSC_Config& c) {
    if(!read(reinterpret_cast<uint64_t>(input),&c,sizeof c) || c.size!=sizeof c || c.abi!=1 || c.reserved!=0 || c.avatar_index>=8
        || !c.avatar || c.avatar==0xffffffff || !c.body || c.body==0xffffffff || !c.camera_unit || c.camera_unit==0xffffffff
        || c.context<65536 || c.camera<65536 || !std::isfinite(c.forward) || std::fabs(c.forward)>.5f
        || !std::isfinite(c.up) || std::fabs(c.up)>.5f || !std::isfinite(c.smoothing_ms) || c.smoothing_ms<0 || c.smoothing_ms>500
        || !std::isfinite(c.blend_ms) || c.blend_ms<0 || c.blend_ms>1000 || c.max_gap_ms<16 || c.max_gap_ms>1000)return reject(INVALID_CONFIG)!=0;
    return true;
}
static bool prepared(Policy& next) {
    uint32_t kind=0;float root[3]{},head[3]{},f[3]{},u[3]{};
    const uint32_t current=owner_status(next,true);if(current!=OK)return reject(current)!=0;
    if(!next.safe || !top(next,kind) || (kind!=4 && kind!=6))return reject(OWNER_MISMATCH)!=0;
    if(!graph(next,true) || !points(next,root,head))return reject(GRAPH_MISMATCH)!=0;
    if(kind==4 && !unparented(next))return reject(SPACE_INVALID)!=0;
    if(!basis(next,f,u))return reject(POSE_INVALID)!=0;return true;
}
static bool pin(const void* address) {
    HMODULE module=nullptr;return GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS|GET_MODULE_HANDLE_EX_FLAG_PIN,
        reinterpret_cast<LPCWSTR>(address),&module)!=0;
}
static bool restore_slot() {
    if(possible) {
        uint64_t current=0;if(!slot_read(slot,current))return false;
        if(current==callback()) {
            if(!writable_slot(slot,slot_image))return false;
            uint64_t observed=0;if(!cas(callback(),reinterpret_cast<uint64_t>(original.load()),observed))return false;
        }possible=false;
    }
    installed.store(0,std::memory_order_release);retired_generation=owned_generation;owned_generation=0;reserved.store(0,std::memory_order_release);return true;
}
static bool output_generation(uint64_t* output,uint64_t generation) {
    SIZE_T actual=0;return WriteProcessMemory(GetCurrentProcess(),output,&generation,8,&actual)!=0 && actual==8;
}
static uint32_t failed_begin(uint32_t cause,uint64_t* output) {
    armed.store(0,std::memory_order_release);callback_generation.store(0,std::memory_order_release);AcquireSRWLockExclusive(&policy_lock);ReleaseSRWLockExclusive(&policy_lock);
    if(!restore_slot()) {error(CLEANUP_PENDING);return 2;}output_generation(output,0);return reject(cause);
}
NADSC_EXPORT uint32_t NADSC_Validate(const NADSC_Config* input) {
    AcquireSRWLockExclusive(&control_lock);struct Unlock {~Unlock(){ReleaseSRWLockExclusive(&control_lock);}} unlock;
    NADSC_Config c{};if(!config(input,c))return 0;if(reserved.load())return reject(BUSY);
    Policy next{};next.c=c;Setter target=nullptr;uint64_t address=0;
    if(!prepared(next) || !contract(c,target,address))return 0;
    const uint32_t current=owner_status(next,false);if(current!=OK)return reject(current);error(OK);return 1;
}
NADSC_EXPORT uint32_t NADSC_Begin(const NADSC_Config* input,uint64_t* output) {
    AcquireSRWLockExclusive(&control_lock);struct Unlock {~Unlock(){ReleaseSRWLockExclusive(&control_lock);}} unlock;
    if(!output_generation(output,0))return reject(INVALID_CONFIG);
    NADSC_Config c{};if(!config(input,c))return 0;if(reserved.load())return reject(BUSY);
    Policy next{};next.c=c;Setter target=nullptr;uint64_t address=0;
    if(!prepared(next) || !contract(c,target,address))return 0;
    if(original.load() && original.load()!=target)return reject(API_MISMATCH);
    if(!pin(reinterpret_cast<const void*>(&NADSC_Begin)))return reject(PIN_FAILED);
#if !defined(NADSC_FIXTURE)
    if(!pin(reinterpret_cast<const void*>(c.exe)))return reject(PIN_FAILED);
#endif
    original.store(target,std::memory_order_release);slot=address;slot_image=c.exe;possible=false;
    if(++generation_counter==0)++generation_counter;
    if(!output_generation(output,generation_counter))return reject(INVALID_CONFIG);
    owned_generation=generation_counter;reserved.store(1,std::memory_order_release);possible=true;
    display_cache=Display{next.blend,next.head_distance,next.last_dt};publish_diagnostics(next);
#if defined(NADSC_FIXTURE)
    if(fixture_begin_display_reached) {SetEvent(fixture_begin_display_reached);WaitForSingleObject(fixture_continue_begin,INFINITE);}
#endif
    if(!writable_slot(slot,c.exe))return failed_begin(SLOT_NOT_WRITABLE,output);
    uint64_t observed=0;if(!cas(reinterpret_cast<uint64_t>(target),callback(),observed))return failed_begin(CAS_FAULT,output);
    if(observed!=reinterpret_cast<uint64_t>(target)) {possible=false;return failed_begin(CAS_MISMATCH,output);}
    installed.store(1,std::memory_order_release);
    AcquireSRWLockExclusive(&policy_lock);uint32_t kind=0;
    const uint32_t current=owner_status(next,false);
    const bool stable=current==OK && top(next,kind) && (kind==4 || kind==6) && next.safe && graph(next,false) && dispatch_owned(next)
        && (kind!=4 || unparented(next));
    if(stable) {
        policy=next;seen.store(0);forwarded.store(0);replaced.store(0);native6_forwarded.store(0);resets.store(0);
        publish_diagnostics(policy);
        return_address.store(c.game+CALL+4,std::memory_order_relaxed);
        callback_generation.store(owned_generation,std::memory_order_release);armed.store(1,std::memory_order_release);
    }
    ReleaseSRWLockExclusive(&policy_lock);if(!stable)return failed_begin(current!=OK?current:OWNER_MISMATCH,output);error(OK);return 1;
}
NADSC_EXPORT uint32_t NADSC_End(uint64_t generation) {
    AcquireSRWLockExclusive(&control_lock);struct Unlock {~Unlock(){ReleaseSRWLockExclusive(&control_lock);}} unlock;
    if(!generation)return reject(TOKEN_MISMATCH);
    if(!reserved.load()) {if(generation!=retired_generation)return reject(TOKEN_MISMATCH);error(OK);return 1;}
    if(generation!=owned_generation)return reject(TOKEN_MISMATCH);
    armed.store(0,std::memory_order_release);callback_generation.store(0,std::memory_order_release);AcquireSRWLockExclusive(&policy_lock);reset(policy);publish_diagnostics(policy);ReleaseSRWLockExclusive(&policy_lock);
    if(!restore_slot())return reject(CLEANUP_PENDING);error(OK);return 1;
}
NADSC_EXPORT uint32_t NADSC_ReadStats(uint64_t generation,NADSC_Stats* output) {
    AcquireSRWLockExclusive(&control_lock);struct Unlock {~Unlock(){ReleaseSRWLockExclusive(&control_lock);}} unlock;
    if(reserved.load()?(!generation || generation!=owned_generation):generation!=0)return reject(TOKEN_MISMATCH);
    NADSC_Stats s{};if(!read(reinterpret_cast<uint64_t>(output),&s,sizeof s) || s.size!=sizeof s || s.abi!=1)return reject(INVALID_CONFIG);
    read_diagnostics(s);
    s.reserved=0;s.padding=0;s.installed=installed.load();s.armed=armed.load();s.error=last_error.load();
    s.seen=seen.load();s.forwarded=forwarded.load();s.replaced=replaced.load();s.native6_forwarded=native6_forwarded.load();s.resets=resets.load();
    SIZE_T actual=0;return WriteProcessMemory(GetCurrentProcess(),output,&s,sizeof s,&actual)!=0 && actual==sizeof s?1:reject(INVALID_CONFIG);
}
NADSC_EXPORT uint32_t NADSC_Error(void) {return last_error.load(std::memory_order_acquire);}

NADSC_EXPORT uint32_t NADSC_SetOffsets(uint64_t generation,float right,float forward,float up) {
    if(!std::isfinite(right)||!std::isfinite(forward)||!std::isfinite(up)
        ||std::fabs(right)>.5f||std::fabs(forward)>.5f||std::fabs(up)>.5f)return reject(INVALID_CONFIG);
    AcquireSRWLockExclusive(&control_lock);
    struct Unlock {~Unlock(){ReleaseSRWLockExclusive(&control_lock);}} unlock;
    if(!reserved.load()||!armed.load()||generation!=owned_generation)return reject(OWNER_MISMATCH);
    AcquireSRWLockExclusive(&policy_lock);
    const uint32_t current=owner_status(policy,false);
    if(current==OK){
        if(policy.presentation_enabled && policy.tracking && policy.relative_valid
           && (policy.side!=right || policy.c.forward!=forward || policy.c.up!=up))
            policy.correction.remember(policy.last_relative,policy.current_weapon,policy.last_relative_tick);
        policy.side=right;policy.c.forward=forward;policy.c.up=up;
    }
    ReleaseSRWLockExclusive(&policy_lock);
    if(current!=OK)return reject(current);
    error(OK);return 1;
}

NADSC_EXPORT uint32_t NADSC_FreeAim(uint64_t generation,uint32_t milliseconds) {
    // Kept as an ABI-compatible cleanup entry. Render-only quaternion edits
    // desynchronise the native rig, so activation is explicitly unsupported.
    if(milliseconds!=0)return reject(INVALID_CONFIG);
    AcquireSRWLockExclusive(&control_lock);struct Unlock{~Unlock(){ReleaseSRWLockExclusive(&control_lock);}}unlock;
    if(!reserved.load()||!armed.load()||generation!=owned_generation)return reject(TOKEN_MISMATCH);
    AcquireSRWLockExclusive(&policy_lock);policy.free_aim.reset();policy.free_previous=policy.free_until=0;
    ReleaseSRWLockExclusive(&policy_lock);error(OK);return 1;
}
NADSC_EXPORT uint32_t NADSC_FreeAimStats(uint64_t generation,NADSC_FreeStats* out) {
    AcquireSRWLockExclusive(&control_lock);struct Unlock{~Unlock(){ReleaseSRWLockExclusive(&control_lock);}}unlock;
    if(!reserved.load()||generation!=owned_generation)return reject(TOKEN_MISMATCH);
    // One explicit diagnostic call, never a frame-loop subscription.
    AcquireSRWLockShared(&policy_lock);
    const double tick=now();
    NADSC_FreeStats s{sizeof(NADSC_FreeStats),policy.free_gate,policy.free_applied,policy.free_ads,
      policy.free_until>tick?static_cast<uint64_t>(policy.free_until-tick):0,policy.free_aim.offset_yaw,policy.free_aim.offset_pitch,policy.free_measured,policy.free_total_us,policy.free_max_us};
    ReleaseSRWLockShared(&policy_lock);
    SIZE_T done=0;return WriteProcessMemory(GetCurrentProcess(),out,&s,sizeof s,&done)&&done==sizeof s?1:reject(INVALID_CONFIG);
}

NADSC_EXPORT uint32_t NADSC_ObserveParent(uint64_t generation,uint32_t milliseconds) {
    if(milliseconds>3000)return reject(INVALID_CONFIG);
    AcquireSRWLockExclusive(&control_lock);struct Unlock{~Unlock(){ReleaseSRWLockExclusive(&control_lock);}}unlock;
    if(!reserved.load()||!armed.load()||generation!=owned_generation)return reject(TOKEN_MISMATCH);
    AcquireSRWLockExclusive(&policy_lock);
    const uint32_t current=policy.free_until==0?owner_status(policy,false):BUSY;const bool safe=current==OK;
    if(safe){policy.observe_until=milliseconds?now()+milliseconds:0;policy.observe_samples=policy.observe_rejected=0;policy.observe_max_degrees=0;}
    ReleaseSRWLockExclusive(&policy_lock);return safe?1:reject(current);
}
NADSC_EXPORT uint32_t NADSC_ParentStats(uint64_t generation,NADSC_ParentStats45* out) {
    AcquireSRWLockExclusive(&control_lock);struct Unlock{~Unlock(){ReleaseSRWLockExclusive(&control_lock);}}unlock;
    if(!reserved.load()||generation!=owned_generation)return reject(TOKEN_MISMATCH);
    AcquireSRWLockShared(&policy_lock);
    const double tick=now();NADSC_ParentStats45 s{policy.observe_samples,policy.observe_rejected,policy.observe_until>tick?static_cast<uint64_t>(policy.observe_until-tick):0,policy.observe_max_degrees,0};
    ReleaseSRWLockShared(&policy_lock);SIZE_T done=0;return WriteProcessMemory(GetCurrentProcess(),out,&s,sizeof s,&done)&&done==sizeof s?1:reject(INVALID_CONFIG);
}

NADSC_EXPORT uint32_t NADSC_SetKick46(uint64_t generation,uint32_t enabled) {
    if(enabled!=0)return reject(INVALID_CONFIG);
    AcquireSRWLockExclusive(&control_lock);struct Unlock{~Unlock(){ReleaseSRWLockExclusive(&control_lock);}}unlock;
    if(!reserved.load()||!armed.load()||generation!=owned_generation)return reject(TOKEN_MISMATCH);
    AcquireSRWLockExclusive(&policy_lock);policy.kick_enabled=false;policy.kick_angle=0;policy.kick_previous=0;
    ReleaseSRWLockExclusive(&policy_lock);error(OK);return 1;
}
NADSC_EXPORT uint32_t NADSC_KickStats46(uint64_t generation,NADSC_KickStats46Data* out) {
    AcquireSRWLockExclusive(&control_lock);struct Unlock{~Unlock(){ReleaseSRWLockExclusive(&control_lock);}}unlock;
    if(!reserved.load()||generation!=owned_generation)return reject(TOKEN_MISMATCH);
    AcquireSRWLockShared(&policy_lock);
    NADSC_KickStats46Data s{policy.kick_pulses,policy.kick_frames,policy.kick_enabled?1U:0U,policy.kick_angle};
    ReleaseSRWLockShared(&policy_lock);SIZE_T done=0;return WriteProcessMemory(GetCurrentProcess(),out,&s,sizeof s,&done)&&done==sizeof s?1:reject(INVALID_CONFIG);
}

NADSC_EXPORT uint32_t NADSC_SetPresentation47(uint64_t generation) {
 AcquireSRWLockExclusive(&control_lock);struct Unlock{~Unlock(){ReleaseSRWLockExclusive(&control_lock);}}unlock;
 if(!reserved.load()||!armed.load()||generation!=owned_generation)return reject(TOKEN_MISMATCH);
 AcquireSRWLockExclusive(&policy_lock);
 const uint32_t current=owner_status(policy,false);
 uint32_t failure=current;
 if(failure==OK && !dispatch_owned(policy))failure=API_MISMATCH;
 if(failure==OK && !bytes(policy.c.game+0x128ec57,"4c8d45c08b5308488b0b4c8b482041ff5120488b05705ac3014c8d45008b5308488b0b4c8b482041ff5128"))failure=CODE_MISMATCH;
 if(failure==OK){policy.presentation_enabled=true;policy.correction.reset();}
 ReleaseSRWLockExclusive(&policy_lock);return failure==OK?1:reject(failure);
}

NADSC_EXPORT uint32_t NADSC_SetCameraMotion47(uint64_t generation,float x,float y,float z,float pitch,float yaw,float roll){
 const float values[6]{x,y,z,pitch,yaw,roll};for(float v:values)if(!std::isfinite(v)||v!=0)return reject(INVALID_CONFIG);
 AcquireSRWLockExclusive(&control_lock);struct Unlock{~Unlock(){ReleaseSRWLockExclusive(&control_lock);}}unlock;
 if(!reserved.load()||!armed.load()||generation!=owned_generation)return reject(TOKEN_MISMATCH);
 AcquireSRWLockExclusive(&policy_lock);std::memcpy(policy.motion,values,sizeof values);ReleaseSRWLockExclusive(&policy_lock);return 1;
}

NADSC_EXPORT uint32_t NADSC_Profile47(uint64_t generation,uint32_t count){
 if(!count||count>1000)return reject(INVALID_CONFIG);AcquireSRWLockExclusive(&control_lock);struct Unlock{~Unlock(){ReleaseSRWLockExclusive(&control_lock);}}unlock;
 if(!reserved.load()||!armed.load()||generation!=owned_generation)return reject(TOKEN_MISMATCH);
 AcquireSRWLockExclusive(&policy_lock);policy.profile_count=0;policy.profile_remaining=count;QueryPerformanceFrequency(&policy.profile_frequency);ReleaseSRWLockExclusive(&policy_lock);return 1;
}
NADSC_EXPORT uint32_t NADSC_ProfileStats47(uint64_t generation,NADSC_Profile47Data* out){
 AcquireSRWLockExclusive(&control_lock);struct Unlock{~Unlock(){ReleaseSRWLockExclusive(&control_lock);}}unlock;
 if(!reserved.load()||generation!=owned_generation)return reject(TOKEN_MISMATCH);
 double times[1000]{};NADSC_Profile47Data s{};AcquireSRWLockShared(&policy_lock);
 s.remaining=policy.profile_remaining;s.count=policy.profile_count;std::memcpy(times,policy.profile_times,s.count*sizeof(double));ReleaseSRWLockShared(&policy_lock);
 if(s.count){std::sort(times,times+s.count);for(unsigned i=0;i<s.count;++i)s.mean_us+=times[i];s.mean_us/=s.count;s.max_us=times[s.count-1];s.p99_us=times[(s.count-1)*99/100];}
 SIZE_T done=0;return WriteProcessMemory(GetCurrentProcess(),out,&s,sizeof s,&done)&&done==sizeof s?1:reject(INVALID_CONFIG);
}

// Opt-in eases across the native6 <-> normal4 cut; zero restores the exact
// cut. entry_ms eases the eye into native6 (hip only), rotation_ms eases the
// view direction out of it. Both need NADSC_SetPresentation47 first.
NADSC_EXPORT uint32_t NADSC_SetHandoff49(uint64_t generation,float entry_ms,float rotation_ms){
 if(!std::isfinite(entry_ms)||entry_ms<0||entry_ms>500||!std::isfinite(rotation_ms)||rotation_ms<0||rotation_ms>500)return reject(INVALID_CONFIG);
 AcquireSRWLockExclusive(&control_lock);struct Unlock{~Unlock(){ReleaseSRWLockExclusive(&control_lock);}}unlock;
 if(!reserved.load()||!armed.load()||generation!=owned_generation)return reject(TOKEN_MISMATCH);
 AcquireSRWLockExclusive(&policy_lock);
 const bool allowed=policy.presentation_enabled||(entry_ms==0&&rotation_ms==0);
 if(allowed){policy.handoff_entry_ms=entry_ms;policy.handoff_rotation_ms=rotation_ms;policy.entry.reset();policy.turn.reset();policy.forwarded_q_valid=false;}
 ReleaseSRWLockExclusive(&policy_lock);if(!allowed)return reject(INVALID_CONFIG);error(OK);return 1;
}
NADSC_EXPORT uint32_t NADSC_HandoffStats49(uint64_t generation,NADSC_Handoff49Data* out){
 AcquireSRWLockExclusive(&control_lock);struct Unlock{~Unlock(){ReleaseSRWLockExclusive(&control_lock);}}unlock;
 if(!reserved.load()||generation!=owned_generation)return reject(TOKEN_MISMATCH);
 AcquireSRWLockShared(&policy_lock);
 NADSC_Handoff49Data s{sizeof(NADSC_Handoff49Data),policy.rotation_proof.proven?1U:0U,policy.handoff_entry_ms,policy.handoff_rotation_ms,
   policy.entry_started,policy.entry_frames,policy.entry_rejected,policy.turn_started,policy.turn_frames,policy.turn_rejected,policy.rotation_proof.mismatches,
   0,policy.native_q_valid?1U:0U,policy.entry_last_delay,policy.entry_max_delay,0,{},{},policy.turn_start_gap,0};
 std::memcpy(s.sample_reasons,policy.sample_reasons,sizeof s.sample_reasons);std::memcpy(s.pending_paths,policy.pending_paths,sizeof s.pending_paths);
 ReleaseSRWLockShared(&policy_lock);SIZE_T done=0;return WriteProcessMemory(GetCurrentProcess(),out,&s,sizeof s,&done)&&done==sizeof s?1:reject(INVALID_CONFIG);
}

// Exit hold switch and the entry trace (read-only; no generation needed for the trace).
NADSC_EXPORT uint32_t NADSC_SetCutHold50(uint64_t generation,uint32_t mode){
 AcquireSRWLockExclusive(&control_lock);struct Unlock{~Unlock(){ReleaseSRWLockExclusive(&control_lock);}}unlock;
 if(!reserved.load()||!armed.load()||generation!=owned_generation)return reject(TOKEN_MISMATCH);
 AcquireSRWLockExclusive(&policy_lock);
 const bool allowed=mode<=15 && (policy.presentation_enabled||!mode);
 if(allowed){policy.hold_exit=(mode&1)!=0;policy.hold_eye=(mode&2)!=0;policy.anchor_ads=(mode&4)!=0;policy.hold_seated=(mode&8)!=0;
     if(!policy.hold_eye)policy.eye_delta_active=false;if(!policy.anchor_ads)policy.ads_gap_active=false;}
 ReleaseSRWLockExclusive(&policy_lock);if(!allowed)return reject(INVALID_CONFIG);error(OK);return 1;
}
NADSC_EXPORT uint32_t NADSC_EntryTrace50(NADSC_EntryTraceData* out){
 AcquireSRWLockExclusive(&control_lock);struct Unlock{~Unlock(){ReleaseSRWLockExclusive(&control_lock);}}unlock;
 NADSC_EntryTraceData data{};data.size=sizeof data;
 AcquireSRWLockShared(&policy_lock);
 data.count=policy.entry_trace_count;data.exit_holds=policy.exit_holds;data.hold_exit=(policy.hold_exit?1u:0u)|(policy.hold_eye?2u:0u)|(policy.anchor_ads?4u:0u)|(policy.hold_seated?8u:0u);
 std::memcpy(data.rows,policy.entry_trace,sizeof data.rows);
 ReleaseSRWLockShared(&policy_lock);SIZE_T done=0;return WriteProcessMemory(GetCurrentProcess(),out,&data,sizeof data,&done)&&done==sizeof data?1:0;
}

// The wielded weapon as the Lua side sees it; 0 = unknown. Only used to remember and reuse eye offsets.
NADSC_EXPORT uint32_t NADSC_SetWeaponKey50(uint64_t generation,uint32_t key){
 AcquireSRWLockExclusive(&control_lock);struct Unlock{~Unlock(){ReleaseSRWLockExclusive(&control_lock);}}unlock;
 if(!reserved.load()||!armed.load()||generation!=owned_generation)return reject(TOKEN_MISMATCH);
 AcquireSRWLockExclusive(&policy_lock);policy.weapon_key=key;ReleaseSRWLockExclusive(&policy_lock);return 1;
}

// Aim-release anchor counters: weapons whose aimed position is known, and frames the anchor was applied.
NADSC_EXPORT uint32_t NADSC_AnchorStats51(NADSC_AnchorData* out){
 AcquireSRWLockExclusive(&control_lock);struct Unlock{~Unlock(){ReleaseSRWLockExclusive(&control_lock);}}unlock;
 NADSC_AnchorData data{};data.size=sizeof data;
 AcquireSRWLockShared(&policy_lock);
 data.enabled=policy.anchor_ads?1u:0u;data.frames=policy.ads_gap_frames;
 for(const auto& entry:eye_memory)if(entry.key && entry.ads_known)++data.known;
 if(const EyeMemory* current=eye_memory_find(policy.native_weapon_key))if(current->ads_known)std::memcpy(data.current,current->ads,12);
 ReleaseSRWLockShared(&policy_lock);SIZE_T done=0;return WriteProcessMemory(GetCurrentProcess(),out,&data,sizeof data,&done)&&done==sizeof data?1:0;
}
