local PORT51=mod.require('src/first_person/compat51.lua')
-- Body-shaped sleeves on the first-person rig.
--
-- While the first-person rig is up the game moves the body's own arm pieces (sleeve with hand, shoulder
-- piece; left and right) onto the rig. Their arm bones land on the rig's arm bones, but their chest,
-- collar, spine and shoulder-group bones land on stand-in rig bones that sit nowhere near the arms, and
-- both sides share one chest although the rig's shoulders are 29 cm apart against the body's 41 cm. The
-- cloth skinned to those bones stretches into spikes and crumpled sleeve tops.
--
-- Here every such bone of a piece is linked to the rig's shoulder bone of the piece's own side and placed
-- as it sits on the body's torso: anchored at the shoulder joint, oriented by a torso frame. Each piece
-- owns its bones, so left and right get their own chest. The arm, hand and finger links stay the game's.
--
-- Torso frame, not arm frame: the first version copied the body bone relative to the body's upper-arm
-- bone. The body's arms do not follow the rig's (in a mission the body's hands were 0.8 m apart while the
-- rig aimed), so the sleeve caps swung to wherever the body's arm pointed (clip 2026-11-13). The body's
-- torso frame is its shoulder line and spine; the rig has no torso, so its frame is its shoulder line
-- and world up. Neither depends on how an arm is posed.
--
-- Triggers: the pieces are found and linked when the arm view begins, and again only when the game is
-- seen to have re-linked them (a hung chest bone no longer sits where it was put) or a piece dies. The
-- per-frame part is the placement itself: the rig's shoulders move every frame.
-- Spawned copies of the pieces were tried first (live 2026-11-13): the game never dresses a copy, so it
-- showed gore caps and no armour pattern, and a copied skeleton's collision blocked the weapon.
local M={}
local CHEST,SPINE_A,SPINE_B,GROUP=0x37EF0820,0x58D886FB,0x5A4BBAA2,0x315CD161
local SIDES={
    {name='left',collar=0xC4787B4E,shoulder=0x03752C98},
    {name='right',collar=0xB2BCD839,shoulder=0x1620B2CE},
}
local MAX_NODES,RESCAN,TOLERANCE=255,.25,.02

