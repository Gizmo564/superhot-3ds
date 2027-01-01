# The held weapons and how they move, worked out the way the game's scripts do it (Katana.cs, Gun.cs,
# SimpleMeleeWeapon.cs, Weapon.cs, HandManager.cs). Run from items.py; also writes source/anim.h.
# Everything is computed in the game's camera space (x right, y up, z forward), then mapped to ours by CAM,
# a narrower lens for the hands fitted to a recording (the resting katana lands where the video has it).
import os,numpy as np
F=120/np.tan(np.radians(30))
CAM=np.array([[2,0,50/F],[0,2,-16/F],[0,0,-1.0]])
def Rx(a): c,s=np.cos(np.radians(a)),np.sin(np.radians(a)); return np.array([[1,0,0],[0,c,-s],[0,s,c]])
def Ry(a): c,s=np.cos(np.radians(a)),np.sin(np.radians(a)); return np.array([[c,0,s],[0,1,0],[-s,0,c]])
def Rz(a): c,s=np.cos(np.radians(a)),np.sin(np.radians(a)); return np.array([[c,-s,0],[s,c,0],[0,0,1]])
def euler(x,y,z): return Ry(y)@Rx(x)@Rz(z)                  # Unity's order
def angles(R): return np.degrees([np.arcsin(np.clip(-R[1,2],-1,1)),np.arctan2(R[0,2],R[2,2]),np.arctan2(R[1,0],R[1,1])])
def look(d):
    f=d/np.linalg.norm(d); r=np.cross([0,1,0],f); r/=np.linalg.norm(r); return np.column_stack([r,np.cross(f,r),f])
def quat(R):
    K=np.array([[R[0,0]-R[1,1]-R[2,2],0,0,0],[R[0,1]+R[1,0],R[1,1]-R[0,0]-R[2,2],0,0],[R[0,2]+R[2,0],R[1,2]+R[2,1],R[2,2]-R[0,0]-R[1,1],0],[R[2,1]-R[1,2],R[0,2]-R[2,0],R[1,0]-R[0,1],np.trace(R)]])/3
    w,v=np.linalg.eigh(K); return v[:,w.argmax()]
def mat(q):
    x,y,z,w=q/np.linalg.norm(q)
    return np.array([[1-2*(y*y+z*z),2*(x*y-z*w),2*(x*z+y*w)],[2*(x*y+z*w),1-2*(x*x+z*z),2*(y*z-x*w)],[2*(x*z-y*w),2*(y*z+x*w),1-2*(x*x+y*y)]])
def slerp(a,b,t):   # t may overshoot, as the eased tweens do
    d=a@b
    if d<0: b,d=-b,-d
    th=np.arccos(min(1,d))
    if th<1e-4: return a
    return (np.sin((1-t)*th)*a+np.sin(t*th)*b)/np.sin(th)
# HOTween's easings
def linear(t): return t
def out_back(t,s=1.70158): t-=1; return t*t*((s+1)*t+s)+1
def inout_back(t,s=1.70158*1.525):
    t*=2
    if t<1: return 0.5*(t*t*((s+1)*t-s))
    t-=2; return 0.5*(t*t*((s+1)*t+s)+2)
def inout_expo(t):
    if t<=0 or t>=1: return float(t>=1)
    t*=2
    return 0.5*2**(10*(t-1)) if t<1 else 0.5*(2-2**(-10*(t-1)))
def part_of(t,start,length): return float(np.clip((t-start)/length,0,1))
class Hand:   # HandManager: the hand sits at the weapon's desiredHandPosition, looking at a point ahead
    def __init__(s,pos,focus):
        s.p=np.array(pos,float); x,y,_=angles(look(np.array([0,0,focus])-s.p)); s.R=euler(x,y,0)
    def world(s,P,R=np.eye(3),off=(0,0,0)): return s.p+s.R@np.array(off)+P@(s.R@R).T
def ours(P): return P@CAM.T
def move(h,R0,o0,R1,o1):   # the 3x4 that takes our rest mesh to where the weapon is now
    A=(h.R@R1)@(h.R@R0).T; b=h.p+h.R@np.array(o1)-A@(h.p+h.R@np.array(o0))
    M=CAM@A@np.linalg.inv(CAM); return np.c_[M,CAM@b]
RATE=120   # samples a second of game time
def table(h,rest,seconds,fn):
    R0,o0=rest
    return np.array([move(h,R0,o0,*fn(min(seconds,i/RATE))) for i in range(int(np.ceil(seconds*RATE))+1)])

