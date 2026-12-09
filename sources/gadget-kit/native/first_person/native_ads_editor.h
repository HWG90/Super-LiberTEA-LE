#pragma once
#include <stdint.h>
#define NADSE_EXPORT extern "C" __declspec(dllexport)
struct NADSE_Config {
    uint32_t size,abi;
    uint64_t game,exe,context,request,avatar_owner;
    // duration_ms: 0 stays armed until End/guard failure; 1..30500 is bounded.
    uint32_t avatar_index,avatar,weapon,body,viewmodel,duration_ms;
    uint64_t weapon_descriptor;
    uint32_t weapon_unit,blend_ms;
    float offset_x,offset_y,offset_z;
    uint32_t reserved;
};
struct NADSE_Stats {
    uint32_t size,abi,installed,armed,expired,error;
    // Legacy ABI field names: modified shared-rig calls and native-baseline restores.
    uint64_t seen_position,seen_rotation,forwarded_position,forwarded_rotation,weapon_updates,zero_restores;
    float blend,target_weight;
};
// Optional, lazy diagnostics; it does not change Config/Stats ABI2.
struct NADSE_DepthStats {
    uint32_t size,abi,installed,armed,supported,reason,zoom_index,reserved;
    uint64_t applied,unsupported,cache_refreshes,cache_checks,ads_bypassed;
    float native_distance,reference_distance,correction,zoom,target_fov,current_fov,gain,padding;
};
// Optional input-normalization diagnostics, polled only on explicit request.
struct NADSE_InputStats {
    uint32_t size,abi,installed,active,reason,pending,cache_entries,reserved;
    uint64_t observed,normalized,unsupported,restored,foreign_wins,quarantined;
    float ratio,yaw_gain,pitch_gain,padding;
};
static_assert(sizeof(NADSE_Config)==104,"NADSE_Config ABI");
static_assert(sizeof(NADSE_Stats)==80,"NADSE_Stats ABI");
static_assert(sizeof(NADSE_DepthStats)==104,"NADSE_DepthStats ABI");
static_assert(sizeof(NADSE_InputStats)==96,"NADSE_InputStats ABI");
// Entry rotation guard trace: writes to rig node 5 in the first 300 ms of a lease.
// slot 1 = rotation setter, 2 = branch rotation setter. caller is an offset into game.dll,
// or into the executable with the top bit set, or 0xffffffff.
#define NADSE_ROTATION_TRACE_ROWS 64
struct NADSE_RotationTraceRow {uint32_t slot,ms,caller,replaced;float q[4];};
struct NADSE_RotationTraceData {uint32_t size,count,guarded,enabled;NADSE_RotationTraceRow rows[NADSE_ROTATION_TRACE_ROWS];};
static_assert(sizeof(NADSE_RotationTraceData)==16+32*NADSE_ROTATION_TRACE_ROWS,"NADSE_RotationTraceData ABI");
NADSE_EXPORT uint32_t NADSE_Validate(const NADSE_Config*);
// Begin: 0 rejected/no owned lease; 1 armed; 2 owned cleanup required.
NADSE_EXPORT uint32_t NADSE_Begin(const NADSE_Config*,uint64_t* generation);
// Same ownership/cleanup contract. Saved placement is fully applied on the
// first fresh pose; native ADS still uses the ordinary 150ms release blend.
NADSE_EXPORT uint32_t NADSE_BeginSteady(const NADSE_Config*,uint64_t* generation);
// Opt-in SDK+90 policy. Pose startup remains available if optional input
// qualification is unavailable; InputStats reports whether it is active.
NADSE_EXPORT uint32_t NADSE_ValidateInput(const NADSE_Config*);
NADSE_EXPORT uint32_t NADSE_BeginInput(const NADSE_Config*,uint64_t* generation);
NADSE_EXPORT uint32_t NADSE_BeginSteadyInput(const NADSE_Config*,uint64_t* generation);
NADSE_EXPORT uint32_t NADSE_ReadInputStats(uint64_t generation,NADSE_InputStats*);
NADSE_EXPORT uint32_t NADSE_SetPlacement(uint64_t generation,float x,float y,float z);
// Presentation delta is separate from saved placement; all axes are metres.
NADSE_EXPORT uint32_t NADSE_SetADSPlacement(uint64_t generation,float x,float y,float z);
NADSE_EXPORT uint32_t NADSE_SetMotion(uint64_t generation,float dx,float dy,float dz);
// Atomic presentation motion: metres plus a parent-local unit quaternion.
// Rotation is limited to 35 degrees and applies only to the verified branch 5.
NADSE_EXPORT uint32_t NADSE_SetTransform(uint64_t generation,float dx,float dy,float dz,
    float qx,float qy,float qz,float qw);
// Explicit authored ADS rotation only; the ordinary motion API still yields.
NADSE_EXPORT uint32_t NADSE_SetAuthoredTransform(uint64_t generation,float dx,float dy,float dz,float qx,float qy,float qz,float qw);
// Suppress legacy depth inversion while the generation-owned zoom-selection
// policy supplies native baseline lens/depth inputs. active must be 0 or 1.
NADSE_EXPORT uint32_t NADSE_SetZoomPolicy(uint64_t generation,uint32_t active);
NADSE_EXPORT uint32_t NADSE_End(uint64_t generation);
// Generation 0 is accepted only when no lease is reserved.
// Health/counters stay atomic and fresh. Display values use one bounded
// complete-tuple snapshot. Timed expiry still drains/restores under its lock.
NADSE_EXPORT uint32_t NADSE_ReadStats(uint64_t generation,NADSE_Stats*);
NADSE_EXPORT uint32_t NADSE_ReadDepthStats(uint64_t generation,NADSE_DepthStats*);
NADSE_EXPORT uint32_t NADSE_Error(void);

// Optional Update-owned presentation phase; Config/Stats ABI2 is unchanged.
NADSE_EXPORT uint32_t NADSE_SetTransition(uint64_t generation,uint64_t epoch,float progress,uint32_t ads);

NADSE_EXPORT uint32_t NADSE_RotationTrace49(NADSE_RotationTraceData*);
NADSE_EXPORT uint32_t NADSE_SetRotationGuard49(uint32_t enabled);

// Entry position: the rig position first forwarded for a weapon is written again when a later steady lease
// for the same rig and weapon is armed, before the game's own first write.
struct NADSE_EntryPositionData {uint32_t size,enabled,writes,remembered;};
NADSE_EXPORT uint32_t NADSE_EntryPositionStats50(NADSE_EntryPositionData*);
NADSE_EXPORT uint32_t NADSE_SetEntryPosition50(uint32_t enabled);

// Draw animation on steady leases: the rig rises from `drop` metres below (and `back` metres behind) its
// placement over `milliseconds` with an ease-out. 0 ms switches it off. No generation: a presentation setting.
NADSE_EXPORT uint32_t NADSE_SetEntryAnimation50(uint32_t milliseconds,float drop,float back);
