local PORT51=mod.require('src/first_person/compat51.lua')
-- Build-specific native camera contract. RVAs are relative to game.dll.
-- tools/trace_native.py verifies these bytes against a supplied offline dump.
return {
    timestamp = 0x6b071448,
    image_size = 0x356e000,
    globals = {
        camera = 0x300be00,
        controller = 0x301c108,
        world = 0x2ec7478,
        player = 0x2ec4898,
        avatar = 0x2ec5180,
        wield = 0x2ec4850,
        weapons = 0x2ec5140,
    },
    functions = {
        -- Wrapper replaces RCX, but forwards EDX/R8D: pass (nil, avatar, weapon).
        enter = 0x1292a60,
        exit = 0x1293680,
        allowed = 0x12c8020,
    },
    alignment = {
        abi = 1,
        library = 'native/native_ads_alignment_26926980_734b54138b06.dll',
        duration_ms = 10500,
        executable = {
            name = 'helldivers2.exe', timestamp = 0x6b06e80f, image_size = 0x2a07000,
            unit_registry = 0x1ac08b8,
        },
        -- These call instructions stay intact: the native helper filters only
        -- the leased unit and these two callers, forwarding every other call.
        position_return = 0x129d619,
        rotation_return = 0x129d639,
    },
    pose = {
        -- Native validation owns this captured rig contract: branch5/9B115563
        -- contains l_hand(13), r_hand(34), weapon attachment8; camera50 is a
        -- sibling under root4. Its copied local vector cannot move that camera.
        abi = 2,
        library = 'native/native_ads_editor_26926980_10dc35a4daac.dll',
        -- On since 0.5.41-smooth.28: with a scoped weapon the held aim request scales look input by the
        -- sight's zoom level outside the sights too. The helper gives hip and normal aim the third-person feel
        -- and stands down in full ADS, where the scope's own scaling applies. All 16 code pins re-derived for 26926980.
        normalize_zoom_input = true,
        duration_ms = 30500,
        blend_ms = 150,
        -- Arms/weapon branch parent coordinates; screen-right/down remains live QA.
        offset_x = 0.15,
        offset_y = 0,
        offset_z = -0.12,
        executable = {
            name = 'helldivers2.exe', timestamp = 0x6b06e80f, image_size = 0x2a07000,
            unit_registry = 0x1ac08b8,
        },
    },
    fov = {
        abi = 1,ads_blend_ms=180,
        library = 'native/native_ads_fov_26926980_f35d76686fe6.dll',
        executable = { name = 'helldivers2.exe', timestamp = 0x6b06e80f, image_size = 0x2a07000 },
    },
    blur = {abi=1,library='native/native_ads_blur_26926980_a92048962137.dll'},
    -- Near clip: game.dll 0x1290BEB sets near 0.05 through CameraAPI+0x68 each update.
    -- pull_sight_distance: outside full ADS a sight's own near distance (0.22 m / 0.35 m for a scope's zoom
    -- levels) is pulled back to the game's 0.05, so a scoped weapon's viewmodel is not cut away at the hip.
    near = {abi=1,library='native/native_ads_near_26926980_4966721c1086.dll',pull_sight_distance=true},
    -- Owned normal4 body only: skip the native hipfire start/end events.
    held_fire = {abi=1,library='native/native_ads_heldfire_26926980_fc009f62c792.dll'},
    motion = {
        world_pose = {rva=0x1f2f60,hex='40534883ec204863dae8e2d6eaff488bc84c8b0041ff90e8000000488bcb48c1e10648034828488bc14883c4205bc3c3'},
    },
    camera = {
        abi=1,library='native/native_ads_camera_26926980_39683525badb.dll',
        forward=.18,up=.04,smoothing_ms=100,blend_ms=120,max_gap_ms=250,
        -- Both handoff eases are off: neither worked live on build 26568081 (SOURCE.md, "Live results").
        -- NativeADSCameraTest.camera_handoff(entry_ms, rotation_ms) still switches them for experiments.
        handoff={entry_ms=0,rotation_ms=0},
        -- Repeat the last native view while the camera is still attached to the rig on the way out.
        cut_hold=true,
        -- Keep the head camera at the native eye through a weapon swap or stim, so the returning view barely moves.
        eye_hold=true,
        -- On aim release the game drops the native view for two frames: anchor the camera to the third-person weapon.
        ads_anchor=true,
        -- Keep the head camera through seated interactions such as turning a valve.
        seated_head=true,
        -- Aim-view keeper: clear the game's aim-active byte so an aim release does not exit the native view.
        -- Done ONCE, on the frame the aim button goes up (the game acts on the release one frame later).
        -- Never per frame: that made the game re-run its aim entry every frame, the helpers misread full
        -- ADS, a scope lost its zoom scaling and up/down aim went dull in some directions (live 2026-11-13).
        keep_aim_view=true,
        -- Place the arm pieces' chest, collar and shoulder bones as on the body (arm_pieces.lua).
        body_sleeves=true,
        -- Put the rig's left hand on the weapon's grip bone, as the third-person hand is (grip_hand.lua).
        grip_hand=true,
        executable={name='helldivers2.exe',timestamp=0x6b06e80f,image_size=0x2a07000},
    },
    -- Optional manual diagnostic only: the paired native exit body event.
    -- Event semantics and its effect on the held weapon pose remain unproven.
    body_pose = {
        event = 0x372071D0,
        unit_api_global = 0x2ec46e0,
        api_offset = 0x18,
        exists_offset = 0x350,
        trigger_offset = 0x370,
        executable = {
            name = 'helldivers2.exe', timestamp = 0x6b06e80f, image_size = 0x2a07000,
            exists = { rva = 0x1f7470, hex = '48895c2408574883ec208bfae8cf91eaff488bc8488bd84c8b0041ff90b00100' },
            trigger = { rva = 0x1f7660, hex = '48895c2408574883ec208bda8bf9e8dd8feaff448bc38bd7488b4818488b5c24' },
        },
    },
    checks = {
        {name = "enter_wrapper", rva = 0x1292a60, hex = "40534883ec20488b1d9393d701488bcbe85b0000008b83fc0100003983f80100007509488d93001f"},
        {name = "constructor", rva = 0x1292ad0, hex = "4055535657488dac2478ffffff4881ec88010000488b0525153e014833c4488945500f57c033c041"},
        {name = "exit", rva = 0x1293680, hex = "405541544156488dac24d0feffff4881ec30020000488b0574093e014833c4488945708b81fc0100"},
        {name = "evaluator", rva = 0x129b160, hex = "48895c24205556574154415541564157488dac24e0fcffff4881ec20040000440f299c24c0030000"},
        {name = "controller_enter", rva = 0x12c7cb0, hex = "48895c2410574883ec20807904008bda488bf90f85010100008339000f85f8000000807905000f85"},
        {name = "controller_exit", rva = 0x12c7de0, hex = "4883ec28807904007446c6410400488b0d0b40d401e886b8fcff488b052fc9bf"},
        {name = "controller_update", rva = 0x12c7990, hex = "f30f114c24105741574883ec38488b05f4cebf014c8bf983b8880000000074128b90a8030000488d"},
        {name = "controller_aim_gate", rva = 0x12c7b93, hex = "48b8000000000000020049858424c0e853004c8b64243074083b1d5abed5017508498bcfe824020000"},
        {name = "input_desired_gate", rva = 0xab322b, hex = "488b0dd68e56024c8bb424b80000003a4104741984c074098bd3e8664a8100eb0c488b0db58e5602e8884b8100"},
        {name = "allowed", rva = 0x12c8020, hex = "48895c240848896c2410488974241857415641574883ec203b15eaafd5017452488b1df9d0bf0145"},
        {name = "allow_fpv_field", rva = 0x12c80fb, hex = "418bc9488b0ccee819f226ff80b8a0010000007482b001eb80"},
        {name = "root_position_call", rva = 0x129d615, hex = "41ff5138"},
        {name = "root_rotation_call", rva = 0x129d635, hex = "41ff5148"},
        {name = "pose_branch_position_call", rva = 0x129d26c, hex = "41ff5138"},
    },
}
