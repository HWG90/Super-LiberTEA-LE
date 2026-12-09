// Synthetic local buffers only. No game process or installed files are touched.
#define NADSC_FIXTURE
#include "native_ads_camera.cpp"
#include <cstdio>
#include <cstdlib>
#include <thread>
#define CHECK(x) do{if(!(x)){std::fprintf(stderr,"FAIL %d: %s error=%u\n",__LINE__,#x,NADSC_Error());std::abort();}}while(0)
static uint64_t active_generation=0,cases=0,calls=0,camera_local=0,camera_world=0;
struct Record {void* camera;uint32_t unit,bits[4];const float* input;};static Record records[4096]{};
static HANDLE setter_reached=nullptr,setter_continue=nullptr;
__declspec(noinline) static void synthetic_setter(void* camera,uint32_t unit,const float* point) {
    CHECK(calls<4096);auto& r=records[calls++];r.camera=camera;r.unit=unit;r.input=point;std::memcpy(r.bits,point,16);
    std::memcpy(reinterpret_cast<void*>(camera_local),point,12);std::memcpy(reinterpret_cast<void*>(camera_world),point,12);
    if(setter_reached) {SetEvent(setter_reached);WaitForSingleObject(setter_continue,INFINITE);}
}
__declspec(noinline) static void foreign_setter(void*,uint32_t,const float*) {}
template<class T> static void put(uint64_t at,const T& v) {std::memcpy(reinterpret_cast<void*>(at),&v,sizeof v);}
static uint64_t allocate(size_t n,DWORD protection=PAGE_READWRITE) {
    const auto p=VirtualAlloc(nullptr,n,MEM_COMMIT|MEM_RESERVE,protection);CHECK(p);return reinterpret_cast<uint64_t>(p);
}
static void literal(uint64_t at,const char* hex) {
    auto digit=[](char c)->uint8_t{return static_cast<uint8_t>(c<='9'?c-'0':c-'a'+10);};
    for(size_t i=0;i<std::strlen(hex)/2;++i)put<uint8_t>(at+i,static_cast<uint8_t>((digit(hex[i*2])<<4)|digit(hex[i*2+1])));
}
static void fake_image(uint64_t base,uint32_t stamp,uint32_t size) {
    IMAGE_DOS_HEADER dos{};dos.e_magic=IMAGE_DOS_SIGNATURE;dos.e_lfanew=128;
    IMAGE_NT_HEADERS64 nt{};nt.Signature=IMAGE_NT_SIGNATURE;nt.FileHeader.Machine=IMAGE_FILE_MACHINE_AMD64;
    nt.FileHeader.TimeDateStamp=stamp;nt.OptionalHeader.Magic=IMAGE_NT_OPTIONAL_HDR64_MAGIC;nt.OptionalHeader.SizeOfImage=size;
    put(base,dos);put(base+128,nt);
}
static uint32_t begin_current(const NADSC_Config* c) {
    uint64_t token=UINT64_MAX;const uint32_t result=NADSC_Begin(c,&token);
    if(result==0)CHECK(token==0);else {CHECK((result==1 || result==2) && token && token!=active_generation);active_generation=token;}
    return result;
}
static uint32_t end_current() {return NADSC_End(active_generation);}
static float last(unsigned axis) {float f=0;std::memcpy(&f,&records[calls-1].bits[axis],4);return f;}
static bool approximately(float a,float b) {return std::fabs(a-b)<.0001f;}
static void pass(const char* name) {++cases;std::printf("PASS %s\n",name);}
// The seam changes protection only on our VirtualAlloc data, then calls the
// production ReadProcessMemory path. No stack, executable or game pages are used.
static void fail_rpm_once(uint64_t at,bool restore_readable=true) {
    CHECK(fixture_rpm_failure_remaining==0);
    fixture_rpm_failure_at=at;fixture_rpm_failure_remaining=1;
    fixture_rpm_restore_readable=restore_readable;
}
static void clear_rpm_failure() {
    fixture_rpm_failure_at=0;fixture_rpm_failure_remaining=0;fixture_rpm_restore_readable=true;
}
static void recovery_event(const char* stage,uint32_t result,uint32_t native_error,uint64_t token,
                           uint64_t cas_changes,bool exact_native=false,const NADSC_Stats* stats=nullptr) {
    std::printf("RECOVERY_EVENT {\"stage\":\"%s\",\"result\":%u,\"native_error\":%u,\"token\":%llu,"
        "\"cas_changes\":%llu,\"rpm_failures\":%llu,\"exact_native\":%s,\"armed\":%u,\"installed\":%u,\"reserved\":%u}\n",
        stage,result,native_error,static_cast<unsigned long long>(token),static_cast<unsigned long long>(cas_changes),
        static_cast<unsigned long long>(fixture_rpm_failures),exact_native?"true":"false",
        stats?stats->armed:armed.load(),stats?stats->installed:installed.load(),reserved.load());
}
struct Fixture {
    NADSC_Config c{};uint64_t controller=0,descriptor=0,registry=0,units=0,generations=0,body_object=0,camera_object=0;
    uint64_t api=0,hashes=0,links=0,body_world=0,body_vtable=0,camera_locals=0,camera_worlds=0,request=0;
    uint64_t anim_instance=0,anim_graph=0,anim_current=0,anim_definition=0,settings=0;
    Setter invoke=nullptr;float input[4]{-2,0,1,0};
    Fixture() {
        c.size=sizeof c;c.abi=1;c.game=allocate(0x356e000,PAGE_EXECUTE_READWRITE);c.exe=allocate(0x2a07000);
        fake_image(c.game,0x6b071448,0x356e000);fake_image(c.exe,0x6b06e80f,0x2a07000);
        // Independent literal captures from batches1616/1627, not production constants.
        literal(c.exe+0x2dd880,"48895c2408574883ec60488bd9498bf88bcae8b92ddcff4c8b4b184c8bd04c6343208b4708498bd048c1e206498b4920");
        literal(c.exe+0x1f2f60,"40534883ec204863dae8e2d6eaff488bc84c8b0041ff90e8000000488bcb48c1e10648034828488bc14883c4205bc3");
        literal(c.exe+0x28d540,"488d4160c3");
        literal(c.exe+0x28d690,"488b8178010000c3");
        c.context=allocate(0x3000);c.camera=allocate(0x1000);c.avatar_owner=allocate(0x540000);
        c.avatar_index=0;c.avatar=0x333;c.body=0x400003;c.camera_unit=0x400004;
        c.forward=.18f;c.up=.04f;c.blend_ms=150;c.smoothing_ms=100;c.max_gap_ms=250;
        controller=allocate(0x1000);descriptor=allocate(0x1000);registry=allocate(0x1000);units=allocate(0x1000);
        generations=allocate(0x1000);body_object=allocate(0x1000);camera_object=allocate(0x1000);body_vtable=allocate(0x1000);
        put<uint64_t>(c.game+0x300be00,c.context);put<uint64_t>(c.context,c.camera);put<uint32_t>(c.context+8,c.camera_unit);
        put<uint64_t>(c.game+0x2ec5180,c.avatar_owner);put<uint64_t>(c.game+0x301c108,controller);
        settings=allocate(0xAF000);put<uint64_t>(c.game+0x2ec4730,settings);
        put<uint32_t>(c.avatar_owner+0x6C,1);put<uint64_t>(c.avatar_owner+0x110,descriptor);
        put<uint32_t>(descriptor+8,c.avatar);put<uint32_t>(descriptor+12,c.body);
        put<uint64_t>(c.exe+0x1ac08b8,registry);put<uint32_t>(registry+0x98,16);
        put<uint64_t>(registry+0x88,units);put<uint64_t>(registry+0xA0,generations);
        put<uint8_t>(generations+3,1);put<uint64_t>(units+3*8,body_object);
        put<uint8_t>(generations+4,1);put<uint64_t>(units+4*8,camera_object);
        put<uint64_t>(body_object,body_vtable);put<uint64_t>(body_vtable+0xE8,c.exe+0x28d540);
        hashes=allocate(0x1000);links=allocate(0x1000);body_world=allocate(107*64);
        put<uint32_t>(body_object+0x70,107);put<uint64_t>(body_object+0xA0,hashes);put<uint64_t>(body_object+0x98,links);
        put<uint64_t>(body_object+0x88,body_world);put<uint32_t>(hashes+90*4,0x8C5570C9);put<uint32_t>(hashes+89*4,0xE9ECCA21);
        put<uint32_t>(links+90*4,(89u<<16)|1u);
        anim_instance=allocate(0x1000);anim_graph=allocate(0x20000);anim_current=allocate(0x1000);anim_definition=anim_graph+0x200;
        put<uint64_t>(body_vtable+0x1B0,c.exe+0x28d690);put<uint64_t>(body_object+0x178,anim_instance);
        put<uint64_t>(body_object+0x358,0x4D1C334D294DFA97ULL);put<uint64_t>(anim_instance+0x28,anim_graph);
        put<uint64_t>(anim_instance+0x50,anim_current);put<uint32_t>(anim_graph+4,31);put<uint32_t>(anim_graph+8,0x100);
        put<uint32_t>(anim_graph+0x100+4+13*4,0x100);put<uint32_t>(anim_definition+8,128);
        for(uint32_t i=0;i<128;++i)put<uint32_t>(anim_definition+12+i*4,0x1000+i*16);
        camera_locals=allocate(0x1000);camera_worlds=allocate(0x1000);
        put<uint64_t>(c.camera+0x18,camera_object+0x60);put<uint32_t>(c.camera+0x20,0);put<uint32_t>(camera_object+0x70,1);
        put<uint64_t>(camera_object+0x80,camera_locals);put<uint64_t>(camera_object+0x88,camera_worlds);
        camera_local=camera_locals+0x24;camera_world=camera_worlds+0x30;
        const uint64_t root=allocate(0x1000);api=allocate(0x1000);put<uint64_t>(c.game+0x2ec46e0,root);put<uint64_t>(root+0x20,api);
        put<uint64_t>(api+0x20,reinterpret_cast<uint64_t>(synthetic_setter));fixture_target=synthetic_setter;
        // sub rsp,28; mov r9,API; call [r9+20]; add rsp,28; ret.
        const uint64_t site=c.game+0x128ec65;literal(site-14,"4883ec2849b9");put<uint64_t>(site-8,api);
        literal(site,"41ff51204883c428c3");CHECK(FlushInstructionCache(GetCurrentProcess(),reinterpret_cast<void*>(site-14),23));
        invoke=reinterpret_cast<Setter>(site-14);normal();
    }
    void controls(uint32_t mask=0,bool active=false,bool guard=false) {put<uint32_t>(controller,mask);put<uint8_t>(controller+4,active?1:0);put<uint8_t>(controller+5,guard?1:0);}
    void point(uint64_t at,float x,float y,float z) {put<float>(at,x);put<float>(at+4,y);put<float>(at+8,z);}
    void body(float x=0,float y=0,float z=0,float head_z=1.5f) {point(body_world+0x30,x,y,z);point(body_world+90*64+0x30,x,y,z+head_z);}
    void body_yaw(float radians=0) {
        const float cosine=std::cos(radians),sine=std::sin(radians);
        point(body_world,cosine,sine,0);point(body_world+0x10,-sine,cosine,0);point(body_world+0x20,0,0,1);
    }
    void top(uint32_t kind) {put<uint32_t>(c.context+0x1F8,0);put<uint32_t>(c.context+0x1FC,1);request=c.context+0x200;
        put<uint32_t>(request,kind);put<uint32_t>(request+4,c.avatar);put<uint32_t>(request+8,0x444);put<uint32_t>(request+12,c.body);}
    void normal() {
        controls();top(4);body();body_yaw();put<uint8_t>(c.avatar_owner+0x53e8ce,0);put<uint64_t>(camera_object+0x1D0,0);
        put<uint32_t>(c.avatar_owner+0x53e8c0,0);put<uint32_t>(settings+0xae30c,0);
        put<uint64_t>(anim_current+13*8,anim_definition+0x1000+36*16);
        point(c.context+0x0C,1,0,0);point(c.context+0x1C,0,1,0);point(c.context+0x2C,0,0,1);
        point(camera_local,0,0,0);point(camera_world,0,0,0);input[0]=-2;input[1]=0;input[2]=1;input[3]=0;
    }
    void begin() {normal();CHECK(begin_current(&c)==1);}
    void sample(double elapsed=16) {fixture_time+=elapsed;invoke(reinterpret_cast<void*>(c.camera),c.camera_unit,input);}
    void settle() {sample();sample(150);CHECK(approximately(policy.blend,1));}
    NADSC_Stats stats() {NADSC_Stats s{};s.size=sizeof s;s.abi=1;CHECK(NADSC_ReadStats(reserved.load()?active_generation:0,&s)==1);return s;}
};
int main() {
    Fixture f;CHECK(f.stats().installed==0);CHECK(NADSC_Validate(&f.c)==1 && fixture_cas_calls==0);
    CHECK(begin_current(&f.c)==1 && calls==0);CHECK(end_current()==1);pass("read-only preflight; Begin owns dispatch without out-of-frame camera writes");

    // A real failed RPM on an otherwise readable owner span is the only new
    // retryable result. Neither preflight may acquire a token or alter dispatch.
    f.normal();const auto recovery_cas=fixture_cas_calls;const auto recovery_failures=fixture_rpm_failures;
    const auto native_slot=*reinterpret_cast<const uint64_t*>(f.api+0x20);
    fail_rpm_once(f.controller);
    const uint32_t validate_read=NADSC_Validate(&f.c),validate_error=NADSC_Error();
    CHECK(validate_read==0 && validate_error==READ_FAILED && fixture_rpm_failure_remaining==0);
    CHECK(fixture_rpm_failures==recovery_failures+1 && reserved.load()==0 && fixture_cas_calls==recovery_cas);
    CHECK(*reinterpret_cast<const uint64_t*>(f.api+0x20)==native_slot);
    recovery_event("validate_read_failed",validate_read,validate_error,0,fixture_cas_calls-recovery_cas);
    clear_rpm_failure();CHECK(NADSC_Validate(&f.c)==1 && NADSC_Error()==OK);
    fail_rpm_once(f.controller);uint64_t rejected_token=UINT64_MAX;
    const uint32_t begin_read=NADSC_Begin(&f.c,&rejected_token),begin_error=NADSC_Error();
    CHECK(begin_read==0 && begin_error==READ_FAILED && rejected_token==0 && reserved.load()==0);
    CHECK(fixture_rpm_failures==recovery_failures+2 && fixture_rpm_failure_remaining==0 && fixture_cas_calls==recovery_cas);
    CHECK(*reinterpret_cast<const uint64_t*>(f.api+0x20)==native_slot);
    recovery_event("begin_read_failed",begin_read,begin_error,rejected_token,fixture_cas_calls-recovery_cas);
    clear_rpm_failure();pass("real transient owner RPM failure returns code3 without token dispatch mutation or sticky success error");

    // Restore=false leaves a committed inaccessible page. That is an unsafe
    // ownership failure, as are semantic mismatch, invalid and unmapped owners.
    fail_rpm_once(f.controller,false);CHECK(NADSC_Validate(&f.c)==0 && NADSC_Error()==OWNER_MISMATCH);
    CHECK(fixture_rpm_failure_remaining==0 && fixture_rpm_failures==recovery_failures+3);
    MEMORY_BASIC_INFORMATION inaccessible{};CHECK(VirtualQuery(reinterpret_cast<void*>(f.controller),&inaccessible,sizeof inaccessible)==sizeof inaccessible);
    CHECK(inaccessible.State==MEM_COMMIT && inaccessible.Protect==PAGE_NOACCESS);
    DWORD discarded=0;CHECK(VirtualProtect(reinterpret_cast<void*>(f.controller),0x1000,PAGE_READWRITE,&discarded));clear_rpm_failure();
    f.controls(0x20);CHECK(NADSC_Validate(&f.c)==0 && NADSC_Error()==OWNER_MISMATCH);
    rejected_token=UINT64_MAX;CHECK(NADSC_Begin(&f.c,&rejected_token)==0 && rejected_token==0 && NADSC_Error()==OWNER_MISMATCH);
    f.controls();put<uint64_t>(f.c.game+0x301c108,1);
    CHECK(NADSC_Validate(&f.c)==0 && NADSC_Error()==OWNER_MISMATCH);
    const uint64_t unmapped=allocate(0x1000);CHECK(VirtualFree(reinterpret_cast<void*>(unmapped),0,MEM_RELEASE));
    put<uint64_t>(f.c.game+0x301c108,unmapped);CHECK(NADSC_Validate(&f.c)==0 && NADSC_Error()==OWNER_MISMATCH);
    put<uint64_t>(f.c.game+0x301c108,f.controller);
    const uint8_t original_code=*reinterpret_cast<const uint8_t*>(f.c.exe+0x2dd880);
    put<uint8_t>(f.c.exe+0x2dd880,0);CHECK(NADSC_Validate(&f.c)==0 && NADSC_Error()==CODE_MISMATCH);
    put<uint8_t>(f.c.exe+0x2dd880,original_code);
    CHECK(fixture_cas_calls==recovery_cas && reserved.load()==0 && *reinterpret_cast<const uint64_t*>(f.api+0x20)==native_slot);
    CHECK(NADSC_Validate(&f.c)==1 && NADSC_Error()==OK);
    pass("inaccessible mapped unmapped invalid semantic and code failures remain unsafe after a transient read error");

    // The armed path must forward the original native6 frame and keep its lease
    // only for cleanup; classification comes from the public stats export.
    f.begin();f.top(6);float recovery_frame[20]{.12f,.04f,1.38f};recovery_frame[3]=-.0f;
    const uint32_t recovery_nan=0x7fc01234;std::memcpy(recovery_frame+17,&recovery_nan,4);
    uint8_t recovery_copy[80]{};std::memcpy(recovery_copy,recovery_frame,80);
    const auto armed_cas=fixture_cas_calls;const auto armed_failures=fixture_rpm_failures;fail_rpm_once(f.controller);
    fixture_time+=16;f.invoke(reinterpret_cast<void*>(f.c.camera),f.c.camera_unit,recovery_frame);
    const auto read_fault_stats=f.stats();
    const bool recovery_exact=records[calls-1].input==recovery_frame && std::memcmp(records[calls-1].bits,recovery_copy,16)==0
        && std::memcmp(recovery_frame,recovery_copy,80)==0;
    CHECK(recovery_exact && read_fault_stats.armed==0 && read_fault_stats.installed==1 && read_fault_stats.error==READ_FAILED);
    CHECK(fixture_rpm_failure_remaining==0 && fixture_rpm_failures==armed_failures+1 && fixture_cas_calls==armed_cas && reserved.load()==1);
    recovery_event("callback_read_failed",1,read_fault_stats.error,active_generation,fixture_cas_calls-armed_cas,recovery_exact,&read_fault_stats);
    clear_rpm_failure();CHECK(end_current()==1 && reserved.load()==0 && NADSC_Error()==OK);
    CHECK(NADSC_Validate(&f.c)==1 && NADSC_Error()==OK);
    pass("armed native6 owner RPM failure forwards the exact native frame and disarms with code3 until acknowledged End");

    // Start both request classes directly from an actual code3 callback, so a
    // failed legacy bool export cannot expose an unrelated old retryable error.
    for(bool invalid_output:{false,true}) {
        f.begin();f.top(6);fail_rpm_once(f.controller);f.sample();
        CHECK(f.stats().error==READ_FAILED && !armed.load());clear_rpm_failure();
        if(invalid_output) {
            CHECK(NADSC_KickStats46(active_generation,reinterpret_cast<NADSC_KickStats46Data*>(1))==0);
            CHECK(NADSC_Error()==INVALID_CONFIG);
            CHECK(NADSC_FreeAim(active_generation+1,0)==0 && NADSC_Error()==TOKEN_MISMATCH);
        }else {
            NADSC_FreeStats stale_stats{};
            CHECK(NADSC_FreeAimStats(active_generation+1,&stale_stats)==0 && NADSC_Error()==TOKEN_MISMATCH);
            CHECK(NADSC_Profile47(active_generation,1001)==0 && NADSC_Error()==INVALID_CONFIG);
        }
        CHECK(end_current()==1);
    }
    pass("legacy stale-token invalid-output and out-of-range requests replace prior actual code3 with their own code17 or1");

    // Optional handoff-history reads have no authority to make a later semantic
    // owner mismatch retryable. The +4 address is the allocated controller page,
    // but is read here by optional sampling rather than the terminal owner proof.
    for(bool lose_owner:{false,true}) {
        f.begin();f.top(6);
        // This behavior-only fixture invokes a synthetic machine-code caller,
        // not the captured presentation callsite required by the public API.
        // Enable optional history privately, as the existing handoff cases do;
        // Validate/Begin/ReadStats fault evidence above uses actual exports.
        policy.presentation_enabled=true;
        const auto optional_failures=fixture_rpm_failures;fail_rpm_once(f.controller+4);
        uint32_t saved_generation_word=0;
        if(lose_owner){CHECK(value(f.generations+3,saved_generation_word));fixture_before_history_mutation=f.generations+3;fixture_before_history_value=2;}
        fixture_time+=16;f.invoke(reinterpret_cast<void*>(f.c.camera),f.c.camera_unit,recovery_frame);
        const auto optional_stats=f.stats();
        CHECK(records[calls-1].input==recovery_frame && std::memcmp(recovery_frame,recovery_copy,80)==0);
        CHECK(fixture_rpm_failure_remaining==0 && fixture_rpm_failures==optional_failures+1);
        CHECK(optional_stats.armed==(lose_owner?0u:1u) && optional_stats.error==(lose_owner?OWNER_MISMATCH:OK));
        if(lose_owner){CHECK(fixture_before_history_mutation==0);put<uint32_t>(f.generations+3,saved_generation_word);}
        clear_rpm_failure();CHECK(end_current()==1);
    }
    pass("optional native6 history RPM failure neither disarms a valid owner nor taints a later semantic owner mismatch as retryable");

    f.begin();f.settle();const auto offsets_cas=fixture_cas_calls;
    CHECK(NADSC_SetOffsets(active_generation,.1f,-.1f,.02f)==1);f.sample();
    CHECK(approximately(last(0),.1f)&&approximately(last(1),-.1f)&&approximately(last(2),1.52f));
    CHECK(policy.blend==1 && fixture_cas_calls==offsets_cas);
    CHECK(NADSC_SetOffsets(active_generation+1,.2f,0,0)==0 && policy.side==.1f);
    CHECK(NADSC_SetOffsets(active_generation,.6f,0,0)==0 && policy.side==.1f);
    f.top(6);f.sample();CHECK(records[calls-1].input==f.input);
    CHECK(end_current()==1);CHECK(NADSC_SetOffsets(active_generation,0,0,0)==0);
    pass("owned live XYZ offsets preserve blend and dispatch, reject stale/range writes, and leave native ADS exact");
    for(uint32_t kind:{4u,6u}) {
        f.normal();f.top(kind);f.controls(0x20);const auto prior_cas=fixture_cas_calls;uint64_t rejected=99;
        CHECK(NADSC_Validate(&f.c)==0 && NADSC_Error()==OWNER_MISMATCH);
        CHECK(NADSC_Begin(&f.c,&rejected)==0 && rejected==0 && reserved.load()==0 && fixture_cas_calls==prior_cas);
    }pass("observed vault mask cannot Validate or Begin a camera lease in either camera kind");
    f.begin();f.sample();CHECK(approximately(last(0),-2) && approximately(last(2),1));f.sample(75);
    CHECK(approximately(policy.blend,.5f) && approximately(last(0),-1) && approximately(last(1),.09f));
    f.sample(75);CHECK(approximately(last(0),0) && approximately(last(1),.18f) && approximately(last(2),1.54f));
    CHECK(f.stats().replaced==3 && f.stats().head_distance==1.5f);pass("smoothstep ingress uses fresh head and current native offset");
    float before[4]{};std::memcpy(before,f.input,16);f.body(10,20,3);f.input[0]=8;f.input[1]=20;f.input[2]=4;
    f.sample();CHECK(approximately(last(0),10) && approximately(last(1),20.18f) && approximately(last(2),4.54f));
    std::memcpy(before,f.input,16);f.sample();CHECK(std::memcmp(before,f.input,16)==0 && approximately(last(0),10));
    pass("root movement tracks immediately; source untouched and no positional accumulation");CHECK(end_current()==1);
    f.begin();f.point(f.body_world+90*64+0x30,.2f,.1f,1.5f);f.settle();
    CHECK(approximately(last(0),.2f) && approximately(last(1),.28f));
    f.body(10,20,3);f.body_yaw(1.5707963268f);f.point(f.body_world+90*64+0x30,9.9f,20.2f,4.5f);
    f.input[0]=8;f.input[1]=20;f.input[2]=4;f.sample();
    CHECK(approximately(last(0),9.9f) && approximately(last(1),20.38f) && approximately(last(2),4.54f));
    CHECK(approximately(policy.relative_head[0],.2f) && approximately(policy.relative_head[1],.1f));
    pass("fresh body-root translation and rotation carry damped local head without turn or movement lag");CHECK(end_current()==1);
    f.begin();f.settle();f.body(0,0,0,.7f);f.sample(16);CHECK(last(2)<=.80f && last(2)>=.73f);
    pass("head-relative bob smoothing lag is capped at six centimeters");CHECK(end_current()==1);
    f.begin();f.settle();
    for(unsigned frame=0;frame<60;++frame) {
        const float x=static_cast<float>(frame)*.01f,bob=frame%2?.02f:-.02f;
        f.body(x,0,0,1.5f+bob);f.input[0]=x-2;f.sample();
        CHECK(approximately(last(0),x) && std::fabs(last(2)-1.54f)<.004f);
    }
    pass("rapid small action bob is damped while fresh root travel remains exact");CHECK(end_current()==1);
    f.begin();f.settle();const uint32_t nan=0x7fc01234;std::memcpy(&f.input[3],&nan,4);f.sample();CHECK(records[calls-1].bits[3]==nan);
    pass("padding W stays bit-exact including NaN sentinel");CHECK(end_current()==1);
    f.begin();f.settle();f.point(f.c.context+0x1C,1,0,0);f.point(f.c.context+0x0C,0,-1,0);f.sample();
    CHECK(approximately(last(0),.18f) && approximately(last(1),0));pass("bounded forward/up offset uses verified native view basis");CHECK(end_current()==1);
    f.begin();f.settle();
    for(float pitch:{-.9f,.9f,1.5707963268f}) {
        const float c=std::cos(pitch),s=std::sin(pitch);
        f.point(f.c.context+0x0C,1,0,0);f.point(f.c.context+0x1C,0,c,s);f.point(f.c.context+0x2C,0,-s,c);f.sample();
        CHECK(approximately(last(0),0) && approximately(last(1),.18f) && approximately(last(2),1.54f));
    }
    f.point(f.c.context+0x0C,.8f,0,-.6f);f.point(f.c.context+0x1C,0,1,0);f.point(f.c.context+0x2C,.6f,0,.8f);f.sample();
    CHECK(approximately(last(0),0) && approximately(last(1),.18f) && approximately(last(2),1.54f));
    pass("pitch and roll do not orbit the clearance or eye height; vertical view uses current body yaw");CHECK(end_current()==1);
    f.begin();f.settle();const uint64_t old_replaced=replaced.load();f.top(6);put<uint64_t>(f.camera_object+0x1D0,0x1234);
    f.sample();CHECK(records[calls-1].input==f.input && std::memcmp(records[calls-1].bits,f.input,16)==0);
    CHECK(f.stats().native6_forwarded==1 && replaced.load()==old_replaced && armed.load()==1);
    pass("native6 forwards exact pointer and bits even in another parent space");
    f.top(4);put<uint64_t>(f.camera_object+0x1D0,0);f.sample();
    CHECK(policy.blend==1 && approximately(last(0),0) && approximately(last(1),.18f) && approximately(last(2),1.54f));
    pass("first normal4 frame after native6 is at fresh head without TPV retreat or local-space reuse");CHECK(end_current()==1);
    f.begin();f.top(6);f.sample();f.top(4);put<uint64_t>(f.camera_object+0x1D0,0x1234);f.sample();
    CHECK(policy.native6_seen && records[calls-1].input==f.input);put<uint64_t>(f.camera_object+0x1D0,0);f.sample();
    CHECK(policy.blend==1 && approximately(last(2),1.54f));pass("brief parent-space settling preserves recent native6 handoff");CHECK(end_current()==1);
    for(unsigned mode=0;mode<5;++mode) {
        f.begin();f.top(6);f.sample();f.top(4);
        if(mode==0)f.top(12);if(mode==1)f.controls(1);if(mode==2)put<uint64_t>(f.anim_current+13*8,f.anim_definition+0x1000+103*16);
        if(mode==3)put<uint32_t>(f.request+4,f.c.avatar+1);f.sample(mode==4?500:16);
        CHECK(!policy.native6_seen);f.top(4);f.controls();put<uint64_t>(f.anim_current+13*8,f.anim_definition+0x1000+36*16);
        f.sample();CHECK(policy.blend<1 && records[calls-1].input!=nullptr);CHECK(end_current()==1);
    }pass("unsupported foreign unsafe death and long gaps discard stale native6 ingress shortcut");
    f.begin();f.settle();f.sample(500);CHECK(policy.blend==0 && records[calls-1].bits[0]==*reinterpret_cast<uint32_t*>(f.input));
    pass("long frame gap resets interpolation instead of replaying old world positions");CHECK(end_current()==1);
    // A guard alone is tolerated for 250 ms after the last ordinary first-person frame, then forwards as before.
    f.begin();f.settle();f.controls(0,false,true);f.sample();CHECK(approximately(last(2),1.54f) && policy.guard_grace_frames==1);
    f.sample(120);CHECK(approximately(last(2),1.54f));f.sample(120);f.sample(16);CHECK(records[calls-1].input==f.input);
    f.sample(16);CHECK(records[calls-1].input==f.input);CHECK(end_current()==1);
    f.begin();f.settle();for(uint32_t mask:{1u,3u,4u,8u,0x10u,0x22u,0x30u,0x40u,0x60u,0x80u}) {f.controls(mask);f.sample();CHECK(records[calls-1].input==f.input && armed.load()==1);}
    f.sample(300);f.controls(0,false,true);f.sample();CHECK(records[calls-1].input==f.input);f.controls(2);f.sample();f.sample(150);
    CHECK(approximately(last(2),1.54f));put<uint8_t>(f.c.avatar_owner+0x53e8ce,4);f.sample();CHECK(records[calls-1].input==f.input);
    pass("mask2 allows normal head anchor; unknown masks, a lasting guard and seated states forward; a brief guard keeps the head anchor");CHECK(end_current()==1);
    f.begin();f.top(6);f.controls(0x20);float vault_source[4]{};std::memcpy(vault_source,f.input,16);f.sample();
    CHECK(records[calls-1].input==f.input && std::memcmp(records[calls-1].bits,vault_source,16)==0 && replaced.load()==0);
    f.top(4);f.sample();
    CHECK(armed.load()==1 && policy.safe==false && policy.fallback_safe && policy.blend==1 && replaced.load()==1);
    CHECK(approximately(last(0),0) && approximately(last(1),.18f) && approximately(last(2),1.54f) && std::memcmp(vault_source,f.input,16)==0);
    pass("owned native6 to on-foot vault normal4 anchors the first frame while native6 and input remain exact");CHECK(end_current()==1);
    f.begin();f.top(6);f.sample();f.top(4);f.controls(0x20);put<uint64_t>(f.camera_object+0x1D0,0x1234);f.sample();
    CHECK(policy.native6_seen && records[calls-1].input==f.input && NADSC_Error()==SPACE_INVALID);
    put<uint64_t>(f.camera_object+0x1D0,0);f.sample();CHECK(policy.blend==1 && approximately(last(2),1.54f));
    pass("vault fallback waits for verified world space without exposing a fresh TPV ingress");CHECK(end_current()==1);
    for(unsigned mode=0;mode<8;++mode) {
        f.begin();f.settle();f.controls(0x20);const auto unchanged=replaced.load();uint32_t saved_hash=0;
        if(mode==0)put<uint64_t>(f.anim_current+13*8,f.anim_definition+0x1000+103*16);
        if(mode==1)f.controls(0x20,false,true);if(mode==2)put<uint8_t>(f.c.avatar_owner+0x53e8ce,4);
        if(mode==3)put<uint64_t>(f.camera_object+0x1D0,0x1234);if(mode==4)f.point(camera_world,1,0,0);
        if(mode==5) {CHECK(value(f.hashes+90*4,saved_hash));put<uint32_t>(f.hashes+90*4,0);}
        if(mode==6)f.top(7);if(mode==7)put<uint32_t>(f.request+4,f.c.avatar+1);
        f.sample();CHECK(armed.load()==1 && records[calls-1].input==f.input && replaced.load()==unchanged);
        if(mode==5)put<uint32_t>(f.hashes+90*4,saved_hash);CHECK(end_current()==1);
    }pass("vault exception retains on-foot graph owner space guard and seated exclusions");
    f.begin();f.settle();for(uint64_t state:{f.anim_definition+0x1000+103*16,static_cast<uint64_t>(0),f.anim_definition+0x1FFFF}) {
        put<uint64_t>(f.anim_current+13*8,state);f.sample();CHECK(armed.load()==1 && records[calls-1].input==f.input && NADSC_Error()==ON_FOOT_REQUIRED);}
    put<uint64_t>(f.anim_current+13*8,f.anim_definition+0x1000+36*16);f.sample();f.sample(150);CHECK(approximately(last(2),1.54f));
    put<uint32_t>(f.anim_definition+12,0x1000+36*16);f.sample();CHECK(records[calls-1].input==f.input);
    put<uint32_t>(f.anim_definition+12,0x1000);put<uint32_t>(f.anim_graph+4,30);f.sample();CHECK(records[calls-1].input==f.input);
    put<uint32_t>(f.anim_graph+4,31);pass("positive on-foot state36 required; death103 null unknown aliased and wrong graph states forward");CHECK(end_current()==1);
    f.normal();put<uint64_t>(f.anim_current+13*8,f.anim_definition+0x1000+3*16);
    put<uint32_t>(f.c.avatar_owner+0x53e8c0,0x220A);put<uint32_t>(f.settings+0xae30c,3);
    CHECK(NADSC_Validate(&f.c)==1 && begin_current(&f.c)==1);f.settle();
    CHECK(armed.load()==1 && approximately(last(2),1.54f) && NADSC_Error()==OK);
    f.top(6);f.sample();CHECK(records[calls-1].input==f.input && native6_forwarded.load()==1);
    f.top(4);f.sample();CHECK(approximately(last(2),1.54f) && policy.blend==1);
    CHECK(end_current()==1);pass("observed bridge state3 with scene3 and actual combat-role2 anchors normal4 and preserves native6 exactly");
    for(uint32_t role:{0U,4U,6U,0x220CU,0x220EU}) {
        f.begin();f.settle();put<uint64_t>(f.anim_current+13*8,f.anim_definition+0x1000+3*16);
        put<uint32_t>(f.c.avatar_owner+0x53e8c0,role);put<uint32_t>(f.settings+0xae30c,3);f.sample();
        CHECK(records[calls-1].input==f.input && NADSC_Error()==ON_FOOT_REQUIRED && armed.load()==1 && !policy.tracking);
        CHECK(end_current()==1);
    }pass("ordinary ship role4, absent role and conflicting role bits never receive the bridge exception");
    for(unsigned mode=0;mode<5;++mode) {
        f.begin();f.settle();put<uint64_t>(f.anim_current+13*8,f.anim_definition+0x1000+(mode==3?4:3)*16);
        put<uint32_t>(f.c.avatar_owner+0x53e8c0,0x220A);put<uint32_t>(f.settings+0xae30c,mode<3?mode:3);
        if(mode==4)put<uint32_t>(f.anim_definition+12,0x1000+3*16);
        f.sample();CHECK(records[calls-1].input==f.input && NADSC_Error()==ON_FOOT_REQUIRED && armed.load()==1);
        if(mode==4)put<uint32_t>(f.anim_definition+12,0x1000);CHECK(end_current()==1);
    }pass("bridge permission does not admit other scenes, unknown states or first-index aliases");
    for(unsigned mutation=0;mutation<5;++mutation) {
        f.begin();f.settle();put<uint64_t>(f.anim_current+13*8,f.anim_definition+0x1000+3*16);
        put<uint32_t>(f.c.avatar_owner+0x53e8c0,0x220A);put<uint32_t>(f.settings+0xae30c,3);
        fixture_bridge_mutation=mutation==0?f.c.avatar_owner+0x53e8c0:mutation==1?f.settings+0xae30c
            :mutation==2?f.generations+3:mutation==3?f.anim_graph+4:f.body_object+0x358;
        uint32_t saved=0;CHECK(value(fixture_bridge_mutation,saved));const uint64_t changed_at=fixture_bridge_mutation;
        fixture_bridge_value=mutation==0?0x220C:mutation==1?4:mutation==2?saved+1:mutation==3?30:0;
        f.sample();CHECK(fixture_bridge_mutation==0 && records[calls-1].input==f.input && NADSC_Error()==ON_FOOT_REQUIRED && armed.load()==1);
        put<uint32_t>(changed_at,saved);CHECK(end_current()==1);
    }pass("bridge gate rereads role scene body generation resource and graph before any head substitution");
    f.begin();f.settle();put<uint32_t>(f.c.avatar_owner+0x53e8c0,0x220A);put<uint32_t>(f.settings+0xae30c,3);
    f.sample();CHECK(approximately(last(2),1.54f) && NADSC_Error()==OK);
    put<uint32_t>(f.c.avatar_owner+0x53e8c0,0x220C);put<uint64_t>(f.c.game+0x2ec4730,0);
    f.sample();CHECK(approximately(last(2),1.54f) && NADSC_Error()==OK);CHECK(end_current()==1);
    put<uint64_t>(f.c.game+0x2ec4730,f.settings);
    pass("mission state36 remains independent of bridge scene reads and control-role bits");
    f.begin();f.settle();const auto replaced_before=replaced.load();setter_hook(reinterpret_cast<void*>(f.c.camera),f.c.camera_unit,f.input);
    f.invoke(reinterpret_cast<void*>(f.c.camera+64),f.c.camera_unit,f.input);f.invoke(reinterpret_cast<void*>(f.c.camera),f.c.camera_unit+1,f.input);
    CHECK(replaced.load()==replaced_before && armed.load()==1 && records[calls-1].input==f.input);
    pass("foreign caller camera and UnitRef forward exactly without changing own state");CHECK(end_current()==1);
    f.begin();f.settle();for(uint32_t kind:{0u,1u,7u,12u}) {f.top(kind);f.sample();CHECK(armed.load()==1 && policy.blend==0 && records[calls-1].input==f.input);}
    f.top(4);put<uint32_t>(f.request+4,f.c.avatar+1);f.sample();CHECK(armed.load()==1 && records[calls-1].input==f.input);
    put<uint32_t>(f.request+4,f.c.avatar);f.sample();f.sample(150);CHECK(approximately(last(2),1.54f));
    pass("unsupported or foreign request is native pass-through; stable own camera resumes");CHECK(end_current()==1);
    f.begin();f.settle();const auto stale=active_generation;CHECK(end_current()==1);f.begin();uint64_t busy=99;
    CHECK(NADSC_Begin(&f.c,&busy)==0 && busy==0 && NADSC_End(stale)==0 && armed.load()==1);
    NADSC_Stats s{};s.size=sizeof s;s.abi=1;CHECK(NADSC_ReadStats(0,&s)==0 && NADSC_ReadStats(stale,&s)==0);
    pass("BUSY and stale tokens cannot affect a later reservation");CHECK(end_current()==1);
    for(unsigned mode=0;mode<6;++mode) {
        f.begin();f.settle();uint64_t at=0;uint64_t saved=0;size_t length=0;
        if(mode==0){at=f.descriptor;length=4;}if(mode==1){at=f.generations+3;length=1;}if(mode==2){at=f.units+3*8;length=8;}
        if(mode==3){at=f.c.context;length=8;}if(mode==4){at=f.generations+4;length=1;}if(mode==5){at=f.c.context+8;length=4;}
        if(mode==6){at=f.request+4;length=4;}std::memcpy(&saved,reinterpret_cast<void*>(at),length);
        const uint64_t changed=saved+1;std::memcpy(reinterpret_cast<void*>(at),&changed,length);f.sample();
        CHECK(armed.load()==0 && records[calls-1].input==f.input);std::memcpy(reinterpret_cast<void*>(at),&saved,length);CHECK(end_current()==1);
    }pass("avatar body camera generation object and context ownership changes disarm passively");
    for(unsigned mode=0;mode<4;++mode) {
        f.begin();f.settle();uint64_t at=mode==0?f.hashes+90*4:mode==1?f.links+90*4:mode==2?f.body_object+0x70:f.body_object+0xA0;
        const size_t length=mode==3?8:4;uint64_t saved=0;std::memcpy(&saved,reinterpret_cast<void*>(at),length);
        const uint64_t changed=saved+1;std::memcpy(reinterpret_cast<void*>(at),&changed,length);f.sample();
        CHECK(armed.load()==1 && NADSC_Error()==GRAPH_MISMATCH && records[calls-1].input==f.input);
        std::memcpy(reinterpret_cast<void*>(at),&saved,length);CHECK(end_current()==1);
    }pass("per-frame head hash parent graph count and array identity guards");
    f.normal();put<uint32_t>(f.hashes+91*4,0x8C5570C9);CHECK(NADSC_Validate(&f.c)==0);put<uint32_t>(f.hashes+91*4,0);
    put<uint32_t>(f.hashes+90*4,0);CHECK(NADSC_Validate(&f.c)==0);put<uint32_t>(f.hashes+90*4,0x8C5570C9);
    pass("duplicate or absent head cannot arm");
    f.begin();f.settle();put<uint64_t>(f.camera_object+0x1D0,0x111);f.sample();CHECK(armed.load()==1 && NADSC_Error()==SPACE_INVALID);CHECK(end_current()==1);
    f.normal();f.point(camera_world,1,0,0);CHECK(NADSC_Validate(&f.c)==0 && NADSC_Error()==SPACE_INVALID);
    pass("parented or different local/world camera positions refuse head world coordinates");
    for(unsigned mode=0;mode<4;++mode) {f.begin();f.settle();if(mode==0)f.input[0]=NAN;
        if(mode==1)f.point(f.c.context+0x1C,1,1,1);if(mode==2)f.body(0,0,0,4);if(mode==3)f.input[0]=100;
        f.sample();CHECK(armed.load()==1 && records[calls-1].input==f.input);CHECK(end_current()==1);}
    pass("nonfinite invalid basis implausible head and remote camera forward while retaining stable lease");
    f.begin();f.settle();f.point(f.body_world,2,0,0);f.sample();
    CHECK(records[calls-1].input==f.input && armed.load()==1 && NADSC_Error()==GRAPH_MISMATCH);
    pass("invalid body-root basis forwards native instead of damping in an unproven frame");CHECK(end_current()==1);
    for(uint64_t at:{f.c.exe+0x2dd880,f.c.exe+0x1f2f60,f.c.exe+0x28d540,f.c.game+0x128ec65}) {
        f.normal();uint8_t b=0;CHECK(value(at,b));put<uint8_t>(at,b^1);CHECK(begin_current(&f.c)==0 && reserved.load()==0);put<uint8_t>(at,b);
    }pass("independent captured setter world-pose graph-getter and callsite bytes required");
    f.normal();fixture_slot_readonly=true;CHECK(begin_current(&f.c)==0);fixture_slot_readonly=false;
    fixture_foreign_cas_at=fixture_cas_calls+1;fixture_foreign_value=reinterpret_cast<uint64_t>(foreign_setter);CHECK(begin_current(&f.c)==0 && reserved.load()==0);
    uint64_t slot_value=0;CHECK(value(f.api+0x20,slot_value) && slot_value==fixture_foreign_value);fixture_foreign_cas_at=0;
    put<uint64_t>(f.api+0x20,reinterpret_cast<uint64_t>(synthetic_setter));pass("read-only slot and foreign CAS owner reject without overwriting foreign dispatch");
    f.normal();fixture_mutate_after_cas=f.request+4;fixture_mutation_value=f.c.avatar+1;fixture_cas_fail_at=fixture_cas_calls+2;
    CHECK(begin_current(&f.c)==2 && active_generation && reserved.load()==1 && armed.load()==0);
    fixture_mutate_after_cas=0;fixture_cas_fail_at=0;fixture_slot_unreadable=true;CHECK(end_current()==0 && reserved.load()==1);
    fixture_slot_unreadable=false;CHECK(end_current()==1 && reserved.load()==0);pass("partial Begin2 retains token for retryable owned cleanup");
    f.begin();fixture_slot_readonly=true;CHECK(end_current()==0 && reserved.load()==1);fixture_slot_readonly=false;CHECK(end_current()==1);
    f.begin();put<uint64_t>(f.api+0x20,reinterpret_cast<uint64_t>(foreign_setter));CHECK(end_current()==1);
    CHECK(value(f.api+0x20,slot_value) && slot_value==reinterpret_cast<uint64_t>(foreign_setter));put<uint64_t>(f.api+0x20,reinterpret_cast<uint64_t>(synthetic_setter));
    pass("End retries its own read-only slot and preserves foreign replacement");
    f.begin();f.settle();const auto calls_before_end=calls;CHECK(end_current()==1 && calls==calls_before_end);
    f.sample();CHECK(records[calls-1].input==f.input);pass("End performs no cached position replay and resident cached callbacks forward");
    f.begin();f.settle();const NADSC_Stats completed=f.stats();f.body(0,0,0,1.6f);
    setter_reached=CreateEventW(nullptr,TRUE,FALSE,nullptr);setter_continue=CreateEventW(nullptr,TRUE,FALSE,nullptr);
    HANDLE stats_done=CreateEventW(nullptr,TRUE,FALSE,nullptr);CHECK(setter_reached && setter_continue && stats_done);
    std::thread display_writer([&]{f.sample();});CHECK(WaitForSingleObject(setter_reached,1000)==WAIT_OBJECT_0);
    armed.store(0,std::memory_order_release);error(OWNER_MISMATCH);
    NADSC_Stats concurrent{};concurrent.size=sizeof concurrent;concurrent.abi=1;uint32_t stats_result=0;
    std::thread display_reader([&]{stats_result=NADSC_ReadStats(active_generation,&concurrent);SetEvent(stats_done);});
    CHECK(WaitForSingleObject(stats_done,1000)==WAIT_OBJECT_0);
    CHECK(stats_result==1 && concurrent.installed==1 && concurrent.armed==0 && concurrent.error==OWNER_MISMATCH
        && concurrent.blend==completed.blend && concurrent.head_distance==completed.head_distance && concurrent.last_dt==completed.last_dt);
    NADSC_Stats invalid{};invalid.size=sizeof invalid;invalid.abi=1;
    CHECK(NADSC_ReadStats(active_generation+1,&invalid)==0 && NADSC_Error()==TOKEN_MISMATCH);
    invalid.abi=2;CHECK(NADSC_ReadStats(active_generation,&invalid)==0 && NADSC_Error()==INVALID_CONFIG);
    invalid.abi=1;invalid.size=sizeof invalid-4;CHECK(NADSC_ReadStats(active_generation,&invalid)==0);
    CHECK(NADSC_ReadStats(active_generation,reinterpret_cast<NADSC_Stats*>(1))==0);
    SetEvent(setter_continue);display_writer.join();display_reader.join();
    CloseHandle(setter_reached);CloseHandle(setter_continue);CloseHandle(stats_done);setter_reached=nullptr;setter_continue=nullptr;
    const auto newly_completed=f.stats();CHECK(newly_completed.head_distance==1.6f && newly_completed.armed==0);
    CHECK(end_current()==1);const auto ended_display=f.stats();CHECK(ended_display.blend==0 && ended_display.last_dt==0);
    pass("camera ReadStats completes while setter is blocked; health is fresh and diagnostics publish only after completion; End publishes reset");

    f.begin();f.settle();const auto coherent=f.stats();display_sequence.fetch_add(1,std::memory_order_seq_cst);
    display_head_distance.store(2.9f,std::memory_order_seq_cst);const auto interrupted=f.stats();
    CHECK(interrupted.blend==coherent.blend && interrupted.head_distance==coherent.head_distance && interrupted.last_dt==coherent.last_dt);
    display_head_distance.store(policy.head_distance,std::memory_order_seq_cst);display_sequence.fetch_add(1,std::memory_order_seq_cst);
    CHECK(end_current()==1);f.begin();const auto fresh_display=f.stats();
    CHECK(fresh_display.blend==0 && fresh_display.last_dt==0 && fresh_display.head_distance==1.5f);
    uint64_t busy_display=UINT64_MAX;CHECK(NADSC_Begin(&f.c,&busy_display)==0 && busy_display==0);
    const auto after_busy=f.stats();CHECK(after_busy.blend==fresh_display.blend && after_busy.head_distance==fresh_display.head_distance
        && after_busy.last_dt==fresh_display.last_dt && after_busy.error==BUSY);
    CHECK(end_current()==1);pass("camera odd publication uses complete cache; new generation resets and BUSY preserves the current tuple");

    f.begin();f.settle();
    fixture_before_policy_reached=CreateEventW(nullptr,TRUE,FALSE,nullptr);fixture_continue_policy=CreateEventW(nullptr,TRUE,FALSE,nullptr);
    fixture_begin_display_reached=CreateEventW(nullptr,TRUE,FALSE,nullptr);fixture_continue_begin=CreateEventW(nullptr,TRUE,FALSE,nullptr);
    CHECK(fixture_before_policy_reached && fixture_continue_policy && fixture_begin_display_reached && fixture_continue_begin);
    std::thread queued_callback([&]{f.sample();});CHECK(WaitForSingleObject(fixture_before_policy_reached,1000)==WAIT_OBJECT_0);
    CHECK(end_current()==1);f.normal();f.body(0,0,0,1.9f);uint32_t new_begin_result=0;
    std::thread new_begin([&]{new_begin_result=begin_current(&f.c);});
    CHECK(WaitForSingleObject(fixture_begin_display_reached,1000)==WAIT_OBJECT_0);
    const uint32_t new_sequence=display_sequence.load(std::memory_order_seq_cst);
    CHECK(display_head_distance.load(std::memory_order_seq_cst)==1.9f);
    SetEvent(fixture_continue_policy);queued_callback.join();
    CHECK(display_sequence.load(std::memory_order_seq_cst)==new_sequence && display_head_distance.load(std::memory_order_seq_cst)==1.9f);
    SetEvent(fixture_continue_begin);new_begin.join();CHECK(new_begin_result==1);
    CloseHandle(fixture_before_policy_reached);CloseHandle(fixture_continue_policy);
    CloseHandle(fixture_begin_display_reached);CloseHandle(fixture_continue_begin);
    fixture_before_policy_reached=nullptr;fixture_continue_policy=nullptr;fixture_begin_display_reached=nullptr;fixture_continue_begin=nullptr;
    CHECK(f.stats().head_distance==1.9f && f.stats().blend==0 && end_current()==1);
    pass("a callback queued before End cannot publish old diagnostics over a new reserved generation");

    f.begin();f.settle();setter_reached=CreateEventW(nullptr,TRUE,FALSE,nullptr);setter_continue=CreateEventW(nullptr,TRUE,FALSE,nullptr);
    std::thread writer([&]{f.sample();});CHECK(WaitForSingleObject(setter_reached,1000)==WAIT_OBJECT_0);
    std::atomic<bool> finished{false};std::thread ending([&]{CHECK(end_current()==1);finished.store(true);});
    Sleep(20);CHECK(!finished.load());SetEvent(setter_continue);writer.join();ending.join();
    CloseHandle(setter_reached);CloseHandle(setter_continue);setter_reached=nullptr;setter_continue=nullptr;
    pass("End drains the actual adjusted native setter before restoring dispatch");

    const uint64_t fps=allocate(0x1000),fps_world=allocate(63*64),fps_hashes=allocate(63*4),fps_links=allocate(63*4);
    put<uint64_t>(f.units+5*8,fps);put<uint8_t>(f.generations+5,1);put<uint32_t>(f.c.avatar_owner+0x53e9f8,0x400005);
    put<uint32_t>(fps+0x70,63);put<uint64_t>(fps+0x88,fps_world);put<uint64_t>(fps+0xA0,fps_hashes);put<uint64_t>(fps+0x98,fps_links);
    put<uint32_t>(fps_hashes+50*4,0x60ED8C39);put<uint32_t>(fps_links+50*4,0x40001);
    const float world_identity[16]{1,0,0,0,0,1,0,0,0,0,1,0,0,0,0,1};
    FreeAim::Q native_q{};
    // The old optional render-only features must never affect a native6 frame.
    f.normal();f.begin();f.top(6);put<uint64_t>(f.camera_object+0x1D0,fps);
    put<uint64_t>(f.camera_object+0x78,fps_world);put<uint64_t>(f.camera_object+0x98,f.links);put<uint32_t>(f.links,0x00320002);
    put(fps_world+50*64,world_identity);put<uint32_t>(f.c.avatar_owner+0x53e9f8,0x400005);
    CHECK(NADSC_FreeAim(active_generation,1000)==0 && NADSC_Error()==INVALID_CONFIG);
    CHECK(NADSC_SetKick46(active_generation,1)==0 && NADSC_Error()==INVALID_CONFIG);
    CHECK(NADSC_SetCameraMotion47(active_generation,.01f,0,0,0,0,0)==0 && NADSC_Error()==INVALID_CONFIG);
    CHECK(NADSC_FreeAim(active_generation,0)==1 && NADSC_SetKick46(active_generation,0)==1);
    CHECK(NADSC_SetCameraMotion47(active_generation,0,0,0,0,0,0)==1);
    pass("legacy render-only activation rejects honestly while zero cleanup remains ABI compatible");
    // Set directly to prove even already-active legacy requests cannot mutate.
    policy.presentation_enabled=true;policy.free_until=fixture_time+3000;policy.kick_enabled=true;
    for(unsigned a=0;a<6;++a)policy.motion[a]=.02f;
    float native_frame[20]{.12f,.04f,1.38f};native_frame[3]=-.0f;
    native_q=FreeAim::look(2.4f,-.8f);std::memcpy(native_frame+16,&native_q,16);
    uint8_t frame_copy[80]{};std::memcpy(frame_copy,native_frame,80);
    for(bool ads:{false,true}) {
        f.controls(0,ads);fixture_time+=16;f.invoke(reinterpret_cast<void*>(f.c.camera),f.c.camera_unit,native_frame);
        CHECK(records[calls-1].input==native_frame && std::memcmp(frame_copy,native_frame,80)==0);
        CHECK(std::memcmp(records[calls-1].bits,native_frame,16)==0 && policy.free_applied==0 && policy.kick_frames==0);
    }
    pass("native6 hip and full ADS position quaternion padding remain exact despite active legacy motion free-aim and kick requests");
    put<uint64_t>(f.camera_object+0x1D0,0x1234);f.controls(0,true);fixture_time+=16;
    f.invoke(reinterpret_cast<void*>(f.c.camera),f.c.camera_unit,native_frame);
    CHECK(records[calls-1].input==native_frame && std::memcmp(frame_copy,native_frame,80)==0 && !policy.correction.active);
    pass("unavailable optional FPS parent history never changes or blocks exact native6 ADS");
    CHECK(end_current()==1);

    // Rebuild the qualified parent and use the actual native6->4 callback path.
    f.normal();f.begin();f.top(6);put<uint64_t>(f.camera_object+0x1D0,fps);
    put<uint64_t>(f.camera_object+0x78,fps_world);put(fps_world+50*64,world_identity);
    policy.presentation_enabled=true;std::memcpy(native_frame,frame_copy,80);
    fixture_time+=16;f.invoke(reinterpret_cast<void*>(f.c.camera),f.c.camera_unit,native_frame);
    CHECK(records[calls-1].input==native_frame);
    f.top(4);put<uint64_t>(f.camera_object+0x1D0,0);f.sample();
    CHECK(policy.correction.active && approximately(last(0),native_frame[0]) && approximately(last(1),native_frame[1]) && approximately(last(2),native_frame[2]));
    // A late normal4 origin jump must not contaminate the eye correction.
    f.input[0]=-3;f.input[1]=.6f;f.input[2]=.7f;f.body(10,20,3);f.body_yaw(1.5707963268f);
    f.input[0]+=10;f.input[1]+=20;f.input[2]+=3;f.sample(75);
    CHECK(policy.correction.active && approximately(last(0),9.98f) && approximately(last(1),20.15f) && approximately(last(2),4.46f));
    // Caller quaternion follows its fresh native recoil/look without filtering.
    native_q=FreeAim::look(-1.1f,.7f);std::memcpy(native_frame+16,&native_q,16);
    std::memcpy(native_frame,f.input,16);fixture_time+=75;
    f.invoke(reinterpret_cast<void*>(f.c.camera),f.c.camera_unit,native_frame);
    CHECK(!policy.correction.active && std::memcmp(native_frame+16,&native_q,16)==0);
    CHECK(approximately(last(0),10) && approximately(last(1),20.18f) && approximately(last(2),4.54f));
    pass("ADS exit corrects only eye-relative displacement; fresh body travel rotation native recoil and late normal4 origins stay authoritative");
    CHECK(end_current()==1);


    // Matrix-space mapping is checked against an independent rotated parent.
    f.normal();f.begin();f.top(6);put<uint64_t>(f.camera_object+0x1D0,fps);
    put<uint64_t>(f.camera_object+0x78,fps_world);policy.presentation_enabled=true;
    native_frame[0]=.12f;native_frame[1]=.04f;native_frame[2]=1.38f;
    const float turned_parent[16]{0,1,0,0,-1,0,0,0,0,0,1,0,.1f,.3f,.1f,1};
    put(fps_world+50*64,turned_parent);fixture_time+=16;f.invoke(reinterpret_cast<void*>(f.c.camera),f.c.camera_unit,native_frame);
    f.top(4);put<uint64_t>(f.camera_object+0x1D0,0);f.sample();
    CHECK(policy.correction.active && approximately(last(0),.06f) && approximately(last(1),.42f) && approximately(last(2),1.48f));
    CHECK(end_current()==1);pass("current FPS matrix basis maps native local position independently of stale camera world and native quaternion");

    for(unsigned fps_rate:{30u,60u,144u,240u}) {
        f.normal();f.begin();f.top(6);put<uint64_t>(f.camera_object+0x1D0,fps);
        put<uint64_t>(f.camera_object+0x78,fps_world);put(fps_world+50*64,world_identity);
        policy.presentation_enabled=true;native_frame[0]=.12f;native_frame[1]=.04f;native_frame[2]=1.38f;
        fixture_time+=.125;f.invoke(reinterpret_cast<void*>(f.c.camera),f.c.camera_unit,native_frame);
        f.top(4);put<uint64_t>(f.camera_object+0x1D0,0);f.sample(.125);const double started=fixture_time;
        CHECK(policy.correction.active && approximately(last(0),.12f));
        const double frame_ms=1000.0/fps_rate;
        f.sample(frame_ms);CHECK(policy.correction.progress>0 && std::fabs(policy.correction.progress-frame_ms/150)<1e-5);
        for(unsigned frame=2;frame*frame_ms<150;++frame)f.sample(frame_ms);
        f.sample(150.001-(fixture_time-started));
        CHECK(!policy.correction.active && approximately(last(0),0) && approximately(last(1),.18f) && approximately(last(2),1.54f));
        CHECK(NADSC_SetOffsets(active_generation,.1f,.18f,.08f)==1);const float previous_x=last(0);f.sample(.125);
        CHECK(policy.correction.active && approximately(last(0),previous_x));f.sample(150);
        CHECK(!policy.correction.active && approximately(last(0),.1f) && approximately(last(2),1.58f));
        CHECK(end_current()==1);
    }
    pass("production callback uses fractional30 60 144 240Hz phase and finite offset handoff without timer quantization");

    for(unsigned mutation=0;mutation<7;++mutation) {
        f.normal();f.begin();f.top(6);put<uint64_t>(f.camera_object+0x1D0,fps);
        put<uint64_t>(f.camera_object+0x78,fps_world);put(fps_world+50*64,world_identity);policy.presentation_enabled=true;
        uint64_t at=mutation==0?f.generations+5:mutation==1?f.request+8:mutation==2?f.request:mutation==3?fps_hashes+50*4
            :mutation==4?f.camera_object+0x1D0:mutation==5?f.generations+3:f.controller+4;
        uint32_t saved=0;CHECK(value(at,saved));fixture_before_history_mutation=at;fixture_before_history_value=saved+1;
        fixture_time+=16;f.invoke(reinterpret_cast<void*>(f.c.camera),f.c.camera_unit,native_frame);
        CHECK(fixture_before_history_mutation==0 && records[calls-1].input==native_frame);put<uint32_t>(at,saved);
        if(mutation==5) {CHECK(!armed.load() && NADSC_Error()==OWNER_MISMATCH);CHECK(end_current()==1);continue;}
        f.top(4);put<uint64_t>(f.camera_object+0x1D0,0);f.sample();
        CHECK(!policy.correction.active && approximately(last(0),0) && approximately(last(2),1.54f));
        CHECK(end_current()==1);
    }
    pass("late native history owner weapon request parent generation hash and ADS changes retire mixed-epoch history while native6 remains exact");
    // New mutable checks occur after sampling, directly before fallback use.
    for(unsigned mode=0;mode<6;++mode) {
        f.begin();f.settle();const auto replaced_before=replaced.load();uint64_t at=0;uint32_t original_value=0;
        if(mode==0){at=f.generations+3;original_value=1;fixture_before_commit_value=2;}
        if(mode==1){at=f.request+4;original_value=f.c.avatar;fixture_before_commit_value=f.c.avatar+1;}
        if(mode==2){at=f.hashes+90*4;original_value=0x8C5570C9;fixture_before_commit_value=0;}
        if(mode==3){at=f.camera_object+0x1D0;original_value=0;fixture_before_commit_value=0x1234;}
        if(mode==4){at=f.controller;original_value=0;fixture_before_commit_value=1;}
        if(mode==5){at=f.anim_current+13*8;original_value=static_cast<uint32_t>(f.anim_definition+0x1000+36*16);fixture_before_commit_value=static_cast<uint32_t>(f.anim_definition+0x1000+103*16);}
        CHECK(value(at,original_value));fixture_before_commit_mutation=at;f.sample();
        CHECK(records[calls-1].input==f.input && replaced.load()==replaced_before && NADSC_Error()==OWNER_MISMATCH);
        put<uint32_t>(at,original_value);CHECK(end_current()==1);
    }
    pass("late generation request graph parent controller and native action-state changes cannot commit a sampled fallback");

    for(uint32_t kind:{4u,6u})for(uint64_t field:{0x88ULL,0x98ULL,0xA0ULL}) {
        f.begin();f.top(kind);uint32_t original_header=0;const uint64_t at=f.registry+field;CHECK(value(at,original_header));
        fixture_registry_close_mutation=at;fixture_registry_close_value=original_header+1;f.sample();
        CHECK(fixture_registry_close_mutation==0 && records[calls-1].input==f.input && !armed.load() && NADSC_Error()==OWNER_MISMATCH);
        put<uint32_t>(at,original_header);CHECK(end_current()==1);
    }
    pass("batched registry capacity and table headers close after both generation-object proofs before admission");

    f.begin();f.settle();
    fixture_before_policy_reached=CreateEventW(nullptr,TRUE,FALSE,nullptr);fixture_continue_policy=CreateEventW(nullptr,TRUE,FALSE,nullptr);
    std::thread old_callback([&]{f.sample();});CHECK(WaitForSingleObject(fixture_before_policy_reached,1000)==WAIT_OBJECT_0);
    const auto old_generation=active_generation;CHECK(end_current()==1);f.normal();f.body(0,0,0,1.8f);CHECK(begin_current(&f.c)==1);
    CHECK(active_generation!=old_generation && armed.load());const auto new_display_sequence=display_sequence.load();
    const auto new_replaced=replaced.load();SetEvent(fixture_continue_policy);old_callback.join();
    CHECK(records[calls-1].input==f.input && replaced.load()==new_replaced && display_sequence.load()==new_display_sequence);
    CloseHandle(fixture_before_policy_reached);CloseHandle(fixture_continue_policy);fixture_before_policy_reached=nullptr;fixture_continue_policy=nullptr;
    CHECK(end_current()==1);
    pass("callback queued under retired generation forwards unchanged after same-identity replacement fully arms");

    // ---- Opt-in handoff eases (NADSC_SetHandoff49) ----
    auto handoff_stats=[&]{NADSC_Handoff49Data h{};CHECK(NADSC_HandoffStats49(active_generation,&h)==1 && h.size==sizeof h);return h;};
    auto native_parent=[&](const float* parent){f.top(6);put<uint64_t>(f.camera_object+0x1D0,fps);
        put<uint64_t>(f.camera_object+0x78,fps_world);std::memcpy(reinterpret_cast<void*>(fps_world+50*64),parent,64);};
    auto native_call=[&](double elapsed){fixture_time+=elapsed;f.invoke(reinterpret_cast<void*>(f.c.camera),f.c.camera_unit,native_frame);};
    // Without presentation the switch is refused; zero is always accepted.
    f.normal();f.begin();CHECK(NADSC_SetHandoff49(active_generation,150,200)==0 && NADSC_Error()==INVALID_CONFIG);
    CHECK(NADSC_SetHandoff49(active_generation,0,0)==1 && NADSC_SetHandoff49(active_generation+1,0,0)==0);
    policy.presentation_enabled=true;CHECK(NADSC_SetHandoff49(active_generation,501,0)==0 && NADSC_SetHandoff49(active_generation,0,-1)==0);
    CHECK(end_current()==1);pass("handoff switch needs presentation, the owning generation and 0 to 500 ms");

    // Eye ease from the head camera into native6 at the hip.
    f.normal();f.begin();policy.presentation_enabled=true;CHECK(NADSC_SetHandoff49(active_generation,150,0)==1);
    f.settle();CHECK(approximately(last(0),0) && approximately(last(1),.18f) && approximately(last(2),1.54f));
    std::memset(native_frame,0,sizeof native_frame);native_frame[0]=.12f;native_frame[1]=.04f;native_frame[2]=1.38f;native_frame[3]=-.0f;
    native_q=FreeAim::look(.4f,.1f);std::memcpy(native_frame+16,&native_q,16);std::memcpy(frame_copy,native_frame,80);
    native_parent(world_identity);native_call(16);
    CHECK(records[calls-1].input!=native_frame && approximately(last(0),0) && approximately(last(1),.18f) && approximately(last(2),1.54f));
    CHECK(records[calls-1].bits[3]==0x80000000u && std::memcmp(frame_copy,native_frame,80)==0);
    native_call(75);CHECK(records[calls-1].input!=native_frame && approximately(last(0),.06f) && approximately(last(1),.11f) && approximately(last(2),1.46f));
    native_call(75.001);CHECK(records[calls-1].input==native_frame && std::memcmp(frame_copy,native_frame,80)==0);
    native_call(16);CHECK(records[calls-1].input==native_frame);
    {const auto h=handoff_stats();CHECK(h.entry_started==1 && h.entry_frames==2 && h.entry_rejected==0 && h.rotation_frames==0 && h.entry_ms==150);}
    // A quick exit continues from the shown eye, then a second entry eases again.
    f.top(4);put<uint64_t>(f.camera_object+0x1D0,0);f.sample();CHECK(policy.correction.active && approximately(last(0),.12f));
    f.sample(150.001);CHECK(!policy.correction.active && approximately(last(0),0) && approximately(last(1),.18f));
    native_parent(world_identity);native_call(16);native_call(40);
    const float mid_x=last(0);CHECK(mid_x>0 && mid_x<.12f && records[calls-1].input!=native_frame);
    f.top(4);put<uint64_t>(f.camera_object+0x1D0,0);f.sample();
    CHECK(policy.correction.active && approximately(last(0),mid_x) && !policy.entry.active());
    CHECK(end_current()==1);pass("eye eases from the head camera into native6 over 150 ms, ends exact, and an early exit continues from the shown eye");

    // The eased eye is expressed in a rotated, displaced parent.
    f.normal();f.begin();policy.presentation_enabled=true;CHECK(NADSC_SetHandoff49(active_generation,150,0)==1);f.settle();
    native_parent(turned_parent);native_call(16);
    CHECK(records[calls-1].input!=native_frame && approximately(last(0),-.12f) && approximately(last(1),.1f) && approximately(last(2),1.44f));
    CHECK(end_current()==1);pass("eased native6 eye maps back through the current parent basis and position");

    // Full ADS, a stale head camera, a far eye and a missing parent stay exact.
    for(unsigned mode=0;mode<4;++mode) {
        f.normal();f.begin();policy.presentation_enabled=true;CHECK(NADSC_SetHandoff49(active_generation,150,0)==1);f.settle();
        native_frame[0]=mode==2?1.4f:.12f;native_parent(world_identity);
        if(mode==0)f.controls(0,true);
        if(mode==3)put<uint64_t>(f.camera_object+0x1D0,0x1234);
        std::memcpy(frame_copy,native_frame,80);native_call(mode==1?260:16);
        CHECK(records[calls-1].input==native_frame && std::memcmp(frame_copy,native_frame,80)==0 && !policy.entry.active());
        native_call(16);CHECK(records[calls-1].input==native_frame);
        native_frame[0]=.12f;CHECK(end_current()==1);
    }
    pass("full ADS, a stale head camera, an eye over a metre away and an unproven parent keep native6 exact");

    // View-direction ease out of native6, only after the argument is proven.
    auto rendered=[&](FreeAim::Q q){float m[16]{};const float axes[3][3]{{1,0,0},{0,1,0},{0,0,1}};
        for(unsigned a=0;a<3;++a)FreeAim::rotate(q,axes[a],m+a*4);m[15]=1;
        float position[3]{};std::memcpy(position,reinterpret_cast<void*>(camera_world),12);
        std::memcpy(reinterpret_cast<void*>(f.camera_worlds),m,48);std::memcpy(reinterpret_cast<void*>(camera_world),position,12);};
    auto normal_call=[&](FreeAim::Q q,double elapsed){std::memcpy(native_frame,f.input,16);std::memcpy(native_frame+16,&q,16);native_call(elapsed);
        FreeAim::Q shown{};std::memcpy(&shown,native_frame+16,16);return shown;};
    const auto hip=FreeAim::look(.8f,.2f),dive=FreeAim::look(.8f,-.6f);
    f.normal();f.begin();policy.presentation_enabled=true;CHECK(NADSC_SetHandoff49(active_generation,0,200)==1);
    // Unproven: a native6 exit is forwarded untouched and counted.
    native_parent(world_identity);native_call(16);rendered(hip);f.top(4);put<uint64_t>(f.camera_object+0x1D0,0);
    {const auto shown=normal_call(dive,16);CHECK(std::memcmp(&shown,&dive,16)==0);const auto h=handoff_stats();CHECK(!h.rotation_proven && h.rotation_rejected==1 && h.rotation_frames==0);}
    // Twelve agreeing rotated frames prove the argument.
    rendered(dive);for(unsigned i=0;i<CameraHandoff::Proof::REQUIRED;++i){const auto shown=normal_call(dive,16);CHECK(std::memcmp(&shown,&dive,16)==0);rendered(shown);}
    CHECK(handoff_stats().rotation_proven==1);
    // The native view is recorded from the rendered camera while it is linked; the rotation argument and the
    // rig pose at the setter play no part.
    auto native_frames=[&](FreeAim::Q q,unsigned count){native_parent(world_identity);native_frame[0]=0;native_frame[1]=0;native_frame[2]=0;
        const auto unrelated=FreeAim::look(2.2f,-.4f);std::memcpy(native_frame+16,&unrelated,16);
        rendered(q);for(unsigned i=0;i<count;++i){native_call(16);rendered(q);}};
    native_frames(hip,3);CHECK(handoff_stats().native_proven==1);
    // By the first normal4 frame the camera matrix is no longer the native view: the start is the recorded one.
    rendered(FreeAim::look(-2,.3f));f.top(4);put<uint64_t>(f.camera_object+0x1D0,0);
    auto shown=normal_call(dive,16);CHECK(CameraHandoff::degrees_between(shown,hip)<.05f);rendered(shown);
    shown=normal_call(dive,100);CHECK(std::fabs(CameraHandoff::degrees_between(shown,dive)-CameraHandoff::degrees_between(hip,dive)/2)<.1f);rendered(shown);
    shown=normal_call(dive,100.01);CHECK(std::memcmp(&shown,&dive,16)==0);rendered(shown);
    shown=normal_call(hip,16);CHECK(std::memcmp(&shown,&hip,16)==0);
    {const auto h=handoff_stats();CHECK(h.rotation_proven==1 && h.rotation_started==1 && h.rotation_frames==2 && h.proof_mismatches==0 && h.entry_frames==0);}
    // The eye position path is unchanged by the rotation ease.
    CHECK(approximately(last(0),0) && approximately(last(1),.18f) && approximately(last(2),1.54f));
    // Switching off mid-session stops it at once.
    rendered(hip);CHECK(NADSC_SetHandoff49(active_generation,0,0)==1);
    native_frames(hip,2);f.top(4);put<uint64_t>(f.camera_object+0x1D0,0);
    shown=normal_call(dive,16);CHECK(std::memcmp(&shown,&dive,16)==0);
    CHECK(end_current()==1);pass("view direction eases out of native6 over 200 ms only after twelve proven frames, ends exact, and switches off live");

    // A rotation argument in another convention is never rewritten.
    f.normal();f.begin();policy.presentation_enabled=true;CHECK(NADSC_SetHandoff49(active_generation,0,200)==1);
    for(unsigned i=0;i<40;++i){rendered(FreeAim::inv(dive));normal_call(dive,16);}
    native_parent(world_identity);native_call(16);rendered(FreeAim::inv(hip));f.top(4);put<uint64_t>(f.camera_object+0x1D0,0);
    shown=normal_call(dive,16);CHECK(std::memcmp(&shown,&dive,16)==0);
    {const auto h=handoff_stats();CHECK(!h.rotation_proven && h.proof_mismatches>=39 && h.rotation_frames==0);}
    CHECK(end_current()==1);
    // Unsampled native6 frames are counted by cause, with the delay to the first sampled one.
    f.normal();f.begin();policy.presentation_enabled=true;CHECK(NADSC_SetHandoff49(active_generation,150,0)==1);f.settle();
    native_parent(world_identity);native_frame[0]=.12f;native_frame[1]=.04f;native_frame[2]=1.38f;
    put<uint64_t>(f.camera_object+0x1D0,0x1234);native_call(16);native_call(16);put<uint64_t>(f.camera_object+0x1D0,fps);native_call(16);
    {const auto h=handoff_stats();CHECK(h.sample_reasons[2]==2 && h.entry_last_delay==2 && h.entry_max_delay==2 && h.entry_started==0 && h.entry_rejected==1 && h.pending_paths[2]==1);}
    CHECK(end_current()==1);
    // First native6 frame before the camera link completes: the rig comes from the avatar reference (camera
    // unlinked) or from the camera's parent (link fields not final). Later frames need the strict proof.
    for(unsigned path=0;path<2;++path) {
        f.normal();f.begin();policy.presentation_enabled=true;CHECK(NADSC_SetHandoff49(active_generation,150,0)==1);f.settle();
        native_parent(turned_parent);native_frame[0]=.12f;native_frame[1]=.04f;native_frame[2]=1.38f;std::memcpy(frame_copy,native_frame,80);
        if(path==0)put<uint64_t>(f.camera_object+0x1D0,0);else put<uint32_t>(f.links,0);
        native_call(16);
        CHECK(records[calls-1].input!=native_frame && approximately(last(0),-.12f) && approximately(last(1),.1f) && approximately(last(2),1.44f));
        CHECK(std::memcmp(frame_copy,native_frame,80)==0 && !policy.correction.active && policy.entry.active());
        {const auto h=handoff_stats();CHECK(h.pending_paths[path]==1 && h.entry_started==1 && h.entry_frames==1 && h.entry_last_delay==0);}
        // An exit straight after the unproven frame has no native history to blend from.
        if(path==1) {put<uint32_t>(f.links,0x00320002);f.top(4);put<uint64_t>(f.camera_object+0x1D0,0);f.sample();CHECK(!policy.correction.active);CHECK(end_current()==1);continue;}
        put<uint64_t>(f.camera_object+0x1D0,fps);native_call(75);
        CHECK(records[calls-1].input!=native_frame && policy.entry.active() && handoff_stats().entry_frames==2);
        native_call(75.001);CHECK(records[calls-1].input==native_frame);
        // A second unlinked frame is not the first frame: exact.
        put<uint64_t>(f.camera_object+0x1D0,0);native_call(16);CHECK(records[calls-1].input==native_frame && handoff_stats().pending_paths[0]==1);
        CHECK(end_current()==1);
    }
    put<uint32_t>(f.links,0x00320002);f.normal();f.begin();
    pass("the first native6 frame eases through the pending rig link only once, records no history, and later frames need the strict proof");
    CHECK(end_current()==1);pass("a rotation argument that does not match the rendered camera is never rewritten; unsampled native6 frames are counted by cause");

    // ---- Exit hold and entry trace (NADSC_SetCutHold50 / NADSC_EntryTrace50) ----
    {
        auto entry_trace=[&]{NADSC_EntryTraceData t{};CHECK(NADSC_EntryTrace50(&t)==1 && t.size==sizeof t);return t;};
        f.normal();f.begin();CHECK(NADSC_SetCutHold50(active_generation,1)==0 && NADSC_Error()==INVALID_CONFIG);
        policy.presentation_enabled=true;CHECK(NADSC_SetCutHold50(active_generation+1,1)==0 && NADSC_SetCutHold50(active_generation,1)==1);
        f.settle();
        // Entry: first native6 frame with the camera not linked yet, then linked.
        std::memset(native_frame,0,sizeof native_frame);native_frame[0]=.02f;native_frame[1]=.01f;native_frame[2]=.03f;native_frame[3]=-.0f;
        native_parent(turned_parent);put<uint64_t>(f.camera_object+0x1D0,0);std::memcpy(frame_copy,native_frame,80);native_call(16);
        CHECK(records[calls-1].input==native_frame && std::memcmp(frame_copy,native_frame,80)==0);
        put<uint64_t>(f.camera_object+0x1D0,fps);native_call(16);native_call(16);CHECK(records[calls-1].input==native_frame);
        {const auto t=entry_trace();CHECK(t.count==3 && t.hold_exit==1 && t.exit_holds==0 && t.rows[0].frame==0 && t.rows[0].linked==0 && t.rows[0].rig_known==1
            && t.rows[1].linked==1 && approximately(t.rows[0].argument[0],.02f) && approximately(t.rows[0].rig_world[0],.1f) && approximately(t.rows[0].rig_world[1],.3f)
            && approximately(t.rows[0].head_world[1],.18f) && approximately(t.rows[0].head_world[2],1.54f));}
        // Exit: the request is normal4 while the camera is still linked to the proven rig. The last native6
        // argument is repeated; the caller's frame is untouched.
        f.top(4);f.input[0]=-2;f.input[1]=0;f.input[2]=1;float input_copy[4];std::memcpy(input_copy,f.input,16);f.sample();
        CHECK(records[calls-1].input!=f.input && approximately(last(0),.02f) && approximately(last(1),.01f) && approximately(last(2),.03f));
        CHECK(std::memcmp(input_copy,f.input,16)==0 && NADSC_Error()==SPACE_INVALID && policy.native6_seen && entry_trace().exit_holds==1);
        f.sample();CHECK(approximately(last(0),.02f) && entry_trace().exit_holds==2);
        // Once unlinked the head camera takes over as before.
        put<uint64_t>(f.camera_object+0x1D0,0);f.sample();CHECK(records[calls-1].input!=f.input && NADSC_Error()==OK && !approximately(last(0),.02f));
        // A link to anything but the proven rig is never held, nor is a stale native record.
        native_parent(turned_parent);native_call(16);f.top(4);put<uint64_t>(f.camera_object+0x1D0,0x1234);f.sample();
        CHECK(records[calls-1].input==f.input && entry_trace().exit_holds==2);
        put<uint64_t>(f.camera_object+0x1D0,fps);f.top(6);native_call(16);f.top(4);f.sample(260);CHECK(records[calls-1].input==f.input && entry_trace().exit_holds==2);
        // Switched off: forwarded as given.
        f.top(6);native_call(16);CHECK(NADSC_SetCutHold50(active_generation,0)==1);f.top(4);f.sample();
        CHECK(records[calls-1].input==f.input && entry_trace().exit_holds==2 && entry_trace().hold_exit==0);
        put<uint64_t>(f.camera_object+0x1D0,0);CHECK(end_current()==1);
        pass("exit hold repeats the last native6 argument while the camera is still linked to the proven rig; entry frames are traced read-only");
    }

    // ---- Eye hold (NADSC_SetCutHold50 bit 1) ----
    {
        auto native_eye=[&]{f.top(6);put<uint64_t>(f.camera_object+0x1D0,fps);put<uint64_t>(f.camera_object+0x78,fps_world);put(fps_world+50*64,world_identity);
            std::memset(native_frame,0,sizeof native_frame);native_frame[0]=.12f;native_frame[1]=.04f;native_frame[2]=1.38f;
            fixture_time+=16;f.invoke(reinterpret_cast<void*>(f.c.camera),f.c.camera_unit,native_frame);};
        auto leave=[&](uint32_t mask){f.top(4);put<uint64_t>(f.camera_object+0x1D0,0);f.controls(mask);f.input[0]=-2;f.input[1]=0;f.input[2]=1;};
        auto at=[&](float x,float y,float z){return approximately(last(0),x)&&approximately(last(1),y)&&approximately(last(2),z);};
        f.normal();f.begin();policy.presentation_enabled=true;CHECK(NADSC_SetCutHold50(active_generation,16)==0 && NADSC_SetCutHold50(active_generation,3)==1);
        f.settle();CHECK(at(0,.18f,1.54f));
        // Weapon swap (mask 2): the head camera stays on the native eye instead of easing back to the head.
        native_eye();leave(2);f.sample();CHECK(at(.12f,.04f,1.38f) && !policy.correction.active && policy.eye_delta_active);
        f.sample(150);CHECK(at(.12f,.04f,1.38f));f.sample(200);f.sample(200);CHECK(at(.12f,.04f,1.38f));
        // It is an offset from the head eye: body travel and a changed head height carry through.
        f.body(10,20,3);f.input[0]+=10;f.input[1]+=20;f.input[2]+=3;f.sample(16);CHECK(at(10.12f,20.04f,4.38f));
        f.body(10,20,3,1.0f);for(unsigned i=0;i<40;++i)f.sample(16);CHECK(approximately(last(0),10.12f) && approximately(last(1),20.04f) && std::fabs(last(2)-3.88f)<.005f);
        // The returning native view is forwarded exactly and ends the hold.
        f.body();native_eye();CHECK(records[calls-1].input==native_frame && !policy.eye_delta_active);
        // No action mask is held for 300 ms only (the frames around a swap): an empty-handed action such as
        // holding a stratagem ball lets the offset fade back to the head eye.
        leave(0);f.sample();CHECK(at(.12f,.04f,1.38f));
        f.sample(100);f.sample(100);CHECK(at(.12f,.04f,1.38f));
        f.sample(150);f.sample(16);CHECK(last(0)<.12f && last(0)>0);
        for(unsigned i=0;i<60;++i)f.sample(16);CHECK(at(0,.18f,1.54f) && !policy.eye_delta_active);
        // A swap that ends in such an action: held through mask 2 however long (up to 2.5 s), then 300 ms more.
        native_eye();leave(2);f.sample();for(unsigned i=0;i<10;++i)f.sample(200);CHECK(at(.12f,.04f,1.38f));
        f.controls(0);f.sample(200);CHECK(at(.12f,.04f,1.38f));f.sample(200);for(unsigned i=0;i<60;++i)f.sample(16);CHECK(at(0,.18f,1.54f));
        native_eye();leave(2);f.sample();for(unsigned i=0;i<14;++i)f.sample(200);for(unsigned i=0;i<60;++i)f.sample(16);CHECK(at(0,.18f,1.54f) && !policy.eye_delta_active);
        // A vault or dive (mask 0x20) fades the offset out smoothly.
        native_eye();leave(0x20);f.sample();CHECK(at(.12f,.04f,1.38f));
        f.sample(16);const float early=last(0);CHECK(early<.12f && early>.08f);
        for(unsigned i=0;i<60;++i)f.sample(16);CHECK(at(0,.18f,1.54f));
        // A native eye more than a metre from the head eye is never held, nor a stale one.
        f.controls();f.top(6);put<uint64_t>(f.camera_object+0x1D0,fps);native_frame[0]=1.4f;fixture_time+=16;
        f.invoke(reinterpret_cast<void*>(f.c.camera),f.c.camera_unit,native_frame);leave(2);f.sample();CHECK(!policy.eye_delta_active && at(0,.18f,1.54f));
        // Mode 1 keeps the earlier behaviour: a 150 ms ease back to the head eye.
        CHECK(NADSC_SetCutHold50(active_generation,1)==1);f.controls();native_eye();leave(2);f.sample();CHECK(at(.12f,.04f,1.38f) && policy.correction.active);
        f.sample(150.001);CHECK(at(0,.18f,1.54f) && !policy.eye_delta_active);
        // Seated interaction (bit 3): the owned head camera stays; without the bit, or with a mask, it is forwarded.
        f.controls();f.top(4);put<uint64_t>(f.camera_object+0x1D0,0);CHECK(NADSC_SetCutHold50(active_generation,8)==1);
        f.settle();CHECK(at(0,.18f,1.54f));put<uint8_t>(f.c.avatar_owner+0x53e8ce,4);f.sample();f.sample();
        // 0.18 m ahead of the head along the held view direction (whatever the fixture camera last showed), 0.04 m up.
        auto ahead=[&]{return std::fabs(std::hypot(last(0),last(1))-.18f)<.003f && approximately(last(2),1.54f);};
        CHECK(ahead() && records[calls-1].input!=f.input && policy.seated_q_valid);
        f.controls(2);f.sample();CHECK(records[calls-1].input==f.input);f.controls();f.sample();
        // The game's argument is ignored there (it is not a world-space view of the player): far away, the
        // head camera still stands, and the rotation handed on is the one seen when the interaction began.
        f.input[0]=500;f.input[1]=500;f.input[2]=500;f.sample();CHECK(ahead() && NADSC_Error()==OK && policy.seated_frames>0);
        f.input[0]=-2;f.input[1]=0;f.input[2]=1;
        CHECK(NADSC_SetCutHold50(active_generation,0)==1);f.sample();CHECK(records[calls-1].input==f.input);
        put<uint8_t>(f.c.avatar_owner+0x53e8ce,0);
        f.controls();CHECK(end_current()==1);
        pass("eye hold keeps the head camera on the native eye through a swap, follows the body, fades for an empty-handed action or a vault and yields to the native view");
    }

    // ---- Eye hold with remembered per-weapon eyes (NADSC_SetWeaponKey50) ----
    {
        auto native_eye=[&](float x,float y,float z,unsigned frames){f.controls();f.top(6);put<uint64_t>(f.camera_object+0x1D0,fps);put<uint64_t>(f.camera_object+0x78,fps_world);put(fps_world+50*64,world_identity);
            std::memset(native_frame,0,sizeof native_frame);native_frame[0]=x;native_frame[1]=y;native_frame[2]=z;
            for(unsigned i=0;i<frames;++i){fixture_time+=16;f.invoke(reinterpret_cast<void*>(f.c.camera),f.c.camera_unit,native_frame);}};
        auto leave=[&](uint32_t mask){f.top(4);put<uint64_t>(f.camera_object+0x1D0,0);f.controls(mask);f.input[0]=-2;f.input[1]=0;f.input[2]=1;};
        auto at=[&](float x,float y,float z){return std::fabs(last(0)-x)<.002f&&std::fabs(last(1)-y)<.002f&&std::fabs(last(2)-z)<.002f;};
        std::memset(eye_memory,0,sizeof eye_memory);eye_memory_next=0;
        f.normal();f.begin();policy.presentation_enabled=true;CHECK(NADSC_SetCutHold50(active_generation,3)==1);
        CHECK(NADSC_SetWeaponKey50(active_generation+1,7)==0 && NADSC_SetWeaponKey50(active_generation,7)==1);f.settle();
        // Weapon 7's eye is learned as its native view drops; weapon 9 is unknown, so the old eye is simply held.
        native_eye(.12f,.04f,1.38f,6);leave(2);f.sample();CHECK(at(.12f,.04f,1.38f) && eye_memory_find(7) && !eye_memory_find(9));
        CHECK(NADSC_SetWeaponKey50(active_generation,9)==1);for(unsigned i=0;i<30;++i)f.sample(16);CHECK(at(.12f,.04f,1.38f) && policy.eye_glides==0);
        // Weapon 9 comes up with a different eye and is learned in turn.
        native_eye(-.08f,.20f,1.45f,6);leave(2);f.sample();CHECK(at(-.08f,.20f,1.45f) && eye_memory_find(9));
        // Swapping back to 7: the held eye glides from 9's eye to 7's during the swap, monotonically.
        CHECK(NADSC_SetWeaponKey50(active_generation,7)==1);f.sample(16);const float first_x=last(0);CHECK(first_x>-.08f && first_x<.12f);
        float previous=first_x;for(unsigned i=0;i<10;++i){f.sample(16);CHECK(last(0)>=previous);previous=last(0);}
        for(unsigned i=0;i<30;++i)f.sample(16);CHECK(at(.12f,.04f,1.38f) && policy.eye_glides>0);
        // The returning native view for 7 then lands where the camera already is.
        native_eye(.12f,.04f,1.38f,6);CHECK(records[calls-1].input==native_frame);
        // A key that flickers for fewer than five native frames is not taken as the stretch's weapon.
        CHECK(NADSC_SetWeaponKey50(active_generation,9)==1);native_eye(.12f,.04f,1.38f,2);leave(2);f.sample();
        CHECK(policy.native_weapon_key==7 && at(.12f,.04f,1.38f));
        // Unknown key 0 never stores or glides.
        CHECK(NADSC_SetWeaponKey50(active_generation,0)==1);for(unsigned i=0;i<20;++i)f.sample(16);CHECK(at(.12f,.04f,1.38f) && !eye_memory_find(0));
        f.controls();CHECK(end_current()==1);
        pass("remembered per-weapon eyes: the held eye glides to the incoming weapon's eye during a swap and unknown weapons are simply held");
    }

    // ---- Aim-release anchor (NADSC_SetCutHold50 bit 2) ----
    {
        // A weapon unit in the generation-checked registry, with a world matrix whose position the test moves.
        const uint64_t weapon_object=allocate(0x1000),weapon_world=allocate(0x1000);const uint32_t weapon_ref=0x400006;
        put<uint64_t>(f.units+6*8,weapon_object);put<uint8_t>(f.generations+6,1);put<uint64_t>(weapon_object+0x88,weapon_world);
        auto weapon_at=[&](float x,float y,float z){put<float>(weapon_world+0x30,x);put<float>(weapon_world+0x34,y);put<float>(weapon_world+0x38,z);};
        const float eye_parent[16]{1,0,0,0,0,1,0,0,0,0,1,0,0,.1f,1.5f,1};
        auto aimed=[&](bool ads,unsigned frames){f.controls(0,ads);f.top(6);put<uint64_t>(f.camera_object+0x1D0,fps);put<uint64_t>(f.camera_object+0x78,fps_world);put(fps_world+50*64,eye_parent);
            std::memset(native_frame,0,sizeof native_frame);
            for(unsigned i=0;i<frames;++i){fixture_time+=10;f.invoke(reinterpret_cast<void*>(f.c.camera),f.c.camera_unit,native_frame);}};
        auto release=[&]{f.top(4);put<uint64_t>(f.camera_object+0x1D0,0);f.controls(0,false);f.input[0]=-2;f.input[1]=0;f.input[2]=1;};
        auto at=[&](float x,float y,float z){return std::fabs(last(0)-x)<.003f&&std::fabs(last(1)-y)<.003f&&std::fabs(last(2)-z)<.003f;};
        auto stats=[&]{NADSC_AnchorData d{};CHECK(NADSC_AnchorStats51(&d)==1 && d.size==sizeof d);return d;};
        std::memset(eye_memory,0,sizeof eye_memory);eye_memory_next=0;
        f.normal();f.begin();policy.presentation_enabled=true;CHECK(NADSC_SetCutHold50(active_generation,7)==1 && NADSC_SetWeaponKey50(active_generation,weapon_ref)==1);
        f.settle();
        // Aiming: the weapon root sits 0.22 m ahead of and 0.22 m below the eye. Learned after it holds still.
        weapon_at(0,.32f,1.28f);aimed(true,4);CHECK(stats().known==0);aimed(true,12);
        {const auto d=stats();CHECK(d.enabled==1 && d.known==1 && std::fabs(d.current[0])<.001f && std::fabs(d.current[1]-.22f)<.001f && std::fabs(d.current[2]+.22f)<.001f);}
        // Release: the game's normal view shows the third-person weapon 0.25 m right and lower. The camera goes
        // where that weapon looks the same as it did through the sights.
        release();weapon_at(.25f,.36f,1.09f);f.sample(10);CHECK(at(.25f,.14f,1.31f) && policy.ads_gap_active && stats().frames==1);
        weapon_at(.26f,.36f,1.09f);f.sample(10);CHECK(at(.26f,.14f,1.31f));
        // If the native view does not come back it lets go smoothly towards the ordinary (held) eye.
        f.sample(60);const float fading=last(0);CHECK(fading<.26f && fading>.05f);
        // (The held eye itself fades back to the head eye after 300 ms without the native view.)
        for(unsigned i=0;i<40;++i)f.sample(10);CHECK(std::fabs(last(0))<.003f && !policy.ads_gap_active);
        // Leaving a hip view, an unknown weapon, a vanished weapon and a far-off weapon are all left alone.
        weapon_at(0,.32f,1.28f);aimed(false,8);release();weapon_at(.25f,.36f,1.09f);f.sample(10);CHECK(at(0,.1f,1.5f) && !policy.ads_gap_active);
        weapon_at(0,.32f,1.28f);aimed(true,8);put<uint8_t>(f.generations+6,2);release();f.sample(10);CHECK(at(0,.1f,1.5f) && !policy.ads_gap_active);put<uint8_t>(f.generations+6,1);
        aimed(true,8);release();weapon_at(2,.36f,1.09f);f.sample(10);CHECK(at(0,.1f,1.5f) && !policy.ads_gap_active);
        // Once the weapon has been seen hanging from a body node, that node is the source: on the first frame
        // after release the weapon's own matrix still holds its first-person place.
        const uint64_t weapon_links=allocate(0x1000);put<uint64_t>(weapon_object+0x98,weapon_links);put<uint32_t>(weapon_links,(42u<<16)|2u);
        put<uint64_t>(weapon_object+0x1D0,f.body_object);f.point(f.body_world+42*64+0x30,.25f,.36f,1.09f);
        f.controls();f.top(4);put<uint64_t>(f.camera_object+0x1D0,0);for(unsigned i=0;i<3;++i)f.sample(10);
        CHECK(eye_memory_find(weapon_ref) && eye_memory_find(weapon_ref)->tpv_known && eye_memory_find(weapon_ref)->tpv_node==42);
        put<uint64_t>(weapon_object+0x1D0,fps);weapon_at(0,.32f,1.28f);aimed(true,8);release();
        f.sample(10);CHECK(at(.25f,.14f,1.31f) && policy.ads_gap_active);
        // A link to anything but the body, or an out-of-range node, is not learned.
        std::memset(eye_memory,0,sizeof eye_memory);eye_memory_next=0;put<uint32_t>(weapon_links,(900u<<16)|2u);put<uint64_t>(weapon_object+0x1D0,f.body_object);
        for(unsigned i=0;i<60;++i)f.sample(10);CHECK(!eye_memory_find(weapon_ref) || !eye_memory_find(weapon_ref)->tpv_known);
        put<uint64_t>(weapon_object+0x1D0,0);
        // Without bit 2 nothing is anchored.
        weapon_at(0,.32f,1.28f);CHECK(NADSC_SetCutHold50(active_generation,3)==1);aimed(true,8);release();weapon_at(.25f,.36f,1.09f);f.sample(10);
        CHECK(at(0,.1f,1.5f) && stats().enabled==0);
        f.controls();CHECK(end_current()==1);
        pass("aim-release anchor places the camera so the third-person weapon sits where the sights were, lets go after 50 ms and ignores unknown or implausible weapons");
    }
    std::printf("Native camera fixture PASS: %llu cases\n",static_cast<unsigned long long>(cases));return 0;
}

