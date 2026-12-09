local G=dofile(NATIVE_ADS_TEST_ROOT..'/src/grip_hand.lua')
-- Real vectors, quaternions and rigid poses, composed the way the engine's row matrices are:
-- multiply(local,parent) is "local, then parent".
local vmt={}
local function v(x,y,z)return setmetatable({x=x,y=y,z=z},vmt)end
vmt.__add=function(a,b)return v(a.x+b.x,a.y+b.y,a.z+b.z)end
vmt.__sub=function(a,b)return v(a.x-b.x,a.y-b.y,a.z-b.z)end
vmt.__mul=function(a,n)return v(a.x*n,a.y*n,a.z*n)end
vmt.__unm=function(a)return v(-a.x,-a.y,-a.z)end
local V=setmetatable({length=function(a)return math.sqrt(a.x*a.x+a.y*a.y+a.z*a.z)end,dot=function(a,b)return a.x*b.x+a.y*b.y+a.z*b.z end,
    cross=function(a,b)return v(a.y*b.z-a.z*b.y,a.z*b.x-a.x*b.z,a.x*b.y-a.y*b.x)end},{__call=function(_,x,y,z)return v(x,y,z)end})
V.normalize=function(a)return a*(1/V.length(a))end
V.x,V.y,V.z=function(a)return a.x end,function(a)return a.y end,function(a)return a.z end
local Q={identity=function()return{0,0,0,1}end,to_elements=function(q)return q[1],q[2],q[3],q[4]end,
    from_elements=function(x,y,z,w)return{x,y,z,w}end,inverse=function(q)return{-q[1],-q[2],-q[3],q[4]}end}
Q.axis_angle=function(axis,angle)axis=V.normalize(axis);local s=math.sin(angle/2);return{axis.x*s,axis.y*s,axis.z*s,math.cos(angle/2)}end
Q.multiply=function(a,b)return{a[4]*b[1]+a[1]*b[4]+a[2]*b[3]-a[3]*b[2],a[4]*b[2]-a[1]*b[3]+a[2]*b[4]+a[3]*b[1],
    a[4]*b[3]+a[1]*b[2]-a[2]*b[1]+a[3]*b[4],a[4]*b[4]-a[1]*b[1]-a[2]*b[2]-a[3]*b[3]}end
Q.rotate=function(q,p)local r=Q.multiply(Q.multiply(q,{p.x,p.y,p.z,0}),{-q[1],-q[2],-q[3],q[4]});return v(r[1],r[2],r[3])end
local identity_pose={q=Q.identity(),p=v(0,0,0)}
local M4={from_quaternion_position=function(q,p)return{q=q,p=p}end,translation=function(m)return m.p end,rotation=function(m)return m.q end,identity=function()return identity_pose end,
    multiply=function(a,b)return{q=Q.multiply(b.q,a.q),p=Q.rotate(b.q,a.p)+b.p}end,
    inverse=function(m)local i={-m.q[1],-m.q[2],-m.q[3],m.q[4]};return{q=i,p=Q.rotate(i,-m.p)}end}
local function near(a,b,tolerance)return V.length(a-b)<(tolerance or 1e-6)end

V.lerp=function(a,b,t)return a+(b-a)*t end
Q.lerp=function(a,b,t)if t>=1 then return b end if t<=0 then return a end
    local r={a[1]+(b[1]-a[1])*t,a[2]+(b[2]-a[2])*t,a[3]+(b[3]-a[3])*t,a[4]+(b[4]-a[4])*t}
    local n=math.sqrt(r[1]^2+r[2]^2+r[3]^2+r[4]^2);return{r[1]/n,r[2]/n,r[3]/n,r[4]/n}end
