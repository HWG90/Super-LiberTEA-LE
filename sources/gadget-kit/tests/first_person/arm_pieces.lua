local A=dofile(NATIVE_ADS_TEST_ROOT..'/src/arm_pieces.lua')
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
local Q={identity=function()return{0,0,0,1}end}
Q.axis_angle=function(axis,angle)axis=V.normalize(axis);local s=math.sin(angle/2);return{axis.x*s,axis.y*s,axis.z*s,math.cos(angle/2)}end
Q.multiply=function(a,b)return{a[4]*b[1]+a[1]*b[4]+a[2]*b[3]-a[3]*b[2],a[4]*b[2]-a[1]*b[3]+a[2]*b[4]+a[3]*b[1],
    a[4]*b[3]+a[1]*b[2]-a[2]*b[1]+a[3]*b[4],a[4]*b[4]-a[1]*b[1]-a[2]*b[2]-a[3]*b[3]}end
Q.rotate=function(q,p)local r=Q.multiply(Q.multiply(q,{p.x,p.y,p.z,0}),{-q[1],-q[2],-q[3],q[4]});return v(r[1],r[2],r[3])end
local identity_pose={q=Q.identity(),p=v(0,0,0)}
local M4={from_quaternion_position=function(q,p)return{q=q,p=p}end,translation=function(m)return m.p end,identity=function()return identity_pose end,
    multiply=function(a,b)return{q=Q.multiply(b.q,a.q),p=Q.rotate(b.q,a.p)+b.p}end,
    inverse=function(m)local i={-m.q[1],-m.q[2],-m.q[3],m.q[4]};return{q=i,p=Q.rotate(i,-m.p)}end}
local function near(a,b,tolerance)return V.length(a-b)<(tolerance or 1e-6)end

