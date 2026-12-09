local PORT51=mod.require('src/first_person/compat51.lua')
-- Left hand on the weapon's grip point.
--
-- Every weapon unit carries a left-hand grip bone (name hash 67C94E4B). The game pins the third-person
-- body's left hand to it exactly, position and rotation (live 2026-11-13: 0.0 mm apart, also while the
-- first-person rig is the view). The rig's own animation does not: on a rifle its left hand sat 3.2 cm
-- from the grip bone and turned 54 degrees from it. Here the left arm is bent at shoulder and elbow so
-- the hand lands on the grip bone, and the hand takes the bone's rotation.
--
-- The rig's own bones are NOT written: the game's animation runs after the kit's update and overwrote
-- every such write before it was drawn (0.5.41-smooth.41: the hand never moved on screen). What is drawn
-- is the arm pieces the game links bone by bone onto the rig, and a linked bone keeps the local pose it
-- is given as an offset from its rig bone (the sleeve module relies on the same thing). So each piece
-- bone linked to the left upper arm, forearm or hand gets the offset that carries it from the animated
-- pose to the solved one.
--
-- Fingers come from the body. With the wrist exactly on the grip bone the first-person animation's fist
-- still hung below the foregrip (photo-mode comparison 2026-11-14): its fingers are shaped for where
-- that animation put the hand. The body's left hand is the one the game shapes around the grip, so
-- every finger bone takes the pose it has on the body relative to the body's hand.
--
-- Which grip bone, and whether at all, is read off the body (live 2026-11-14). A weapon can carry two
-- grip bones: on a rifle with a foregrip the body's hand sat exactly on the attachment's bone (0.0 mm)
-- while the weapon's own bone, 17 cm from there, was the nearer one to the rig's animated hand, and the
-- nearest-to-the-rig rule of 0.5.41-smooth.44 took that wrong one. On another weapon the game does not
-- pin the body's hand at all (54 cm from the grip bone): there the first-person animation already holds
-- the weapon (1.8 cm) and the body's hand shape is not a grip. So the grip bone is the one the body's
-- left hand is on, and without one the first-person animation is left as it is.
--
-- The body says WHICH grip bone, not WHEN (live recording 2026-11-14, after "it goes back and forth
-- between the holds whenever I move" and "still can find movements it breaks"). In some movements the
-- body's hand really leaves the grip bone for a second or more (22-29 cm) while the rig's hand stays at
-- the weapon (10.9 cm from the bone throughout), and following the body there dropped the correction
-- mid-hold. So once the body's hand has been on a bone (within PINNED), that bone stays the one in use
-- for as long as it is known, and whether the correction applies is the rig hand's own distance to it,
-- as before. The finger shape is the body's while its hand is on the bone and the last such shape
-- otherwise; it is stored every pinned frame because only hindsight tells which frame was the last.
-- The hand is also compared with the bone's previous position: pinned by the game's solve, it trails
-- the bone's position at the kit's update by up to a frame of travel.
--
-- What is known about a weapon outlives the arm view (live recording 2026-11-14): each time the view
-- came back after an action, the bone in use had been forgotten and the hand sat in the animation's
-- hold until the body's hand was next on the bone (0.27 s there, longer whenever the body's hand was
-- elsewhere). The bone and the finger shape are now kept until the weapon unit is gone or the body's
-- hand is on another bone.
--
-- The arm pieces are looked up again until the hand itself is among them (live 2026-11-14: a lookup
-- made as the arm view came back found one forearm bone on the rig and nothing else, the game not yet
-- having hung the rest; with "some piece found" as the test, that stood until the next weapon and the
-- hand stayed uncorrected). There is no event for the game hanging a piece, so while the hand bone is
-- missing the lookup repeats a few times a second, and once more CONFIRM seconds after the view begins.
--
-- The right arm gets the same treatment (user request 2026-11-14). The weapon does not hang on the rig's
-- right hand but on a weapon bone beside it (rig bone 8, name 4FDD3337), which the body has too (its
-- bone 84), so "as third person holds it" is the body's right hand seen from the body's weapon bone,
-- carried onto the rig's weapon bone. Measured live on a rifle: the rig's right hand sat 1.6 cm and
-- about 8 degrees from there. Fingers take the body's shape every frame; nothing is latched, because
-- the body's right hand is always described relative to its own weapon bone.
--
-- The elbow keeps a bend (live 2026-11-14, "duplicate of arm screen" while aiming). On a rifle the grip
-- bone was 101 % of the rig arm's length from the rig's shoulder, at the hip already; the body's own arm
-- is straight there too (100 %). Solved to full length the elbow lies on the line from shoulder to grip,
-- which crosses the view while aiming, and the upper arm came through the forearm armour and cut its
-- screen in two. The animation holds the same weapon at 91 %. So the arm is stretched to STRETCH of
-- its length at most, or as far as the animation has it if that is more, and the hand stops on the way
-- to the grip when the grip is further than that (3.5 cm short on that rifle).
--
-- The pieces are also looked up again when aiming starts or stops, and once a second while the arm view
-- lasts (2026-11-15). With the arm-and-hand piece corrected and the forearm armour piece not, the armour
-- and its screen stay at the animated place beside the corrected arm: that is what a capture with the
-- armour piece taken out of the list looked like, and what "two arm screens while aiming" looked like.
-- "The hand bone is among them" does not say the armour piece is, and nothing announces the game
-- hanging it later. A lookup changes nothing on screen: offsets are cleared and written again within
-- the same update.
--
-- The forearm rolls with the hand (user screenshot 2026-11-15: a blue edge of a second screen showing
-- from under the armour's cuff while aiming). The arm piece carries a wrist screen of its own under the
-- forearm armour; it rides the hand, the armour rides the forearm, and unmoved they cover each other.
-- The hand takes the grip bone's rotation, up to 54 degrees from the animated one, and with the forearm
-- only swung into place that whole turn sat in the wrist, so the hidden screen turned out from under
-- the armour. The part of the hand's turn that goes around the forearm's own axis is now given to the
-- forearm, as a real forearm does; only the bending of the wrist stays in the wrist.
--
-- The rig's own wrist screen is hidden while the left arm is corrected (2026-11-15). The rig draws one
-- mesh of its own with two materials (4124 vertices on the rifle rig); it holds a wrist screen that
-- follows the rig's ANIMATED forearm and normally sits under the forearm armour. With the arm moved to
-- the grip it stays behind and shows as a blue edge at the armour's cuff. Captured while aiming with
-- each rig mesh hidden in turn: the edge went only with that mesh, and nothing else changed. It is
-- switched off when the left arm's correction starts and back on when it ends: an edge, not a poll.
--
-- An animation that turns the weapon in the hand: smooth.58 switched the corrections off whenever the rig's
-- weapon bone moved in the rig's hand. That was the wrong signal (the revolver spin never moves it) and it
-- made the hands reset during ordinary play, so it is gone; see in_hand for what handles a spin.
--
-- Per frame by nature: the animated arm moves every frame, so the offsets do too. The weapon and the
-- pieces are looked up when the arm view begins, when the handle set changes, when one disappears, or
-- while none is known (a few times a second).
local M={}
local GRIP,HAND_NAME=0x67C94E4B,0x5C0C68D3
local RIGHT_NAME,ATTACH=0x248004F5,0x4FDD3337
local RIGHT={shoulder=30,elbow=32,hand=34} -- rig bones of the right arm, zero-based
local SHOULDER,ELBOW,HAND,ARM_PARENT,RIG_NODES=10,12,13,7,63 -- rig bones, zero-based (SDK index is +1)
-- Live 2026-11-14: on a scoped rifle the animated hand rests 10.7 cm from the grip bone, so the first
-- 8/15 cm window only applied 61 % of the correction there. A reload takes the hand 60 cm away.
local FULL,NONE,RESCAN,MAX_NODES=.20,.32,.25,255
local STRETCH=.95
-- The body's hand is on a grip bone within PINNED metres; a newly found bone eases in over EASE seconds.
local PINNED,EASE,CONFIRM,PERIOD=.02,.15,.5,1
-- Weapon moving in the hand: radians and metres a second as seen from the animated right hand.
-- A spin turns the weapon in the body's hand at about 1500 degrees a second; ordinary carrying stays far below
-- these (lower limits made the hands shift all the time).
local TURNING,SLIDING,CALM=math.rad(400),1.5,.25
-- The rig playing its own animation: its weapon bone or left hand moving this fast as its right hand sees them.
local RIG_TURN,RIG_SLIDE,RIG_CALM=math.rad(45),.15,.5
-- A spin lasts until hand and weapon are back as they were when it began (within AWAY_TURN and AWAY_SLIDE):
-- the animation pauses between turns with the hand still out of place, and easing back in each pause made the
-- hand try to reset (user report 2026-11-15). Should they never come back, it ends SETTLE seconds after the
-- last movement faster than STIR_TURN or STIR_SLIDE.
local AWAY_TURN,AWAY_SLIDE,STIR_TURN,STIR_SLIDE,SETTLE=math.rad(12),.03,math.rad(30),.1,3
-- Another weapon in hand (the snapshot's weapon id changes, or its weapon_transition flag starts or ends: edges,
-- not a poll; the live snapshot carries request_weapon and weapon_transition, checked 2026-11-15). The weapon on the back is
-- still a live unit with a grip bone, so nothing looked missing and the new weapon was only found by the
-- once-a-second lookup: the arms moved into place late or sat detached for a moment (user report
-- 2026-11-15). Look again at once and after each of these delays, since the game hangs the new units on the
-- rig a few frames later; the left hand's remembered grip belongs to the old weapon and is dropped.
local SWAP={.1,.25,.5}
-- After the arm view begins (also after every weapon swap: the view is off for about 0.7 s while the weapon
-- changes) the game hangs the arm pieces on the rig within a quarter of a second, with no event. Recorded
-- live 2026-11-15: at four lookups a second the arms sat uncorrected for up to 0.25 s and then jumped. So
-- for the first QUICK seconds the lookup runs every update while something is missing, then at RESCAN.
local QUICK=.6
local ASIDE=.2 -- seconds for the left hand to leave and come back around a one-handed spin
-- Piece bones the sleeve module places itself (chest, collars, spines, shoulder group): never offset here.
local SLEEVE={[0x37EF0820]=true,[0xC4787B4E]=true,[0xB2BCD839]=true,[0x58D886FB]=true,[0x5A4BBAA2]=true,[0x315CD161]=true}

-- Two-bone reach: where the elbow goes so the hand lands on the target, bending on the side it bends now.
function M.solve(V,S,E,H,T)
    local upper,lower=V.length(E-S),V.length(H-E)
    local to=T-S
    local limit=math.min(upper+lower-.001,math.max((upper+lower)*STRETCH,V.length(H-S)))
    local reach=math.max(math.abs(upper-lower)+.001,math.min(limit,V.length(to)))
    local normal=V.cross(to,E-S)
    if V.length(to)<1e-5 or V.length(normal)<1e-5 then return nil end
    local direction=V.normalize(to)
    local along=(upper*upper-lower*lower+reach*reach)/(2*reach)
    local out=math.sqrt(math.max(0,upper*upper-along*along))
    local side=V.normalize(V.cross(V.normalize(normal),direction))
    if V.dot(side,E-S)<0 then side=-side end
    return S+direction*along+side*out,S+direction*reach
end
-- How much of the correction applies at a given hand-to-grip distance: all of it near the grip, none
-- once the animation has clearly taken the hand elsewhere (reload, throw).
function M.weight(distance)
    if distance<=FULL then return 1 end
    if distance>=NONE then return 0 end
    return (NONE-distance)/(NONE-FULL)
end

function M.new(backend,sr,deps)
    deps=deps or{}
    local clock=deps.clock or os.clock
    local self={frames=0,scans=0,reason='idle',distance=nil}
    local candidates,pieces,seen_handles,next_scan,was_active,written={},{},nil,nil,false,false
    local complete,confirm=false,nil
    local right_partial=false
    local whole={left=false,right=false} -- the arm's own hand bone is among the pieces found
    local aim,periodic=nil,nil
    local held_at,held_time,busy_until,steady=nil,nil,nil,1
    local body,body_hand,body_count
    local body_right,body_attach,rig_attach
    -- The unit hung on the rig's weapon bone, and the spin state (see in_hand).
    local gun,gun_turned,rest,rest_keep,rel_at,rel_time,spin_until=nil,false,nil,0,nil,nil,nil
    local aside,aside_time,aside_rest,aside_ref=0,nil,nil,nil
    local rig_at,rig_time,rig_until=nil,nil,nil
    local weapon_id,soon=nil,{}
    local began -- when the arm view last began
    -- Grip bones the body's left hand has been on, by weapon unit. After a swap the body's hand takes about a
    -- third of a second to reach the grip again (recorded live) while the rig's hand is there from the first
    -- frame, so the left hand waited and then moved into place. A grip known from before is used at once.
    local known=setmetatable({},{__mode='k'})
    local stirred -- when hand or weapon last moved during a spin
    local body_ref,ref_at,rest_ref -- what the body's right arm hangs on, and the hand as that bone sees it
    local drawn={left=false,right=false}
    local hidden -- {rig=handle,meshes={index,...}} while the rig's own screen mesh is switched off
    local current,on,pin,last=nil,false,0,nil
    local shapes={} -- by body finger bone: its pose relative to the body's hand while that hand was on the bone
    local U,M4,V,Q

    local function bind()
        U,M4,V,Q=sr.Unit,sr.Matrix4x4,sr.Vector3,sr.Quaternion
        assert(PORT51.kind(U)=='table'and PORT51.kind(M4)=='table'and PORT51.kind(V)=='table'and PORT51.kind(Q)=='table'
            and PORT51.kind(Q.axis_angle)=='function'and PORT51.kind(Q.rotate)=='function'and PORT51.kind(Q.multiply)=='function'
            and PORT51.kind(Q.lerp)=='function'and PORT51.kind(M4.from_quaternion_position)=='function'
            and PORT51.kind(M4.rotation)=='function'and PORT51.kind(Q.inverse)=='function'
            and PORT51.kind(Q.to_elements)=='function'and PORT51.kind(Q.from_elements)=='function'and PORT51.kind(sr.Matrix4x4Box)~='nil','Grip hand SDK unavailable')
    end
    local function usable(handle,count)
        return handle~=nil and U.alive(handle)==true and U.num_scene_graph_items(handle)==count
    end
    local function words(address,count)
        local bytes=backend:_read(address,count*4);local out={}
        for index=0,count-1 do
            local a,b,c,d=bytes:byte(index*4+1,index*4+4)
            out[index]={low=a+b*256,high=c+d*256,value=a+b*256+c*65536+d*16777216}
        end
        return out
    end
    local function object(s,ref)
        return backend:_alignment_context({viewmodel=ref,avatar_owner=s.avatar_owner,avatar_index=s.avatar_index}).object
    end
    -- Which arm and which part of it a rig bone belongs to: walk up the rig's own parents (link mode 1).
    local function rig_segments(address)
        local links=words(backend:_ptr(address+0x98),RIG_NODES)
        local segment,side={},{}
        for index=0,RIG_NODES-1 do
            local at,steps=index,0
            while at and steps<RIG_NODES do
                if at==HAND then segment[index],side[index]='hand','left';break end
                if at==ELBOW then segment[index],side[index]='elbow','left';break end
                if at==SHOULDER then segment[index],side[index]='shoulder','left';break end
                if at==RIGHT.hand then segment[index],side[index]='hand','right';break end
                if at==RIGHT.elbow then segment[index],side[index]='elbow','right';break end
                if at==RIGHT.shoulder then segment[index],side[index]='shoulder','right';break end
                local link=links[at]
                at=link.low==1 and link.high~=at and link.high or nil;steps=steps+1
            end
        end
        return segment,side
    end
    local function scan(s,handles)
        self.scans=self.scans+1
        local weapons,found,hung={},{},nil
        local rig_address=object(s,s.viewmodel)
        local segment,side=rig_segments(rig_address)
        -- Finger bones carry the same names on the rig and on the body.
        local rig_names=words(backend:_ptr(rig_address+0xA0),RIG_NODES)
        local on_body={}
        body,body_hand,body_count=nil,nil,nil
        body_right,body_attach,rig_attach,body_ref=nil,nil,nil,nil
        for index=0,RIG_NODES-1 do if rig_names[index].value==ATTACH then rig_attach=index+1 end end
        pcall(function()
            local address=object(s,s.body)
            local count=backend:_u32(address+0x70)
            assert(count>0 and count<=MAX_NODES and handles[s.body])
            local names=words(backend:_ptr(address+0xA0),count)
            for index=0,count-1 do on_body[names[index].value]=index+1 end
            if on_body[HAND_NAME]then body,body_hand,body_count=handles[s.body],on_body[HAND_NAME],count end
            body_right,body_attach=on_body[RIGHT_NAME],on_body[ATTACH]
            -- The bone the right upper arm hangs on (its own parent, link mode 1), else the upper arm.
            local upper=on_body[rig_names[RIGHT.shoulder].value]
            if upper then
                local link=words(backend:_ptr(address+0x98),count)[upper-1]
                body_ref=link.low==1 and link.high<count and link.high+1 or upper
            end
        end)
        for ref,handle in pairs(handles)do
            if ref~=s.body and ref~=s.viewmodel and U.alive(handle)==true then
                pcall(function()
                    local address=object(s,ref)
                    local count=backend:_u32(address+0x70)
                    assert(count>0 and count<=MAX_NODES)
                    local names=words(backend:_ptr(address+0xA0),count)
                    for index=0,count-1 do
                        if names[index].value==GRIP then weapons[#weapons+1]={handle=handle,node=index+1,count=count};break end
                    end
                    local a,b,c,d,e,f=backend:_read(address+0x1D0,8):byte(1,6)
                    if a+b*256+c*65536+d*16777216+e*4294967296+f*1099511627776~=rig_address then return end
                    local links=words(backend:_ptr(address+0x98),count)
                    if rig_attach and links[0].low==2 and links[0].high==rig_attach-1 then hung={handle=handle,count=count}end
                    local bones={}
                    for index=0,count-1 do
                        local link=links[index]
                        local part=link.low==2 and segment[link.high]
                        if part and not SLEEVE[names[index].value]then
                            local finger=part=='hand'and link.high~=HAND and link.high~=RIGHT.hand and body
                                and on_body[rig_names[link.high].value]or nil
                            bones[#bones+1]={node=index+1,rig=link.high+1,part=part,side=side[link.high],finger=finger}
                        end
                    end
                    if #bones>0 then found[#found+1]={handle=handle,count=count,bones=bones}end
                end)
            end
        end
        complete=false
        local right_whole,right_any=false,false
        for _,piece in ipairs(found)do
            for _,bone in ipairs(piece.bones)do
                complete=complete or bone.rig==HAND+1
                right_whole=right_whole or bone.rig==RIGHT.hand+1
                right_any=right_any or bone.side=='right'
            end
        end
        whole.left,whole.right=complete,right_whole
        right_partial=right_any and not right_whole -- armour there, arm not yet
        -- A grip bone found again keeps where it was last frame (the trailing-hand comparison needs it).
        for _,weapon in ipairs(weapons)do
            for _,old in ipairs(candidates)do
                if old.handle==weapon.handle and old.node==weapon.node then weapon.at=old.at end
            end
        end
        candidates,pieces,seen_handles=weapons,found,handles
        if gun_turned and gun and not(hung and hung.handle==gun.handle)then
            if usable(gun.handle,gun.count)then U.set_local_pose(gun.handle,1,M4.identity())end
            gun_turned,rest=false,nil
        end
        gun=hung
    end
    -- The weapon keeps a written offset just as the arm pieces do: clear it once.
    local function gun_release()
        if gun_turned then
            gun_turned=false
            if gun and usable(gun.handle,gun.count)then U.set_local_pose(gun.handle,1,M4.identity())end
        end
        rest,rest_keep,spin_until,rest_ref,stirred=nil,0,nil,nil,nil
    end
    local function elements(pose)
        local p=M4.translation(pose);local x,y,z,w=Q.to_elements(M4.rotation(pose))
        return{V.x(p),V.y(p),V.z(p),x,y,z,w}
    end
    -- The body's right hand as its own weapon bone sees it. Some animations exist only on the body: the
    -- revolver spin turns the body's weapon in the body's hand at about 1500 degrees a second while the
    -- rig's weapon bone stays still in the rig's hand (recorded live). Carried over as it stands, the hand
    -- would circle a still gun. So while the weapon moves that fast in the body's hand, the hand keeps the
    -- place it had on the weapon before, and the weapon unit on the rig takes the motion instead: its root
    -- is linked to the rig's weapon bone and keeps a written offset (checked live), like an arm piece.
    -- The body's hand also moves during such an animation and the rig's does not, so what the hand has
    -- moved since then, as the bone its arm hangs on sees it, is added to the place it keeps.
    -- No event marks the spin, so the body's two bones are compared every update.
    -- True while the rig plays an animation of its own (a reload: recorded live, the rifle's reload also moves
    -- the body's weapon fast in its hand). The spin handling is for animations the rig does not have, where
    -- the rig holds perfectly still (under 8 degrees a second at rest), so it stays out of these.
    local function rig_moving(rig,now)
        local hand=M4.inverse(U.world_pose(rig,RIGHT.hand+1))
        local at=elements(M4.multiply(U.world_pose(rig,rig_attach),hand))
        local left=M4.translation(M4.multiply(U.world_pose(rig,HAND+1),hand))
        at[8],at[9],at[10]=V.x(left),V.y(left),V.z(left)
        local before,elapsed=rig_at,rig_time and now-rig_time or 0
        rig_at,rig_time=at,now
        if before and elapsed>0 and elapsed<.25 then
            local slid=math.sqrt((at[1]-before[1])^2+(at[2]-before[2])^2+(at[3]-before[3])^2)
            local other=math.sqrt((at[8]-before[8])^2+(at[9]-before[9])^2+(at[10]-before[10])^2)
            local turned=2*math.acos(math.min(1,math.abs(at[4]*before[4]+at[5]*before[5]+at[6]*before[6]+at[7]*before[7])))
            if turned>RIG_TURN*elapsed or slid>RIG_SLIDE*elapsed or other>RIG_SLIDE*elapsed then rig_until=now+RIG_CALM end
        end
        if rig_until and now<rig_until-RIG_CALM-.01 then rig_until=nil end
        return rig_until~=nil and now<rig_until
    end
    local function in_hand(now,aimed)
        local rel=M4.multiply(U.world_pose(body,body_right),M4.inverse(U.world_pose(body,body_attach)))
        local at=elements(rel)
        local before,elapsed=rel_at,rel_time and now-rel_time or 0
        rel_at,rel_time=at,now
        local seen=body_ref and M4.multiply(U.world_pose(body,body_right),M4.inverse(U.world_pose(body,body_ref)))or nil
        local seen_before=ref_at
        ref_at=seen and elements(seen)or nil
        if before and elapsed>0 and elapsed<.25 then
            local slid=math.sqrt((at[1]-before[1])^2+(at[2]-before[2])^2+(at[3]-before[3])^2)
            local turned=2*math.acos(math.min(1,math.abs(at[4]*before[4]+at[5]*before[5]+at[6]*before[6]+at[7]*before[7])))
            if gun and not aimed and(turned>TURNING*elapsed or slid>SLIDING*elapsed)then
                if not rest then rest,rest_ref=before,seen_before end
                rest_keep=1;spin_until=now+CALM
            end
            if rest then
                local function apart(a,b)
                    return 2*math.acos(math.min(1,math.abs(a[4]*b[4]+a[5]*b[5]+a[6]*b[6]+a[7]*b[7]))),
                        math.sqrt((a[1]-b[1])^2+(a[2]-b[2])^2+(a[3]-b[3])^2)
                end
                local moved,shifted=0,0
                if ref_at and seen_before then moved,shifted=apart(ref_at,seen_before)end
                if turned>STIR_TURN*elapsed or slid>STIR_SLIDE*elapsed or moved>STIR_TURN*elapsed or shifted>STIR_SLIDE*elapsed
                    or not stirred or now<stirred then stirred=now end
                local angle,gap=apart(at,rest)
                local away=angle>AWAY_TURN or gap>AWAY_SLIDE
                if not away and ref_at and rest_ref then angle,gap=apart(ref_at,rest_ref);away=angle>AWAY_TURN or gap>AWAY_SLIDE end
                if away and now-stirred<SETTLE then rest_keep=1;spin_until=now+CALM end
            end
        end
        if not rest then return rel end
        if aimed then gun_release();return rel end -- never shift a weapon that is being aimed or that the rig is animating
        if spin_until and now<spin_until-CALM-.01 then spin_until=nil end
        if not(spin_until and now<spin_until)then
            rest_keep=rest_keep-(elapsed>0 and math.min(EASE,elapsed)/EASE or 1)
        end
        if rest_keep<=0 or not(gun and usable(gun.handle,gun.count))then gun_release();return rel end
        local held=M4.from_quaternion_position(Q.from_elements(rest[4],rest[5],rest[6],rest[7]),V(rest[1],rest[2],rest[3]))
        if seen and rest_ref then
            local was=M4.from_quaternion_position(Q.from_elements(rest_ref[4],rest_ref[5],rest_ref[6],rest_ref[7]),V(rest_ref[1],rest_ref[2],rest_ref[3]))
            held=M4.multiply(M4.multiply(seen,M4.inverse(was)),held)
        end
        if rest_keep<1 then
            held=M4.from_quaternion_position(Q.lerp(M4.rotation(rel),M4.rotation(held),rest_keep),
                V.lerp(M4.translation(rel),M4.translation(held),rest_keep))
        end
        return held,rel
    end
    -- Shortest rotation taking one direction to another.
    local function arc(from,to)
        from,to=V.normalize(from),V.normalize(to)
        local axis=V.cross(from,to)
        local sine,cosine=V.length(axis),V.dot(from,to)
        if sine<1e-6 then return Q.identity()end
        return Q.axis_angle(V.normalize(axis),math.atan2(sine,cosine))
    end
    -- Linked bones keep whatever local pose they were given: clear it once when the correction ends.
    local function release(only)
        for _,name in ipairs(only and{only}or{'left','right'})do
            if drawn[name]then
                drawn[name]=false
                for _,piece in ipairs(pieces)do
                    if usable(piece.handle,piece.count)then
                        for _,bone in ipairs(piece.bones)do
                            if bone.side==name then U.set_local_pose(piece.handle,bone.node,M4.identity())end
                        end
                    end
                end
            end
        end
        written=drawn.left or drawn.right
    end
    -- Bend one arm at shoulder and elbow so its hand is at T turned as `turn`, and give every piece bone
    -- linked to that arm the offset from its animated pose. shape_of(bone) is a finger's pose relative to
    -- the hand, or nil for a bone that rides along rigidly with its part.
    local function pose_arm(name,arm,rig,S,E,H,T,turn,hand_old,shape_of)
        -- When the arm view begins the game hangs the pieces on the rig over a few frames; the first lookup
        -- can find the armour without the arm (recorded live: 2 pieces and 8 bones, 4 and 44 a frame later).
        -- Moving only those showed the arm apart from its armour for a moment, so wait for the hand.
        if not whole[name]then self.partial=(self.partial or 0)+1;return false end
        local E2,reached=M.solve(V,S,E,H,T)
        if not E2 then return false end
        T=reached -- short of the target when the arm would have to straighten
        -- Quaternion.multiply(second,first) applies first, then second (checked live).
        local shoulder_old,elbow_old=U.world_rotation(rig,arm.shoulder+1),U.world_rotation(rig,arm.elbow+1)
        local swing=arc(E-S,E2-S)
        local bend=arc(Q.rotate(swing,H-E),T-E2)
        -- What the hand turns beyond the swung forearm, and the part of it around the forearm's axis.
        local carried=Q.multiply(bend,swing)
        local extra=Q.multiply(Q.multiply(turn,Q.inverse(hand_old)),Q.inverse(carried))
        local axis=V.normalize(T-E2)
        local x,y,z,w=Q.to_elements(extra)
        local along=x*V.x(axis)+y*V.y(axis)+z*V.z(axis)
        local size=math.sqrt(along*along+w*w)
        local roll=Q.identity()
        if size>1e-6 then
            if w<0 then along,w=-along,-w end
            roll=Q.from_elements(V.x(axis)*along/size,V.y(axis)*along/size,V.z(axis)*along/size,w/size)
        end
        -- For each part: the rigid move from its animated pose to its solved pose.
        local function move(old_rotation,old_position,new_rotation,new_position)
            return M4.multiply(M4.inverse(M4.from_quaternion_position(old_rotation,old_position)),
                M4.from_quaternion_position(new_rotation,new_position))
        end
        local moves={
            shoulder=move(shoulder_old,S,Q.multiply(swing,shoulder_old),S),
            elbow=move(elbow_old,E,Q.multiply(roll,Q.multiply(carried,elbow_old)),E2),
            hand=move(hand_old,H,turn,T),
        }
        local hand_new=M4.from_quaternion_position(turn,T)
        for _,piece in ipairs(pieces)do
            for _,bone in ipairs(piece.bones)do
                if bone.side==name then
                    local base=U.world_pose(rig,bone.rig)
                    local shape=bone.finger and shape_of(bone)
                    if shape then
                        U.set_local_pose(piece.handle,bone.node,M4.multiply(M4.multiply(shape,hand_new),M4.inverse(base)))
                    else
                        U.set_local_pose(piece.handle,bone.node,M4.multiply(M4.multiply(base,moves[bone.part]),M4.inverse(base)))
                    end
                end
            end
        end
        drawn[name]=true;written=true
        return true,T
    end
    -- The rig's own two-material mesh (see the header), off while the left arm is corrected.
    local function rig_screen(rig,hide)
        local Mesh=sr.Mesh
        if PORT51.kind(Mesh)~='table'or PORT51.kind(U.set_mesh_visibility)~='function'or PORT51.kind(U.num_meshes)~='function'then return end
        if hidden and(not hide or hidden.rig~=rig)then
            if usable(hidden.rig,RIG_NODES)then
                for _,index in ipairs(hidden.meshes)do U.set_mesh_visibility(hidden.rig,index,true)end
            end
            hidden=nil
        end
        if hide and not hidden and rig then
            local meshes={}
            for index=1,U.num_meshes(rig)do
                local mesh=U.mesh(rig,index)
                if Mesh.visibility(mesh)==true and Mesh.num_materials(mesh)==2 then
                    U.set_mesh_visibility(rig,index,false);meshes[#meshes+1]=index
                end
            end
            hidden={rig=rig,meshes=meshes}
        end
    end
    local LEFT={shoulder=SHOULDER,elbow=ELBOW,hand=HAND}
    local function left_arm(rig,now,calm)
        local S,E,H=U.world_position(rig,SHOULDER+1),U.world_position(rig,ELBOW+1),U.world_position(rig,HAND+1)
        -- The grip bone in use is the one the body's left hand has been on (see the header).
        local held=usable(body,body_count)and U.world_position(body,body_hand)or nil
        local grip,off,kept,kept_off
        for _,candidate in ipairs(candidates)do
            local at=U.world_position(candidate.handle,candidate.node)
            local d=math.huge
            if held then
                d=V.length(at-held)
                local before=candidate.at
                if before then d=math.min(d,V.length(V(before[1],before[2],before[3])-held))end
            end
            candidate.at={V.x(at),V.y(at),V.z(at)}
            candidate.d=d
            if not off or d<off then grip,off=candidate,d end
            if current and candidate.handle==current.handle and candidate.node==current.node then kept,kept_off=candidate,d end
        end
        -- Keep the bone in use unless the hand is on another.
        if kept and not(kept_off>PINNED and off<=PINNED)then grip,off=kept,kept_off end
        local memory
        if(not kept or not on)and not(off and off<=PINNED)then
            for _,candidate in ipairs(candidates)do
                local seen=known[candidate.handle]
                if seen and seen.node==candidate.node and seen.count==candidate.count then grip,off,memory=candidate,candidate.d,seen end
            end
        end
        if not grip then current,on=nil,false;self.off,self.distance=nil,nil;release('left');return'no grip bone'end
        if not kept or grip~=kept or memory and not on then
            if memory then on,pin,shapes=true,1,memory.shapes;self.recalled=(self.recalled or 0)+1 else on=false;shapes={}end
        end
        current=grip
        local pinned=off<=PINNED
        if pinned then
            on=true
            local seen=known[grip.handle]
            if not seen or seen.node~=grip.node or seen.shapes~=shapes then known[grip.handle]={node=grip.node,count=grip.count,shapes=shapes}end
        end
        self.off=off~=math.huge and off or nil
        local distance=V.length(U.world_position(grip.handle,grip.node)-H)
        self.distance=distance
        if #pieces==0 then return'no arm pieces on the rig'end
        local step=last and math.max(0,math.min(EASE,now-last))/EASE or 1
        last=now
        pin=on and math.min(1,pin+step)or math.max(0,pin-step)
        local weight=M.weight(distance)*pin*calm
        if weight<=0 then
            release('left');return calm<=0 and'weapon is being handled'or on and'hand away from the grip'or'third-person hand is not on a grip'
        end
        local T=V.lerp(H,U.world_position(grip.handle,grip.node),weight)
        local hand_old=U.world_rotation(rig,HAND+1)
        local turn=Q.lerp(hand_old,U.world_rotation(grip.handle,grip.node),weight)
        local from_body_hand=pinned and M4.inverse(U.world_pose(body,body_hand))
        local posed=pose_arm('left',LEFT,rig,S,E,H,T,turn,hand_old,function(bone)
            if pinned then
                local shape=M4.multiply(U.world_pose(body,bone.finger),from_body_hand)
                if shapes[bone.finger]then shapes[bone.finger]:store(shape)else shapes[bone.finger]=sr.Matrix4x4Box(shape)end
            end
            return shapes[bone.finger]and shapes[bone.finger]:unbox()
        end)
        if not posed then release('left');return'arm is straight'end
        return'active'
    end
    local function right_arm(rig,now,calm,aimed)
        if not(rig_attach and body_right and body_attach and usable(body,body_count))then
            release('right');gun_release();return'no third-person right hand'
        end
        local S,E,H=U.world_position(rig,RIGHT.shoulder+1),U.world_position(rig,RIGHT.elbow+1),U.world_position(rig,RIGHT.hand+1)
        -- The body's right hand as its own weapon bone sees it, carried onto the rig's weapon bone.
        -- Only for a weapon held in one hand (the left arm's pass found no grip for the body's left hand):
        -- on two-handed weapons the same handling made the arms move erratically and leave the weapon
        -- (user report 2026-11-15), and their reloads are the rig's own.
        local one_handed=self.reason=='third-person hand is not on a grip'or self.reason=='no grip bone'
        local held,spinning=in_hand(now,aimed or not one_handed or rig_moving(rig,now))
        local attach=U.world_pose(rig,rig_attach)
        local carried=M4.multiply(held,attach)
        local target=M4.translation(carried)
        local distance=V.length(target-H)
        self.right_distance=distance
        local weight=M.weight(distance)*calm
        if weight<=0 then release('right');gun_release();return calm<=0 and'weapon is being handled'or'hand away from the weapon'end
        local hand_old=U.world_rotation(rig,RIGHT.hand+1)
        local from_body_hand=M4.inverse(U.world_pose(body,body_right))
        local turn=Q.lerp(hand_old,M4.rotation(carried),weight)
        local posed,reached=pose_arm('right',RIGHT,rig,S,E,H,V.lerp(H,target,weight),turn,hand_old,
            function(bone)return M4.multiply(U.world_pose(body,bone.finger),from_body_hand)end)
        if not posed then release('right');gun_release();return'arm is straight'end
        if spinning then
            -- The weapon goes where the hand really ended up (blended, or short of the target), so it cannot
            -- leave the hand: hand = rel * (offset * weapon bone), so offset = inverse(rel) * hand * inverse(bone).
            U.set_local_pose(gun.handle,1,M4.multiply(M4.multiply(M4.inverse(spinning),M4.from_quaternion_position(turn,reached)),M4.inverse(attach)))
            gun_turned=true;self.spun=(self.spun or 0)+1
        end
        return'active'
    end

    -- A one-handed spin: the body's left hand hangs at its side (recorded live: 0.6 m from the right hand, at
    -- hip height, not moving) while the rig keeps its left hand cupped 10 cm from the right one, in front of
    -- the turning weapon. For the length of the spin the left hand goes where the body's is, seen from the
    -- right hand's resting place, as far as the arm reaches; it eases there and back over ASIDE seconds.
    local function left_aside(rig,now)
        local elapsed=aside_time and now-aside_time or 0;aside_time=now
        local free=self.reason=='third-person hand is not on a grip'
        local spinning=free and rest and rest_ref and spin_until and now<spin_until
        if spinning then aside_rest,aside_ref=rest,rest_ref end
        local step=elapsed>0 and elapsed<.25 and elapsed/ASIDE or 0
        if spinning then aside=math.min(1,aside+step)else aside=step>0 and math.max(0,aside-step)or 0 end
        if aside<=0 or not(free and aside_rest and body_ref and rig_attach and usable(body,body_count))then aside=spinning and aside or 0;return end
        local function matrix(e)return M4.from_quaternion_position(Q.from_elements(e[4],e[5],e[6],e[7]),V(e[1],e[2],e[3]))end
        local S,E,H=U.world_position(rig,SHOULDER+1),U.world_position(rig,ELBOW+1),U.world_position(rig,HAND+1)
        local seen=M4.multiply(U.world_pose(body,body_hand),M4.inverse(U.world_pose(body,body_ref)))
        local pose=M4.multiply(M4.multiply(seen,M4.inverse(matrix(aside_ref))),M4.multiply(matrix(aside_rest),U.world_pose(rig,rig_attach)))
        local weight=aside*aside*(3-2*aside)
        local hand_old=U.world_rotation(rig,HAND+1)
        local from_hand=M4.inverse(U.world_pose(body,body_hand))
        if pose_arm('left',LEFT,rig,S,E,H,V.lerp(H,M4.translation(pose),weight),Q.lerp(hand_old,M4.rotation(pose),weight),hand_old,
            function(bone)return M4.multiply(U.world_pose(body,bone.finger),from_hand)end)then
            self.reason='moved aside'
        end
    end
    function self:update(s,active,handles)
        local ok,why=pcall(function()
            if not active or PORT51.kind(s)~='table'or PORT51.kind(handles)~='table'then
                if written then bind();release()end
                if gun_turned then bind()end;gun_release();rel_at,rel_time,ref_at=nil,nil,nil;aside,aside_time=0,nil;rig_at,rig_time,rig_until=nil,nil,nil
                if hidden then bind();rig_screen(nil,false)end
                was_active=false;last=nil;soon={};held_at,held_time,busy_until,steady=nil,nil,nil,1
                self.reason='waiting';self.right='waiting';return
            end
            bind()
            local rig=handles[s.viewmodel]
            if not usable(rig,RIG_NODES)then release();gun_release();rig_screen(nil,false);self.reason='rig unavailable';self.right=self.reason;return end
            local now=clock()
            local lost=false
            for _,candidate in ipairs(candidates)do lost=lost or not usable(candidate.handle,candidate.count)end
            for _,piece in ipairs(pieces)do lost=lost or not usable(piece.handle,piece.count)end
            local missing=#candidates==0 or not complete or right_partial
            local aiming=s.aiming==true or s.shoulder_aim==true
            local turned=was_active and aim~=aiming
            aim=aiming
            if not was_active then began=now end
            if not was_active or turned then confirm=now+CONFIRM end
            local id=tostring(s.weapon or s.request_weapon)..(s.weapon_transition==true and' moving'or'')
            local swapped=was_active and id~=weapon_id
            weapon_id=id
            if swapped then
                soon={};for index,delay in ipairs(SWAP)do soon[index]=now+delay end
                current,on,pin=nil,false,0;gun_release();self.swaps=(self.swaps or 0)+1
            end
            if soon[1]and(now>=soon[1]or now<soon[1]-1)then table.remove(soon,1);swapped=true end
            local again=confirm and(now>=confirm or now<confirm-CONFIRM-.01)
            if again then confirm=nil end
            again=again or turned or swapped or periodic and(now>=periodic or now<periodic-PERIOD-.01)
            if not was_active or seen_handles~=handles or lost or again
                or missing and(began and now>=began and now-began<QUICK or not next_scan or now>=next_scan or now<next_scan-RESCAN)then
                release() -- skips pieces that are gone; the live ones must not keep an offset for a weapon that is
                scan(s,handles);next_scan=now+RESCAN;periodic=now+PERIOD
            end
            was_active=true
            local calm=1
            self.reason=left_arm(rig,now,calm)
            self.right=right_arm(rig,now,calm,s.aiming==true)
            left_aside(rig,now)
            if drawn.left~=(hidden~=nil)or hidden and hidden.rig~=rig then rig_screen(rig,drawn.left)end
            if self.reason=='active'or self.reason=='moved aside'or self.right=='active'then self.frames=self.frames+1 end
        end)
        if not ok then self.reason=tostring(why);self.errors=(self.errors or 0)+1 end
        return ok
    end
    function self:stop()
        pcall(function()if written then bind();release()end end)
        pcall(function()if gun_turned then bind()end;gun_release()end)
        gun,gun_turned,rel_at,rel_time,ref_at,body_ref=nil,false,nil,nil,nil,nil
        aside,aside_time,aside_rest,aside_ref=0,nil,nil,nil;rig_at,rig_time,rig_until=nil,nil,nil
        pcall(function()if hidden then bind();rig_screen(nil,false)end end)
        hidden=nil
        candidates,pieces,seen_handles,next_scan,was_active,written={},{},nil,nil,false,false
        complete,confirm,aim,periodic=false,nil,nil,nil
        held_at,held_time,busy_until,steady=nil,nil,nil,1
        body,body_hand,body_count=nil,nil,nil
        body_right,body_attach,rig_attach=nil,nil,nil
        drawn.left,drawn.right=false,false
        current,on,pin,last,shapes=nil,false,0,nil,{}
        known=setmetatable({},{__mode='k'});began=nil
        self.reason='idle';return true
    end
    function self:is_clean()return written==false and hidden==nil and gun_turned==false end
    function self:result()
        local bones,fingers=0,0
        for _,piece in ipairs(pieces)do bones=bones+#piece.bones;for _,bone in ipairs(piece.bones)do if bone.finger then fingers=fingers+1 end end end
        return{frames=self.frames,scans=self.scans,weapons=#candidates,pieces=#pieces,bones=bones,fingers=fingers,distance=self.distance,off=self.off,
            errors=self.errors or 0,reason=self.reason,right=self.right,rig_screen_hidden=hidden~=nil,steady=steady,handled=self.handled or 0,turning=self.turning or 0,sliding=self.sliding or 0,swaps=self.swaps or 0,recalled=self.recalled or 0,partial=self.partial or 0,spun=self.spun or 0,gun=gun~=nil,arm_root=body_ref,gun_turned=gun_turned,right_distance=self.right_distance}
    end
    return self
end
return M