function M.new(backend,sr,deps)
    deps=deps or{}
    local clock=deps.clock or os.clock
    local self={scans=0,links=0,frames=0,reason='idle'}
    local pieces,identity,hung,next_scan,confirm_at={},nil,false,nil,nil
    local quick -- until when the lookup runs every update: the first moments after the arm view begins
    local U,W,M4,V,Q

    local function bind()
        U,W,M4,V,Q=sr.Unit,sr.World,sr.Matrix4x4,sr.Vector3,sr.Quaternion
        assert(PORT51.kind(U)=='table'and PORT51.kind(W)=='table'and PORT51.kind(M4)=='table'and PORT51.kind(V)=='table'
            and PORT51.kind(W.link_unit)=='function'and PORT51.kind(U.set_local_pose)=='function'
            and PORT51.kind(U.world_pose)=='function'and PORT51.kind(sr.Matrix4x4Box)~='nil'
            and PORT51.kind(Q)=='table'and PORT51.kind(Q.axis_angle)=='function'and PORT51.kind(Q.rotate)=='function'
            and PORT51.kind(Q.multiply)=='function'and PORT51.kind(M4.from_quaternion_position)=='function','Arm piece SDK unavailable')
    end
    local function usable(handle,count)
        return handle~=nil and U.alive(handle)==true and U.num_scene_graph_items(handle)==count
    end
    local function object(s,ref)
        return backend:_alignment_context({viewmodel=ref,avatar_owner=s.avatar_owner,avatar_index=s.avatar_index}).object
    end
    local function parent(address)
        local a,b,c,d,e,f=backend:_read(address+0x1D0,8):byte(1,6)
        return a+b*256+c*65536+d*16777216+e*4294967296+f*1099511627776
    end
    -- Bone name hashes of one unit, as {hash -> zero-based index}.
    local function names(address)
        local count=backend:_u32(address+0x70)
        assert(count>0 and count<=MAX_NODES,'Arm piece bone count out of range')
        local bytes=backend:_read(backend:_ptr(address+0xA0),count*4)
        local found={}
        for index=0,count-1 do
            local a,b,c,d=bytes:byte(index*4+1,index*4+4)
            found[a+b*256+c*65536+d*16777216]=index
        end
        return found,count
    end
    -- Which rig bone the game linked a piece bone to (mode 2), for handing the piece back.
    local function game_links(address,count)
        local bytes=backend:_read(backend:_ptr(address+0x98),count*4)
        local found={}
        for index=0,count-1 do
            local a,b,c,d=bytes:byte(index*4+1,index*4+4)
            if a+b*256==2 then found[index]=c+d*256 end
        end
        return found
    end

    local function release()
        if hung then
            hung=false
            -- The game links these bones itself when it moves the pieces; it does not reset the pose
            -- they carry, so an offset left behind would shift the sleeves on the body.
            for _,piece in ipairs(pieces)do
                if usable(piece.handle,piece.count)then
                    for _,bone in ipairs(piece.bones)do U.set_local_pose(piece.handle,bone.index+1,M4.identity())end
                end
                piece.placed=nil
            end
        end
    end
    -- Hand the pieces back to the links the game made, while they are still on the rig.
    local function restore()
        local was=hung
        release()
        if not was or not identity then return end
        local world=sr.Application.main_world()
        for _,piece in ipairs(pieces)do
            if usable(piece.handle,piece.count)and usable(identity.rig,identity.rig_count)then
                for _,bone in ipairs(piece.bones)do
                    if bone.home then W.link_unit(world,piece.handle,bone.index+1,identity.rig,bone.home+1)end
                end
            end
        end
    end
    local function forget()
        pieces,identity,hung,next_scan,confirm_at={},nil,false,nil,nil
    end

    local function scan(s,handles)
        self.scans=self.scans+1
        local rig_address,body_address=object(s,s.viewmodel),object(s,s.body)
        local rig_names,rig_count=names(rig_address)
        local body_names,body_count=names(body_address)
        local found={}
        for _,side in ipairs(SIDES)do
            side.rig_shoulder,side.body_shoulder=rig_names[side.shoulder],body_names[side.shoulder]
        end
        for ref,handle in pairs(handles)do
            if ref~=s.viewmodel and ref~=s.body then
                local ok,address=pcall(object,s,ref)
                if ok and address and parent(address)==rig_address then
                    local piece_names,count=names(address)
                    local side
                    for _,candidate in ipairs(SIDES)do
                        if piece_names[candidate.collar]and candidate.rig_shoulder and candidate.body_shoulder then side=candidate end
                    end
                    if side and usable(handle,count)then
                        local home=game_links(address,count)
                        local bones={}
                        -- The chest goes first: it is the bone the re-link check watches.
                        for _,hash in ipairs({CHEST,side.collar,SPINE_A,SPINE_B,GROUP})do
                            local index,source=piece_names[hash],body_names[hash]
                            if index and source then
                                -- Once hung, the link table shows this module's link: keep what the game had.
                                local known=identity and identity.homes[ref]
                                local target=home[index]
                                if known then target=known[index]or nil end
                                bones[#bones+1]={index=index,source=source,home=target or nil}
                            end
                        end
                        if #bones>0 and piece_names[CHEST]==bones[1].index then
                            found[#found+1]={ref=ref,handle=handle,count=count,side=side,bones=bones}
                        end
                    end
                end
            end
        end
        local homes={}
        for _,piece in ipairs(found)do
            homes[piece.ref]={}
            for _,bone in ipairs(piece.bones)do homes[piece.ref][bone.index]=bone.home or false end
        end
        identity={body_ref=s.body,rig_ref=s.viewmodel,body=handles[s.body],rig=handles[s.viewmodel],
            body_chest=body_names[CHEST],body_spine=body_names[SPINE_B],
            body_count=body_count,rig_count=rig_count,handles=handles,homes=homes}
        pieces=found
    end
    local function hang()
        local world=sr.Application.main_world()
        for _,piece in ipairs(pieces)do
            for _,bone in ipairs(piece.bones)do
                W.link_unit(world,piece.handle,bone.index+1,identity.rig,piece.side.rig_shoulder+1)
            end
            piece.placed=nil
        end
        hung=true;self.links=self.links+1
    end

    -- Shortest rotation taking one direction to another.
    -- Opposite directions have no shortest way: turn half round about the given axis.
    local function arc(from,to,half_turn_axis)
        local axis=V.cross(from,to)
        local sine,cosine=V.length(axis),V.dot(from,to)
        if sine<1e-6 then return cosine<0 and Q.axis_angle(half_turn_axis,math.pi)or nil end
        return Q.axis_angle(V.normalize(axis),math.atan2(sine,cosine))
    end
    local function across(up,line)return up-line*V.dot(up,line)end
    -- The rotation that carries the body's torso frame (shoulder line, spine) onto the rig's (shoulder
    -- line, world up). Quaternion.multiply(second,first) applies first, then second (checked live).
    local function torso_turn()
        local left,right=SIDES[1],SIDES[2]
        if not(left.body_shoulder and right.body_shoulder and left.rig_shoulder and right.rig_shoulder
            and identity.body_chest and identity.body_spine)then return nil end
        local body,rig=identity.body,identity.rig
        local body_line=U.world_position(body,right.body_shoulder+1)-U.world_position(body,left.body_shoulder+1)
        local rig_line=U.world_position(rig,right.rig_shoulder+1)-U.world_position(rig,left.rig_shoulder+1)
        local spine=U.world_position(body,identity.body_chest+1)-U.world_position(body,identity.body_spine+1)
        if V.length(body_line)<.05 or V.length(rig_line)<.05 or V.length(spine)<.02 then return nil end
        body_line,rig_line=V.normalize(body_line),V.normalize(rig_line)
        local turn=arc(body_line,rig_line,V(0,0,1))
        local body_up=across(spine,body_line)
        local rig_up=across(V(0,0,1),rig_line)
        if V.length(body_up)<1e-4 or V.length(rig_up)<1e-4 then return turn end
        body_up,rig_up=V.normalize(body_up),V.normalize(rig_up)
        if turn then body_up=Q.rotate(turn,body_up)end
        local roll=arc(body_up,rig_up,rig_line)
        if roll and turn then return Q.multiply(roll,turn)end
        return roll or turn or Q.identity()
    end

    function self:update(s,active,handles)
        local ok,why=pcall(function()
            bind()
            if not active or PORT51.kind(s)~='table'or PORT51.kind(handles)~='table'
                or not handles[s.body]or not handles[s.viewmodel]then
                release();quick=nil;self.reason='waiting';return
            end
            local now=clock()
            -- The pieces arrive within a quarter of a second of the view beginning (recorded live 2026-11-15);
            -- at RESCAN the sleeves could sit wrong that long, so look every update for the first 0.6 s.
            if not quick or now<quick-.6 then quick=now+.6 end
            local changed=not identity or identity.body_ref~=s.body or identity.rig_ref~=s.viewmodel
                or identity.handles~=handles or identity.body~=handles[s.body]or identity.rig~=handles[s.viewmodel]
            if changed then release();forget()end
            local lost=false
            for _,piece in ipairs(pieces)do lost=lost or not usable(piece.handle,piece.count)end
            if lost then hung=false;forget()end
            -- No engine event announces the pieces arriving on the rig: look when the arm view begins,
            -- a few times a second until they are there, and once more shortly after.
            if not identity or #pieces==0 or confirm_at and now>=confirm_at then
                if #pieces==0 and now<quick or not next_scan or now>=next_scan or now<next_scan-RESCAN then
                    local before=#pieces
                    local confirming=identity~=nil and before>0
                    scan(s,handles)
                    next_scan=now+RESCAN
                    if confirming then confirm_at=nil elseif #pieces>0 then confirm_at=now+.5 end
                    if #pieces~=before then hung=false end
                end
            end
            if #pieces==0 then self.reason='no pieces on the rig';return end
            if not usable(identity.body,identity.body_count)or not usable(identity.rig,identity.rig_count)then
                self.reason='body or rig unavailable';return
            end
            local stale=not hung
            for _,piece in ipairs(pieces)do
                if piece.placed then
                    local want=M4.translation(M4.multiply(piece.placed:unbox(),U.world_pose(identity.rig,piece.side.rig_shoulder+1)))
                    local have=M4.translation(U.world_pose(piece.handle,piece.bones[1].index+1))
                    if V.length(have-want)>TOLERANCE then stale=true end
                end
            end
            if stale then hang()end
            local turn=torso_turn()
            if not turn then self.reason='torso frame unavailable';return end
            for _,side in ipairs(SIDES)do
                if side.body_shoulder and side.rig_shoulder then
                    side.body_at=U.world_position(identity.body,side.body_shoulder+1)
                    side.rig_at=U.world_position(identity.rig,side.rig_shoulder+1)
                    side.inverse=M4.inverse(U.world_pose(identity.rig,side.rig_shoulder+1))
                end
            end
            for _,piece in ipairs(pieces)do
                for position,bone in ipairs(piece.bones)do
                    local side=piece.side
                    local at=side.rig_at+Q.rotate(turn,U.world_position(identity.body,bone.source+1)-side.body_at)
                    local facing=Q.multiply(turn,U.world_rotation(identity.body,bone.source+1))
                    local pose=M4.multiply(M4.from_quaternion_position(facing,at),side.inverse)
                    U.set_local_pose(piece.handle,bone.index+1,pose)
                    if position==1 then
                        if piece.placed then piece.placed:store(pose)else piece.placed=sr.Matrix4x4Box(pose)end
                    end
                end
            end
            self.frames=self.frames+1;self.reason='active'
        end)
        if not ok then self.reason=tostring(why);self.errors=(self.errors or 0)+1 end
        return ok
    end
    function self:stop()
        local ok,why=pcall(function()if hung then bind();restore()end;forget()end)
        if not ok then forget();self.reason=tostring(why)else self.reason='idle'end
        return true
    end
    function self:is_clean()return hung==false end
    function self:result()
        return{pieces=#pieces,hung=hung,scans=self.scans,links=self.links,frames=self.frames,errors=self.errors or 0,reason=self.reason}
    end
    return self
end
return M