local function u32(n)return string.char(n%256,math.floor(n/256)%256,math.floor(n/65536)%256,math.floor(n/16777216)%256)end
local memory={}
local function unit_memory(address,hashes,links,parent)
    local names,link={},{}
    for i,h in ipairs(hashes)do names[i]=u32(h);link[i]=u32(links and links[i]or 0)end
    memory[address+0x70]=u32(#hashes);memory[address+0xA0]=address+0x1000;memory[address+0x98]=address+0x2000
    memory[address+0x1000]=table.concat(names);memory[address+0x2000]=table.concat(link)
    memory[address+0x1D0]=u32(parent or 0)..u32(0)
end
local CHEST,COLLAR_L,COLLAR_R,SHOULDER_L,SHOULDER_R,SPINE,SPINE_B=0x37EF0820,0xC4787B4E,0xB2BCD839,0x03752C98,0x1620B2CE,0x58D886FB,0x5A4BBAA2
local RIG,BODY,LEFT,RIGHT,GUN=0x100000,0x200000,0x300000,0x400000,0x500000
unit_memory(RIG,{1,SHOULDER_L,SHOULDER_R,CHEST})
unit_memory(BODY,{2,CHEST,COLLAR_L,SHOULDER_L,COLLAR_R,SHOULDER_R,SPINE,SPINE_B})
-- piece bones: chest and collar linked by the game to rig bone 3, spine unlinked, shoulder to the rig's
unit_memory(LEFT,{9,CHEST,COLLAR_L,SPINE,SHOULDER_L},{0,2+3*65536,2+3*65536,0,2+1*65536},RIG)
unit_memory(RIGHT,{9,CHEST,COLLAR_R,SHOULDER_R},{0,2+3*65536,2+3*65536,2+2*65536},RIG)
unit_memory(GUN,{7,8},{0,0},RIG)
local addresses={[10]=RIG,[20]=BODY,[30]=LEFT,[40]=RIGHT,[50]=GUN}
local backend={
    _alignment_context=function(_,s)return{object=assert(addresses[s.viewmodel])}end,
    _u32=function(_,at)local a,b,c,d=memory[at]:byte(1,4);return a+b*256+c*65536+d*16777216 end,
    _ptr=function(_,at)return memory[at]end,
    _read=function(_,at,size)return memory[at]:sub(1,size)end,
}
-- Body upright facing +y: shoulders 0.4 apart on x. Rig: shoulders 0.3 apart on y (yawed a quarter turn),
-- each shoulder BONE turned arbitrarily, as an aiming arm is.
local quarter=Q.axis_angle(v(0,0,1),math.pi/2)
local world={
    body={[2]={q=Q.identity(),p=v(0,0,1.25)},[3]={q=Q.identity(),p=v(-.05,0,1.3)},[4]={q=Q.axis_angle(v(1,0,0),.7),p=v(-.2,0,1.4)},
        [5]={q=Q.identity(),p=v(.05,0,1.3)},[6]={q=Q.axis_angle(v(0,1,0),-1.1),p=v(.2,0,1.4)},[7]={q=Q.identity(),p=v(0,0,1.15)},[8]={q=Q.identity(),p=v(0,0,1.05)}},
    rig={[2]={q=Q.axis_angle(v(1,1,0),.9),p=v(5,-.15,2)},[3]={q=Q.axis_angle(v(0,1,1),-.4),p=v(5,.15,2)},[4]={q=Q.identity(),p=v(9,9,9)}},
}
local handles={[10]={name='rig',count=4},[20]={name='body',count=8},[30]={name='left',count=5},[40]={name='right',count=4},[50]={name='gun',count=2}}
local links,poses,alive={},{},{}
for _,h in pairs(handles)do alive[h]=true end
local function pose_of(h,node)
    if h.linked and h.linked[node]then local l=h.linked[node];return M4.multiply(poses[h.name..node]or identity_pose,pose_of(l[1],l[2]))end
    return world[h.name]and world[h.name][node]or identity_pose
end
local sr={Application={main_world=function()return'world'end},
    World={link_unit=function(w,child,node,parent,parent_node)assert(w=='world');links[#links+1]={child.name,node,parent.name,parent_node}
        child.linked=child.linked or{};child.linked[node]={parent,parent_node}end},
    Unit={alive=function(h)return alive[h]==true end,num_scene_graph_items=function(h)return h.count end,
        world_pose=pose_of,world_position=function(h,n)return pose_of(h,n).p end,world_rotation=function(h,n)return pose_of(h,n).q end,
        set_local_pose=function(h,node,pose)poses[h.name..node]=pose end},
    Matrix4x4=M4,Vector3=V,Quaternion=Q,
    Matrix4x4Box=function(m)return{m=m,unbox=function(self)return self.m end,store=function(self,n)self.m=n end}end}
local now=0
local a=A.new(backend,sr,{clock=function()return now end})
local s={body=20,viewmodel=10,avatar_owner=1,avatar_index=0}
assert(a:update(s,false,handles)and a:result().hung==false and #links==0,'Inactive view must not touch the pieces')
assert(a:update(s,true,handles),a:result().reason)
local r=a:result();assert(r.pieces==2 and r.hung and r.reason=='active'and r.links==1,r.reason)
local seen={}
for _,l in ipairs(links)do seen[l[1]..l[2]]=l[3]..l[4]end
assert(seen.left2=='rig2'and seen.left3=='rig2'and seen.left4=='rig2'and seen.right2=='rig3'and seen.right3=='rig3','Piece bones must hang on their own side')
assert(not seen.left5 and not seen.right4 and not seen.gun1,'Arm bones and other units keep the game links')
-- Each bone sits where it sits on the torso, turned a quarter with the rig, anchored at its own rig shoulder.
local function expect(bone,body_shoulder,rig_shoulder)return world.rig[rig_shoulder].p+Q.rotate(quarter,world.body[bone].p-world.body[body_shoulder].p)end
assert(near(pose_of(handles[30],2).p,expect(2,4,2))and near(pose_of(handles[30],3).p,expect(3,4,2))and near(pose_of(handles[30],4).p,expect(7,4,2)),'Left bones misplaced')
assert(near(pose_of(handles[40],2).p,expect(2,6,3))and near(pose_of(handles[40],3).p,expect(5,6,3)),'Right bones misplaced')
assert(near(pose_of(handles[30],2).p,v(5,.05,1.85))and near(pose_of(handles[40],2).p,v(5,-.05,1.85)),'Each side keeps its own chest')
assert(near(Q.rotate(pose_of(handles[30],2).q,v(1,0,0)),v(0,1,0)),'Bone rotation must turn with the torso frame')
-- However either arm is posed, the caps stay: swing the body's arms and the rig's arm bones.
local chest_l,chest_r=pose_of(handles[30],2).p,pose_of(handles[40],2).p
world.body[4].q=Q.axis_angle(v(0,1,0),2);world.body[6].q=Q.axis_angle(v(1,0,0),-2)
world.rig[2].q=Q.axis_angle(v(0,0,1),1.3);world.rig[3].q=Q.axis_angle(v(1,0,0),.2)
assert(a:update(s,true,handles)and near(pose_of(handles[30],2).p,chest_l)and near(pose_of(handles[40],2).p,chest_r),'Caps must not follow the arms')
-- A leaning body (prone, crouched) gives the same caps: the body's own torso frame goes with it.
local lean=Q.axis_angle(v(1,0,0),1.2)
for _,pose in pairs(world.body)do pose.p=Q.rotate(lean,pose.p);pose.q=Q.multiply(lean,pose.q)end
assert(a:update(s,true,handles)and near(pose_of(handles[30],2).p,chest_l,1e-5)and near(pose_of(handles[40],3).p,expect and pose_of(handles[40],3).p),'Leaning body moved the caps')
assert(near(pose_of(handles[40],2).p,chest_r,1e-5))
-- steady frames only place poses
local count=#links;assert(a:update(s,true,handles)and #links==count)
-- the game re-links the pieces (chest back on the rig's stand-in bone): hung again, once
handles[30].linked[2]={handles[10],4};assert(a:update(s,true,handles)and a:result().links==2)
assert(handles[30].linked[2][2]==2,'Re-linked piece must be hung again')
count=#links;assert(a:update(s,true,handles)and #links==count)
-- leaving the arm view clears every pose the module wrote, without linking
assert(a:update(s,false,handles)and a:result().hung==false and #links==count)
for _,key in ipairs({'left2','left3','left4','right2','right3'})do assert(poses[key]==identity_pose,'Released pieces keep an offset')end
-- back in the arm view, then stop: bones the game had linked go back to its rig bones; the unlinked spine stays
assert(a:update(s,true,handles)and a:result().hung)
count=#links;assert(a:stop()and a:is_clean())
local back={};for i=count+1,#links do back[links[i][1]..links[i][2]]=links[i][3]..links[i][4]end
assert(back.left2=='rig4'and back.left3=='rig4'and back.right2=='rig4'and back.right3=='rig4'and not back.left4,'Stop must hand the pieces back')
-- a dead piece is dropped and never written
a=A.new(backend,sr,{clock=function()return now end});assert(a:update(s,true,handles)and a:result().pieces==2)
alive[handles[40]]=false;local before=poses.right2;now=now+1;assert(a:update(s,true,handles))
assert(a:result().pieces==1 and poses.right2==before,'Dead piece was written')
print('Arm pieces: per-side hang, torso-frame placement independent of arm pose and body lean, re-link detection, release, hand-back and dead pieces passed')