local function close(a,b)return math.abs(a-b)<1e-6 end
-- solve: bone lengths kept, hand reaches the target, elbow stays on its side
local S,E,H=v(0,0,0),v(.3,0,.14),v(.55,0,-.05)
local T=v(.5,.02,-.08)
local E2,reached=G.solve(V,S,E,H,T)
assert(close(V.length(E2-S),V.length(E-S))and close(V.length(T-E2),V.length(H-E)),'Bone lengths changed')
assert(near(reached,T)and V.dot(E2-S,v(0,0,1))>0,'Elbow flipped or target missed')
local E3,capped=G.solve(V,S,E,H,v(2,0,0))
assert(E3 and close(V.length(E3-S),V.length(E-S))and V.length(capped-S)<V.length(E-S)+V.length(H-E),'Out-of-reach target must clamp')
-- the elbow keeps a bend: stretched to 95 % of the arm at most, or as far as the animation already is
local arm_length=V.length(E-S)+V.length(H-E)
assert(close(V.length(capped-S),arm_length*.95)and V.dot(E3-S,v(0,0,1))>.05,'A far target must not straighten the arm')
local long=v(.62,0,0);local _,kept_reach=G.solve(V,S,v(.3,0,.03),long,v(2,0,0))
assert(close(V.length(kept_reach-S),V.length(long-S)),'An animation already past the limit keeps its own extension')
assert(G.solve(V,S,v(.3,0,0),v(.6,0,0),v(.5,0,0))==nil,'Straight arm has no bend side')
assert(G.weight(0)==1 and G.weight(.2)==1 and G.weight(.32)==0 and G.weight(1)==0 and close(G.weight(.26),.5),'Blend by distance wrong')

