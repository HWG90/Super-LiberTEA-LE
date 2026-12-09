#pragma once
#include <stdint.h>
#define NADSC_EXPORT extern "C" __declspec(dllexport)
// Entry trace: the first native6 frames after the head camera (frame 0 is the first). Positions as read at
// the setter: its argument, the camera's world and local position before it runs, the rig node the camera
// links to, and the last head-camera eye that was presented.
#define NADSC_ENTRY_TRACE_ROWS 4
struct NADSC_EntryTraceRow {uint32_t frame,linked,rig_known,padding;float argument[3],camera_world[3],camera_local[3],rig_world[3],head_world[3],padding2;};
struct NADSC_EntryTraceData {uint32_t size,count,exit_holds,hold_exit;NADSC_EntryTraceRow rows[NADSC_ENTRY_TRACE_ROWS];};
static_assert(sizeof(NADSC_EntryTraceRow)==80 && sizeof(NADSC_EntryTraceData)==16+80*NADSC_ENTRY_TRACE_ROWS,"NADSC_EntryTrace ABI");
struct NADSC_Config {
    uint32_t size,abi;
    uint64_t game,exe,context,camera,avatar_owner;
    uint32_t avatar_index,avatar,body,camera_unit;
    // Horizontal view clearance/world-up metres; head damping is root-local.
    float forward,up,smoothing_ms,blend_ms;
    uint32_t max_gap_ms,reserved;
};
struct NADSC_Stats {
    uint32_t size,abi,installed,armed,error,reserved;
    uint64_t seen,forwarded,replaced,native6_forwarded,resets;
    float blend,head_distance,last_dt,padding;
};
static_assert(sizeof(NADSC_Config)==88,"NADSC_Config ABI");
static_assert(sizeof(NADSC_Stats)==80,"NADSC_Stats ABI");
NADSC_EXPORT uint32_t NADSC_Validate(const NADSC_Config*);
// Begin0: output0/no own lease; Begin1: armed; Begin2: token owns cleanup.
// Owner-data error3 is an actual failed/short RPM whose span is committed
// and readable at fault classification. It grants no retry itself: End ACK and fresh Lua owner proof
// remain mandatory. Invalid/unreadable addresses and semantic faults stay unsafe.
// Arming permits mask0/2; observed vault mask0x20 is an already-owned normal4 fallback only.
// Normal4 head anchoring accepts known mission state36, or bridge state3 only
// with the fresh scene3/combat-role2 predicate; ordinary ship role4 is excluded.
NADSC_EXPORT uint32_t NADSC_Begin(const NADSC_Config*,uint64_t* generation);
NADSC_EXPORT uint32_t NADSC_End(uint64_t generation);
// Generation0 is accepted only while no session is reserved.
// Atomic health/counters are fresh; display floats use a bounded complete
// tuple snapshot and never wait for the native camera setter.
NADSC_EXPORT uint32_t NADSC_ReadStats(uint64_t generation,NADSC_Stats*);
NADSC_EXPORT uint32_t NADSC_Error(void);

// Update only an armed generation's offsets; no dispatch changes or blend reset.
NADSC_EXPORT uint32_t NADSC_SetOffsets(uint64_t generation,float right,float forward,float up);

struct NADSC_FreeStats {uint32_t size,gate;uint64_t applied,ads_bypassed,remaining_ms;float yaw,pitch;uint64_t measured;double total_us,max_us;};
static_assert(sizeof(NADSC_FreeStats)==64,"NADSC_FreeStats ABI");
// Nonzero render-only free aim is retired; zero still acknowledges cleanup.
NADSC_EXPORT uint32_t NADSC_FreeAim(uint64_t generation,uint32_t milliseconds);
NADSC_EXPORT uint32_t NADSC_FreeAimStats(uint64_t generation,NADSC_FreeStats*);

struct NADSC_ParentStats45 {uint64_t samples,rejected,remaining_ms;float max_degrees,padding;};
NADSC_EXPORT uint32_t NADSC_ObserveParent(uint64_t generation,uint32_t milliseconds);
NADSC_EXPORT uint32_t NADSC_ParentStats(uint64_t generation,NADSC_ParentStats45*);