# ---- katana
KH=Hand((0.28,-0.22,1.5),0)
REST=quat(euler(281,18,-4)); FROM=quat(euler(330,135,0)); TO=quat(euler(7,326,0))
A_OFF=np.array([-0.3,0.45,0]); B_OFF=np.array([0.6,-0.1,0])
def katana_pose(dq,off):   # Update(): the container always looks at the dummy's point, rolled -30
    P=KH.p+KH.R@off; local=KH.R.T@look(mat(dq)@[0,0,5]-P)@Rz(-90); x,y,_=angles(local); return euler(x,y,-30),off
DELAY=0.15; CUT=DELAY*0.9*0.3; BACK=DELAY*2.9
def katana_at(t):
    if t<CUT: u=t/CUT; return katana_pose(slerp(FROM,TO,u),A_OFF+(B_OFF-A_OFF)*u)
    t-=CUT
    d=inout_back(part_of(t,BACK*0.5,BACK*0.7)); c=inout_back(part_of(t,0,BACK))
    return katana_pose(slerp(TO,REST,d),B_OFF*(1-c))
KATANA_REST=katana_pose(REST,np.zeros(3))
# ---- bat: euler angles and positions tweened straight, 0.02 s out and the rest of attackDelay back
BH=Hand((0.13,-0.17,1.5),2.2)
B0=(np.array([-75,190,0.]),np.array([0.14,-0.1,0])); B1=(np.array([2.3,-16,-3.3]),np.array([-0.4,-0.1,0]))
def bat_at(t):
    u=part_of(t,0,0.02)-part_of(t,0.02,0.38)
    return euler(*(B0[0]+(B1[0]-B0[0])*u)),B0[1]+(B1[1]-B0[1])*u
# ---- guns: Gun.cs recoil tweens of the container (the random roll is left at a fixed lean)
def pistol_at(t,d=0.6):
    u=part_of(t,0,d/2)-inout_back(part_of(t,d/2,d/2))
    return mat(slerp(quat(np.eye(3)),quat(euler(-30,0,6)),u)),np.array([0.1,0.15,-0.1])*u
def shotgun_at(t,d=1.0):
    u=part_of(t,0,d/15)
    if t>d/15: u=1-out_back(part_of(t,d/15,d-d/15))
    return mat(slerp(quat(np.eye(3)),quat(euler(3,0,8)),u)),np.array([0,0,-0.5])*u
def rifle_at(t,d=0.08):
    u=part_of(t,0,d/15)
    if t>d/15: u=1-inout_expo(part_of(t,d/15,d-d/15))
    return mat(slerp(quat(np.eye(3)),quat(euler(1,0,3)),u)),np.array([0,0.01,-0.1])*u
GUNS={'pistol':(Hand((0.13,-0.17,1.5),2.2),pistol_at,0.6),'shotgun':(Hand((0.16,-0.16,1.5),3.33),shotgun_at,1.0),
      'rifle':(Hand((0.17,-0.17,1.56),5),rifle_at,0.08)}
IDENT=(np.eye(3),np.zeros(3))
TABLES={k:table(h,IDENT,d,f) for k,(h,f,d) in GUNS.items()}
TABLES['katana']=table(KH,KATANA_REST,CUT+BACK*1.2,katana_at)
TABLES['bat']=table(BH,bat_at(1),0.4,bat_at)
def katana_trail(blade):   # the ribbon the tip and middle of the blade sweep through, root-local points
    tip,mid=blade; s=[]
    for i in range(13):
        R,off=katana_at(CUT*i/12); s.append(ours(KH.world(np.array([tip,mid]),R,off)))
    out=[]
    for i in range(12):
        a,b,c,d=s[i][0],s[i+1][0],s[i+1][1],s[i][1]
        a1,a2=int(40+200*i/12),int(40+200*(i+1)/12)
        out+=[(a,a1),(b,a2),(c,a2//5),(a,a1),(c,a2//5),(d,a1//5)]
    return out
def header(path,trail,bat_parts):
    with open(path,'w') as o:
        o.write('// made by tools/items.py from the game\'s weapon scripts: do not edit\n#pragma once\n#define ANIM_RATE %d\n'%RATE)
        for k,t in TABLES.items():
            o.write('static const float anim_%s[%d][12] = {\n'%(k,len(t)))
            for m in t: o.write('{%s},\n'%','.join('%.6ff'%v for v in m.reshape(-1)))
            o.write('};\n')
        o.write('static const struct { float x, y, z; unsigned char r, g, b, a; } katana_trail[%d] = {\n'%len(trail))
        for p,a in trail: o.write('{%.6ff,%.6ff,%.6ff,232,62,28,%d},\n'%(*p,a))
        o.write('};\n// bat vertices still shown with 0..4 hits left: the chunks break off from the far end\n')
        o.write('static const unsigned bat_verts[5] = {%s};\n'%','.join(map(str,bat_parts)))