-- manager: fake game memory for names, links and parents
local function u32(n)return string.char(n%256,math.floor(n/256)%256,math.floor(n/65536)%256,math.floor(n/16777216)%256)end
local memory={}
local function unit(address,hashes,links,parent)
    local names,link={},{}
    for i=1,#hashes do names[i]=u32(hashes[i]);link[i]=u32(links and links[i]or 0)end
    memory[address+0x70]=u32(#hashes);memory[address+0xA0]=address+0x1000;memory[address+0x98]=address+0x2000
    memory[address+0x1000]=table.concat(names);memory[address+0x2000]=table.concat(link)
    memory[address+0x1D0]=u32(parent or 0)..u32(0)
end
local function child_of(parent)return 1+parent*65536 end
local function on_rig(bone)return 2+bone*65536 end
local RIG,ARM,HELD,CARRIED,OTHER=0x100000,0x300000,0x400000,0x500000,0x600000
-- rig: 63 bones; the left arm is 10 (shoulder) > 11 (twist), 12 (elbow) > 13 (hand) > 14 (finger); 30 is the right shoulder
local rig_names,rig_links={},{}
for i=1,63 do rig_names[i]=i;rig_links[i]=0 end
rig_names[13+1]=0x5C0C68D3
rig_names[8+1]=0x4FDD3337;rig_links[32+1]=child_of(30);rig_links[34+1]=child_of(32);rig_links[35+1]=child_of(34)
rig_links[11+1]=child_of(10);rig_links[12+1]=child_of(10);rig_links[13+1]=child_of(12);rig_links[14+1]=child_of(13)
unit(RIG,rig_names,rig_links)
-- arm piece: bones linked to rig 10, 11, 12, 13, 14, the right shoulder 30, plus a collar bone the sleeve module owns
unit(ARM,{1,2,3,4,5,6,0xC4787B4E},{on_rig(10),on_rig(11),on_rig(12),on_rig(13),on_rig(14),on_rig(30),on_rig(10)},RIG)
unit(HELD,{1,0x67C94E4B},{0,0},RIG);unit(CARRIED,{1,2,0x67C94E4B});unit(OTHER,{5,6})
local BODY=0x200000
-- body: its left hand, and the finger that carries the same name as rig bone 14
unit(BODY,{7,0x5C0C68D3,15})
local addresses={[10]=RIG,[20]=BODY,[30]=ARM,[40]=HELD,[50]=CARRIED,[60]=OTHER}
local reads=0
local backend={_alignment_context=function(_,s)reads=reads+1;return{object=assert(addresses[s.viewmodel])}end,
    _u32=function(_,at)local a,b,c,d=memory[at]:byte(1,4);return a+b*256+c*65536+d*16777216 end,
    _ptr=function(_,at)return memory[at]end,_read=function(_,at,size)return memory[at]:sub(1,size)end}
local rig={name='rig',count=63,meshes={{visible=true,materials=2},{visible=true,materials=1},{visible=false,materials=2}}};local arm={name='arm',count=7};local held={name='held',count=2};local carried={name='carried',count=3};local other={name='other',count=2}
local turned=Q.axis_angle(v(0,1,0),.6)
local world={
    rig={[11]={q=Q.axis_angle(v(1,0,0),.3),p=S},[12]={q=Q.axis_angle(v(1,0,0),.3),p=v(.15,0,.02)},[13]={q=Q.axis_angle(v(0,0,1),.2),p=E},
        [14]={q=Q.axis_angle(v(0,1,0),-.4),p=H},[15]={q=Q.identity(),p=H+v(.08,0,0)},[31]={q=Q.identity(),p=v(0,-.3,0)}},
    held={[2]={q=turned,p=v(.56,.02,-.07)}},carried={[3]={q=Q.identity(),p=v(0,0,-1)}},
    body={[2]={q=Q.axis_angle(v(0,0,1),1.1),p=v(.56,.02,-.07)},[3]={q=Q.axis_angle(v(1,0,0),.5),p=v(.58,.07,-.04)}},
}
local poses={}
local function pose_of(h,node)
    if h.linked and h.linked[node]then return M4.multiply(poses[h.name..node]or identity_pose,pose_of(rig,h.linked[node]))end
    return world[h.name]and world[h.name][node]or identity_pose
end
arm.linked={[1]=11,[2]=12,[3]=13,[4]=14,[5]=15,[6]=31,[7]=11}
local writes=0
local sr={Unit={alive=function(h)return h.dead~=true end,num_scene_graph_items=function(h)return h.count end,
        world_pose=pose_of,world_position=function(h,n)return pose_of(h,n).p end,world_rotation=function(h,n)return pose_of(h,n).q end,
        num_meshes=function(h)return h.meshes and #h.meshes or 0 end,mesh=function(h,i)return h.meshes[i]end,
        set_mesh_visibility=function(h,i,on)h.meshes[i].visible=on end,
        set_local_pose=function(h,n,pose)assert(h~=rig,'The rig itself must never be written');writes=writes+1;poses[h.name..n]=pose end},
    Vector3=V,Quaternion=Q,Matrix4x4=M4,Mesh={visibility=function(m)return m.visible end,num_materials=function(m)return m.materials end},
    Matrix4x4Box=function(m)return{m=m,unbox=function(self)return self.m end,store=function(self,n)self.m=n end}end}
local body={name='body',count=3}
local handles={[10]=rig,[20]=body,[30]=arm,[40]=held,[50]=carried,[60]=other}
local s={body=20,viewmodel=10,avatar_owner=1,avatar_index=0}
local now=0
local g=G.new(backend,sr,{clock=function()return now end})
-- the game has not hung the hand on the rig yet: looked up again a few times a second until it has
do
    local full=memory[ARM+0x2000]
    memory[ARM+0x2000]=u32(0)..u32(0)..u32(on_rig(12))..u32(0)..u32(0)..u32(0)..u32(0)
    local early=G.new(backend,sr,{clock=function()return now end})
    assert(early:update(s,true,handles)and early:result().bones==1 and early:result().scans==1)
    -- every update for the first moments after the view began, then a few times a second
    now=now+.01;assert(early:update(s,true,handles)and early:result().scans==2,'Lookup every update right after the view began')
    now=now+.7;assert(early:update(s,true,handles));local base=early:result().scans
    now=now+.01;assert(early:update(s,true,handles)and early:result().scans==base,'Lookup must wait between tries')
    memory[ARM+0x2000]=full;now=now+.3
    assert(early:update(s,true,handles)and early:result().scans==base+1 and early:result().bones==6,'Incomplete pieces must be looked up again')
    early:stop();early=G.new(backend,sr,{clock=function()return now end})
    memory[ARM+0x2000]=u32(0)..u32(0)..u32(on_rig(12))..u32(0)..u32(0)..u32(0)..u32(0)
    assert(early:update(s,true,handles)and early:result().scans==1);now=now+.7;assert(early:update(s,true,handles)and early:result().scans==2)
    memory[ARM+0x2000]=full;now=now+.3
    assert(early:update(s,true,handles)and early:result().scans==3 and early:result().bones==6)
    early:stop();now=now-.3;early=G.new(backend,sr,{clock=function()return now end})
    memory[ARM+0x2000]=u32(0)..u32(0)..u32(on_rig(12))..u32(0)..u32(0)..u32(0)..u32(0)
    assert(early:update(s,true,handles)and early:result().scans==1)
    memory[ARM+0x2000]=full;now=now+.3
    assert(early:update(s,true,handles)and early:result().scans==2 and early:result().bones==6)
    -- one confirmation after the view began, then no more
    now=now+.35;assert(early:update(s,true,handles)and early:result().scans==3)
    -- once a second while the view lasts, and when aiming starts or stops (with one confirmation)
    assert(early:update(s,true,handles)and early:result().scans==3,'No lookup within the same moment')
    now=now+1.1;assert(early:update(s,true,handles)and early:result().scans==4,'Lookup once a second')
    s.aiming=true;assert(early:update(s,true,handles)and early:result().scans==5,'Lookup when aiming starts')
    assert(early:update(s,true,handles)and early:result().scans==5)
    now=now+.6;assert(early:update(s,true,handles)and early:result().scans==6,'Confirmation after the aim change')
    s.aiming=nil;s.shoulder_aim=true;assert(early:update(s,true,handles)and early:result().scans==6,'Still aiming: no lookup')
    s.shoulder_aim=nil;assert(early:update(s,true,handles)and early:result().scans==7,'Lookup when aiming stops')
    assert(early:stop());for key in pairs(poses)do poses[key]=nil end;now=0;writes,reads=0,0
end
assert(g:update(s,false,handles)and writes==0 and reads==0,'Inactive view must not look or write')
assert(g:update(s,true,handles),g:result().reason)
-- the rig's own two-material mesh (its wrist screen) goes off with the left arm's correction, nothing else
assert(rig.meshes[1].visible==false and rig.meshes[2].visible==true and rig.meshes[3].visible==false and g:result().rig_screen_hidden,'Rig screen mesh')
local r=g:result();assert(r.reason=='active'and r.weapons==2 and r.pieces==1 and r.bones==6 and r.fingers==1,r.reason..' '..r.bones)
-- the drawn hand lands on the held weapon's grip bone with its rotation; the finger rides along rigidly
local grip=world.held[2]
assert(near(pose_of(arm,4).p,grip.p)and near(Q.rotate(pose_of(arm,4).q,v(1,0,0)),Q.rotate(turned,v(1,0,0))),'Hand must land on the grip bone')
-- the finger is shaped as on the body: where it sits relative to the body's hand, carried onto the grip
local body_hand,body_finger=world.body[2],world.body[3]
local unturn={-body_hand.q[1],-body_hand.q[2],-body_hand.q[3],body_hand.q[4]}
assert(near(pose_of(arm,5).p,grip.p+Q.rotate(turned,Q.rotate(unturn,body_finger.p-body_hand.p))),'Finger must take the body hand shape')
-- two grip bones: the one the body's hand is on is used, not the one nearer the rig's animated hand
world.carried[3]={q=Q.identity(),p=H+v(.01,0,0)};assert(g:update(s,true,handles)and near(pose_of(arm,4).p,grip.p),'Wrong grip bone')
world.carried[3]={q=Q.identity(),p=v(0,0,-1)}
-- the body's hand leaves the grip bone while the rig's hand stays at the weapon: the hold stands, with
-- the finger shape the body had while it was on the bone
local on_grip=body_hand.p
local shaped=pose_of(arm,5).p
body_hand.p=grip.p+v(0,.5,0);world.body[3]={q=Q.identity(),p=v(9,9,9)};now=now+1
assert(g:update(s,true,handles)and g:result().reason=='active'and near(pose_of(arm,4).p,grip.p),'Hold dropped when the body let go')
assert(near(pose_of(arm,5).p,shaped),'Finger must keep the last gripping shape')
-- ... also without a body
body.dead=true;assert(g:update(s,true,handles)and near(pose_of(arm,4).p,grip.p)and near(pose_of(arm,5).p,shaped));body.dead=nil
world.body[3]=body_finger;body_hand.p=on_grip;assert(g:update(s,true,handles))
-- walking: the body's hand is where the grip bone was a frame ago, 30 cm back; that is still on the grip
local ahead=v(grip.p.x+.3,grip.p.y,grip.p.z)
world.held[2]={q=turned,p=ahead};world.rig[14].p=H+v(.3,0,0);world.rig[11].p=S+v(.3,0,0);world.rig[13].p=E+v(.3,0,0)
now=now+1;assert(g:update(s,true,handles)and g:result().off<1e-6 and near(pose_of(arm,4).p,ahead),'Trailing hand read as letting go')
world.held[2]=grip;world.rig[14].p=H;world.rig[11].p=S;world.rig[13].p=E;assert(g:update(s,true,handles))
-- a weapon the game never pins the body's hand to: the first-person animation is left alone
do
    local kept=poses;poses={}
    local other_view=G.new(backend,sr,{clock=function()return now end})
    body_hand.p=grip.p+v(0,.5,0)
    assert(other_view:update(s,true,handles)and other_view:result().reason=='third-person hand is not on a grip'and next(poses)==nil,'Unpinned weapon was corrected')
    -- once the body's hand arrives the hold eases in
    body_hand.p=on_grip;now=now+.075;assert(other_view:update(s,true,handles)and other_view:result().reason=='active')
    assert(close(V.length(pose_of(arm,4).p-H),V.length(grip.p-H)*.5),'A newly found bone eases in: half way after half the ease time')
    assert(other_view:stop());poses=kept
end
assert(g:update(s,true,handles)and near(pose_of(arm,4).p,grip.p))
-- the forearm rolls with the hand: what the hand turned beyond the forearm has no part around the forearm
do
    local forearm_turn=Q.multiply(pose_of(arm,3).q,Q.inverse(world.rig[13].q))
    local hand_turn=Q.multiply(pose_of(arm,4).q,Q.inverse(world.rig[14].q))
    local beyond=Q.multiply(hand_turn,Q.inverse(forearm_turn))
    local along=V.normalize(pose_of(arm,4).p-pose_of(arm,3).p)
    assert(math.abs(beyond[1]*along.x+beyond[2]*along.y+beyond[3]*along.z)<1e-6,'The wrist still carries a roll around the forearm')
end
-- upper arm and forearm keep their lengths; the shoulder joint does not move
assert(near(pose_of(arm,1).p,S)and close(V.length(pose_of(arm,3).p-S),V.length(E-S))and close(V.length(grip.p-pose_of(arm,3).p),V.length(H-E)),'Arm lengths changed')
-- the right arm and the sleeve module's bones are left alone
assert(poses.arm6==nil and poses.arm7==nil,'Only left arm bones may be offset')
-- steady frames do not look anything up again
local before=reads;assert(g:update(s,true,handles)and reads==before,'Steady frame looked something up')
-- hand far from every grip: the animation owns the arm again and the offsets are cleared once
world.held[2]={q=turned,p=v(.9,0,0)};body_hand.p=v(.9,0,0);now=now+1;assert(g:update(s,true,handles)and g:result().reason=='hand away from the grip')
for node=1,5 do assert(poses['arm'..node]==identity_pose,'Offsets must be cleared')end
assert(rig.meshes[1].visible==true and rig.meshes[3].visible==false and not g:result().rig_screen_hidden,'Rig screen mesh must come back, and only that one')
local count=writes;assert(g:update(s,true,handles)and writes==count,'Cleared once, not every frame')
-- back on the grip, then the arm view ends: cleared again
world.held[2]=grip;body_hand.p=on_grip;now=now+1;assert(g:update(s,true,handles)and near(pose_of(arm,4).p,grip.p))
assert(g:update(s,false,handles)and poses.arm4==identity_pose and g:is_clean()and rig.meshes[1].visible==true)
-- the view comes back while the body's hand is elsewhere: the bone and finger shape are remembered, at once
body_hand.p=grip.p+v(0,.5,0);world.body[3]={q=Q.identity(),p=v(9,9,9)}
assert(g:update(s,true,handles)and g:result().reason=='active'and near(pose_of(arm,4).p,grip.p)and near(pose_of(arm,5).p,shaped),'Grip forgotten across the view gap')
world.body[3]=body_finger;body_hand.p=on_grip;assert(g:update(s,false,handles))
-- a dead weapon is dropped
assert(g:update(s,true,handles)and g:result().weapons==2);held.dead=true;now=now+1
assert(g:update(s,true,handles)and g:result().weapons==1 and g:result().reason=='third-person hand is not on a grip'and poses.arm4==identity_pose)
-- the weapon comes back (a swap) while the body's hand has not reached it yet: its known grip is used at once
held.dead=nil;body_hand.p=grip.p+v(0,.5,0);now=now+1
assert(g:update(s,true,handles)and g:result().reason=='active'and g:result().recalled>=1 and near(pose_of(arm,4).p,grip.p),'Known grip must be used at once: '..g:result().reason)
body_hand.p=on_grip;held.dead=true;now=now+1;assert(g:update(s,true,handles))
-- right arm: the body's right hand as its weapon bone sees it, carried onto the rig's weapon bone
do
    held.dead=nil
    unit(BODY,{7,0x5C0C68D3,15,0x248004F5,0x4FDD3337,36});body.count=6
    local ARM_R=0x700000;unit(ARM_R,{1,2,3,4},{on_rig(30),on_rig(32),on_rig(34),on_rig(35)},RIG);addresses[70]=ARM_R
    local arm_r={name='armr',count=4,linked={[1]=31,[2]=33,[3]=35,[4]=36}}
    local both={};for ref,handle in pairs(handles)do both[ref]=handle end;both[70]=arm_r
    local Sr,Er,Hr=v(0,-.4,0),v(.3,-.4,.14),v(.55,-.4,-.05)
    world.rig[31]={q=Q.axis_angle(v(1,0,0),.2),p=Sr};world.rig[33]={q=Q.axis_angle(v(0,0,1),.3),p=Er}
    world.rig[35]={q=Q.axis_angle(v(0,1,0),.5),p=Hr};world.rig[36]={q=Q.identity(),p=Hr+v(.07,0,0)}
    world.rig[9]={q=Q.axis_angle(v(0,0,1),.1),p=v(.6,-.38,-.03)}
    local wanted={q=turned,p=Hr+v(.012,.008,0)}
    world.body[5]={q=Q.axis_angle(v(0,1,0),.7),p=v(5,5,5)}
    world.body[4]=M4.multiply(M4.multiply(wanted,M4.inverse(world.rig[9])),world.body[5])
    local curl={q=Q.axis_angle(v(1,0,0),.4),p=v(.03,.02,.01)}
    world.body[6]=M4.multiply(curl,world.body[4])
    assert(g:update(s,true,both),g:result().reason)
    local r=g:result();assert(r.right=='active'and close(r.right_distance,V.length(wanted.p-Hr)),tostring(r.right))
    assert(near(pose_of(arm_r,3).p,wanted.p)and near(Q.rotate(pose_of(arm_r,3).q,v(1,0,0)),Q.rotate(turned,v(1,0,0))),'Right hand must sit as the body holds the weapon')
    assert(near(pose_of(arm_r,4).p,M4.multiply(curl,wanted).p),'Right finger must take the body hand shape')
    assert(near(pose_of(arm_r,1).p,Sr)and close(V.length(pose_of(arm_r,2).p-Sr),V.length(Er-Sr)),'Right arm lengths changed')
    -- the left arm's bones are not touched by the right arm's pass and the other way round
    assert(poses.arm6~=nil,'The shared piece bone on the right shoulder follows the right arm')
    -- the body's right hand elsewhere: the right arm is left to the animation, the left arm unaffected
    local kept=world.body[4];world.body[4]={q=Q.identity(),p=v(9,9,9)}
    assert(g:update(s,true,both)and g:result().right=='hand away from the weapon')
    for node=1,4 do assert(poses['armr'..node]==identity_pose,'Right offsets must be cleared')end
    world.body[4]=kept;assert(g:update(s,true,both)and g:result().right=='active')
    -- the rig's own weapon bone turning in the rig's hand does not switch the corrections off
    local rest=world.rig[9]
    for frame=1,8 do
        now=now+.05;world.rig[9]={q=Q.axis_angle(v(0,1,0),frame*.6),p=rest.p};assert(g:update(s,true,both))
        assert(g:result().right~='weapon is being handled'and g:result().reason~='weapon is being handled')
    end
    world.rig[9]=rest;now=now+.05;assert(g:update(s,true,both))
    assert(g:result().right=='active'and g:result().reason=='active'and near(pose_of(arm_r,3).p,wanted.p),'Corrections must stay')
    -- the body spins its weapon in its hand, the rig does not: the hand holds still, the weapon on the rig turns
    do
        local GUN=0x800000;unit(GUN,{1,2},{on_rig(8),child_of(0)},RIG);addresses[71]=GUN
        local gun={name='gun',count=2}
        local armed={};for ref,handle in pairs(both)do armed[ref]=handle end;armed[71]=gun
        now=now+1;assert(g:update(s,true,armed)and g:result().gun==true and g:result().gun_turned==false,'Weapon unit on the rig not found')
        now=now+.05;assert(g:update(s,true,armed))
        local body_gun=world.body[5]
        -- held in both hands: the weapon is never offset, the hand follows the weapon bone as before
        for frame=1,4 do
            now=now+.05;world.body[5]=M4.multiply({q=Q.axis_angle(v(0,0,1),frame*.9),p=v(0,0,0)},body_gun);assert(g:update(s,true,armed))
        end
        assert(g:result().reason=='active'and g:result().gun_turned==false and poses.gun1==nil,'Two-handed weapons must be left alone')
        world.body[5]=body_gun
        -- held in one hand from here on
        held.dead=true;now=now+1;assert(g:update(s,true,armed)and g:result().reason=='third-person hand is not on a grip',g:result().reason)
        now=now+.05;assert(g:update(s,true,armed))
        for frame=1,6 do
            now=now+.05;world.body[5]=M4.multiply({q=Q.axis_angle(v(0,0,1),frame*.9),p=v(0,0,0)},body_gun)
            assert(g:update(s,true,armed)and g:result().right=='active',g:result().right)
            if frame>1 then
                assert(near(pose_of(arm_r,3).p,wanted.p,1e-5),'The hand must hold still while the body spins the weapon')
                local rel=M4.multiply(world.body[4],M4.inverse(world.body[5]))
                assert(near(M4.multiply(M4.multiply(rel,poses.gun1),world.rig[9]).p,wanted.p,1e-5),'The weapon must take the turn')
            end
        end
        assert(g:result().gun_turned==true and not g:is_clean())
        world.body[5]=body_gun
        for frame=1,14 do now=now+.05;assert(g:update(s,true,armed))end
        assert(poses.gun1==identity_pose and g:result().gun_turned==false and near(pose_of(arm_r,3).p,wanted.p),'Weapon offset must be cleared once it rests')
        -- the body's hand also moves during the spin, as the bone its arm hangs on sees it: the hand follows that
        do
            unit(BODY,{7,0x5C0C68D3,15,0x248004F5,0x4FDD3337,36,31});body.count=7
            world.body[7]={q=Q.axis_angle(v(0,1,0),.3),p=v(4,5,5)}
            local moving={};for ref,handle in pairs(armed)do moving[ref]=handle end
            now=now+.05;assert(g:update(s,true,moving)and near(pose_of(arm_r,3).p,wanted.p))
            local hand_rest,finger_rest=world.body[4],world.body[6]
            local shift={q=Q.axis_angle(v(0,0,1),.25),p=v(.02,.03,-.01)}
            for frame=1,4 do
                now=now+.05
                world.body[4]=frame>1 and M4.multiply(shift,hand_rest)or hand_rest
                world.body[6]=M4.multiply(curl,world.body[4])
                world.body[5]=M4.multiply({q=Q.axis_angle(v(0,0,1),frame*.9),p=v(0,0,0)},body_gun)
                assert(g:update(s,true,moving)and g:result().right=='active',g:result().right)
            end
            local expected=M4.multiply(shift,wanted)
            assert(near(pose_of(arm_r,3).p,expected.p,1e-5),'The hand must move as the body hand moves on its arm')
            local rel=M4.multiply(world.body[4],M4.inverse(world.body[5]))
            assert(near(M4.multiply(M4.multiply(rel,poses.gun1),world.rig[9]).p,expected.p,1e-5),'The weapon must stay in the moved hand')
            -- a pause between two turns, the hand still out of place: nothing eases back
            for frame=1,12 do now=now+.05;assert(g:update(s,true,moving))end
            assert(g:result().gun_turned==true and near(pose_of(arm_r,3).p,expected.p,1e-5),'The hand must not reset in a pause between spins')
            world.body[4],world.body[6],world.body[5]=hand_rest,finger_rest,body_gun
            for frame=1,14 do now=now+.05;assert(g:update(s,true,moving))end
            assert(poses.gun1==identity_pose and near(pose_of(arm_r,3).p,wanted.p),'Hand and weapon must come back to rest')
            -- a one-handed hold: the left hand leaves for the length of the spin and comes back
            now=now+1;assert(g:update(s,true,moving)and g:result().reason=='third-person hand is not on a grip'and poses.arm4==identity_pose,g:result().reason)
            world.body[2]={q=Q.identity(),p=world.body[4].p+v(-.2,-.2,-.56)}
            for frame=1,8 do
                now=now+.05;world.body[5]=M4.multiply({q=Q.axis_angle(v(0,0,1),frame*.9),p=v(0,0,0)},body_gun)
                assert(g:update(s,true,moving))
            end
            assert(g:result().reason=='moved aside'and poses.arm4~=identity_pose and V.length(pose_of(arm,4).p-world.rig[14].p)>.05,'Left hand must leave during a one-handed spin: '..g:result().reason)
            world.body[5]=body_gun
            for frame=1,20 do now=now+.05;assert(g:update(s,true,moving))end
            assert(g:result().reason=='third-person hand is not on a grip'and poses.arm4==identity_pose,'Left hand must come back: '..g:result().reason)
            armed=moving
        end
        -- the rig plays an animation of its own at the same time (a reload): the weapon is left to it
        do
            local rig_gun=world.rig[9]
            for frame=1,5 do
                now=now+.05
                world.rig[9]={q=Q.multiply(Q.axis_angle(v(1,0,0),frame*.2),rig_gun.q),p=rig_gun.p}
                world.body[5]=M4.multiply({q=Q.axis_angle(v(0,0,1),frame*.9),p=v(0,0,0)},body_gun)
                assert(g:update(s,true,armed))
            end
            assert(g:result().gun_turned==false and poses.gun1==identity_pose,'A weapon the rig is animating must not be offset')
            world.rig[9],world.body[5]=rig_gun,body_gun
            for frame=1,16 do now=now+.05;assert(g:update(s,true,armed))end
        end
        -- the view ends in the middle of a spin: the offset is cleared
        for frame=1,3 do now=now+.05;world.body[5]=M4.multiply({q=Q.axis_angle(v(0,0,1),frame*.9),p=v(0,0,0)},body_gun);assert(g:update(s,true,armed))end
        assert(g:result().gun_turned==true)
        assert(g:update(s,false,armed)and poses.gun1==identity_pose and g:is_clean())
        world.body[5]=body_gun
    end
    -- another weapon in hand: looked up at once and three more times within half a second, not at the next second
    do
        now=now+.3;assert(g:update(s,true,both));local scans=g:result().scans
        now=now+.01;assert(g:update(s,true,both)and g:result().scans==scans,'No lookup without a reason')
        local old=s.weapon;s.weapon=(old or 0)+1
        now=now+.01;assert(g:update(s,true,both)and g:result().scans==scans+1 and g:result().swaps==1,'Weapon change must look up at once')
        now=now+.11;assert(g:update(s,true,both)and g:result().scans==scans+2)
        now=now+.15;assert(g:update(s,true,both)and g:result().scans==scans+3)
        now=now+.25;assert(g:update(s,true,both)and g:result().scans==scans+4)
        now=now+.05;assert(g:update(s,true,both)and g:result().scans==scans+4)
        s.weapon=old;now=now+1;assert(g:update(s,true,both));now=now+1;assert(g:update(s,true,both))
        -- the transition flag starting and ending counts as well
        scans=g:result().scans;s.weapon_transition=true
        now=now+.01;assert(g:update(s,true,both)and g:result().scans==scans+1)
        s.weapon_transition=false
        now=now+.01;assert(g:update(s,true,both)and g:result().scans==scans+2)
        s.weapon_transition=nil
    end
    assert(g:update(s,false,both)and poses.armr3==identity_pose and g:is_clean())
end
print('Grip hand: reach solve, clamp, blend, grip bone chosen by the body hand, offsets on the linked arm pieces only, right arm from the body weapon bone, body-only weapon spin, release, lookup triggers and dead weapons passed')