struct NADSC_KickStats46Data {uint64_t pulses,frames;uint32_t enabled;float angle;};
// Nonzero camera-only kick is retired to keep the native rig coherent.
NADSC_EXPORT uint32_t NADSC_SetKick46(uint64_t generation,uint32_t enabled);
NADSC_EXPORT uint32_t NADSC_KickStats46(uint64_t generation,NADSC_KickStats46Data*);

// Enables bounded body-relative positional handoff only; never edits native6.
NADSC_EXPORT uint32_t NADSC_SetPresentation47(uint64_t generation);
// Nonzero camera-only motion is unsupported; zero is a compatible cleanup.
NADSC_EXPORT uint32_t NADSC_SetCameraMotion47(uint64_t generation,float x,float y,float z,float pitch,float yaw,float roll);

struct NADSC_Profile47Data {uint32_t remaining,count;double mean_us,p99_us,max_us;};
NADSC_EXPORT uint32_t NADSC_Profile47(uint64_t generation,uint32_t count);
NADSC_EXPORT uint32_t NADSC_ProfileStats47(uint64_t generation,NADSC_Profile47Data*);

// Opt-in eases across the native6 <-> normal4 cut (0 = exact cut, max 500 ms).
// entry_ms: eye position into native6 at the hip, expressed in the proven
// parent space. rotation_ms: view direction out of native6, applied to the
// rotation argument only after it is proven to be the camera world rotation.
struct NADSC_Handoff49Data {uint32_t size,rotation_proven;float entry_ms,rotation_ms;
    uint64_t entry_started,entry_frames,entry_rejected,rotation_started,rotation_frames,rotation_rejected,proof_mismatches;
    // native_proven: a native6 view is on record for the next exit (native_mismatches is unused). entry_*_delay: native6 frames after the head camera
    // before the first sampled one. sample_reasons[n]: unsampled native6 frames by cause (see NativeSample).
    uint64_t native_mismatches;uint32_t native_proven,entry_last_delay,entry_max_delay,padding;uint32_t sample_reasons[8];
    // pending_paths: first native6 frame rig source (0 avatar reference, 1 camera parent, 2 none, 3 changed).
    // rotation_start_gap: degrees between the proven native6 rotation and the camera matrix at the last ease start.
    uint32_t pending_paths[4];float rotation_start_gap,padding2;};
static_assert(sizeof(NADSC_Handoff49Data)==152,"NADSC_Handoff49Data ABI");
NADSC_EXPORT uint32_t NADSC_SetHandoff49(uint64_t generation,float entry_ms,float rotation_ms);
NADSC_EXPORT uint32_t NADSC_HandoffStats49(uint64_t generation,NADSC_Handoff49Data*);

// mode bit 0, exit hold: on a normal4 frame whose camera is still linked to the proven first-person rig,
// repeat the last native6 position argument. mode bit 1, eye hold: keep the head camera at the native6 eye
// (a fixed body-root offset from the head eye) through a weapon swap or stim, for at most 2.5 s; a vault or
// dive fades it out. mode bit 2, aim-release anchor: for the frames between the game dropping the native view
// on aim release and the kit restoring it, place the camera so the third-person weapon sits where this
// weapon's root was in the aimed native view (learned per weapon key while aiming).
// Needs NADSC_SetPresentation47 first. NADSC_EntryTraceData.hold_exit reports the mode.
NADSC_EXPORT uint32_t NADSC_SetCutHold50(uint64_t generation,uint32_t mode);
NADSC_EXPORT uint32_t NADSC_EntryTrace50(NADSC_EntryTraceData*);

// The wielded weapon as the Lua side sees it (any stable nonzero number; 0 = unknown). With the eye hold on,
// each weapon's eye offset is remembered and the held eye glides to the incoming weapon's during a swap.
NADSC_EXPORT uint32_t NADSC_SetWeaponKey50(uint64_t generation,uint32_t key);

struct NADSC_AnchorData {uint32_t size,enabled,known,frames;float current[3],padding;};
NADSC_EXPORT uint32_t NADSC_AnchorStats51(NADSC_AnchorData*);
