# the things you can pick up -> romfs/items.bin, from the game's meshes
# per kind: the thing lying in the world (grip at 0, points +z), as an enemy holds it, and as you see it in your hand
import os,sys,glob,re,struct,numpy as np
exec(open(os.path.expanduser('~/work/mesh.py')).read())
exec(open(os.path.expanduser('~/work/enemy_gun_chain.py')).read())
def load(n):
    m=mesh('Mesh/%s.asset'%n); return m['P'][:,:3].astype(float), m['I'].reshape(-1,3)
def rot(ax,deg):
    a=np.radians(deg); c,s=np.cos(a),np.sin(a)
    return np.array({'x':[[1,0,0],[0,c,-s],[0,s,c]],'y':[[c,0,s],[0,1,0],[-s,0,c]],'z':[[c,-s,0],[s,c,0],[0,0,1]]}[ax])
def tris(P,I): return P[I]
def shade(t,lo,hi,light=(-0.35,0.8,0.48),power=1.5):
    n=np.cross(t[:,1]-t[:,0],t[:,2]-t[:,0]); n/=np.linalg.norm(n,axis=1)[:,None]+1e-12
    l=np.array(light)/np.linalg.norm(light)
    return (lo+(hi-lo)*np.clip(np.abs(n@l),0,1)**power).astype(int)

# ---- in the world: grip at the origin, pointing +z, sized in metres
def world(name,turn,length,grip):
    P,I=load(name); P=P@turn.T
    P*=length/(P[:,2].max()-P[:,2].min())
    lo,hi=P.min(0),P.max(0)
    P-=lo+(hi-lo)*np.array(grip)
    return P[I]
Y=rot('y',-90)   # x-long meshes: +x becomes +z
I3=np.eye(3)
WORLD={
 'pistol':world('glock',I3,0.31,(0.5,0.4,0.16)),
 'shotgun':world('shotgun_woHands',Y,1.05,(0.5,0.45,0.27)),
 'rifle':world('karabin_001',Y,0.95,(0.5,0.6,0.3)),
 'katana':world('katana_0',I3,1.05,(0.5,0.45,0.1)),
 'bat':world('Cube_78',I3,0.9,(0.5,0.5,0.1)),
 'bottle':world('Cube_36',I3,0.32,(0.5,0.5,0.5)),
 'vase':world('Sphere_4',I3,0.3,(0.5,0.5,0.5)),
}
# ---- as an enemy holds it: same hand as the pistol
def held(t):
    p=t.reshape(-1,3)+GUN_GRIP
    q=(np.c_[p,np.ones(len(p))]@GUN_M.T)[:,:3]; q[:,2]*=-1
    return q.reshape(-1,3,3)
# ---- in your hand: the game's own first-person models, where its prefabs put them (see vm.py).
exec(open(os.path.expanduser('~/work/vm.py')).read())
G=WP+'ShotGun.prefab'; B='GameObject/BaseballGunPrefab.prefab'
MAG=1.7   # drawn larger, as the game's screen shows them: the same as a narrower lens for the hands
def mag(t): return t*np.array([MAG,MAG,1.0])
def mirror(t): return (t*np.array([-1.0,1,1]))[:,[0,2,1]]
right=part(B,'hand 1')
# The katana and bat prefabs point almost straight away from the eye (their rest pose is animated in
# the game), which reads as a stub here. Tip them up about the grip, by eye, so the length shows.
def tip(t,pitch,roll,pivot):
    return ((t-pivot).reshape(-1,3)@(rot('z',roll)@rot('x',pitch)).T+pivot).reshape(-1,3,3)
# The arm models stop at the elbow, which showed as a floating arm with a hollow end once it moved. Drag
# the elbow end far on down the screen (depth unchanged, so it never comes up against the eye).
def arm(t):
    P=t.reshape(-1,3).copy(); s=P[:,1]/-P[:,2]; lo,h=s.min(),s.max()-s.min()
    end=s<lo+0.13*h; band=(s>lo+0.22*h)&(s<lo+0.45*h)
    d=P[end].mean(0)[:2]-P[band].mean(0)[:2]; d/=np.linalg.norm(d)
    if d[1]>-0.5: d=np.array([d[0],-1.0]); d/=np.linalg.norm(d)
    P[end,:2]+=d*1.6
    return P.reshape(-1,3,3)
# Where each one sits on the screen, matched by eye to recordings of the original. Points are moved on the
# screen (400x240) and keep their own depth: a turn, a resize and a shift of the picture the model makes.
F=120/np.tan(np.radians(30))
def proj(P): return F*P[:,:2]/-P[:,2:]*[1,-1]+[200,120]
def place(t,a,to_a,scale=1.0,turn=0.0):
    P=t.reshape(-1,3).copy(); c,n=np.cos(np.radians(turn)),np.sin(np.radians(turn))
    s=(proj(P)-a)@np.array([[c,n],[-n,c]])*scale+to_a
    P[:,:2]=(s-[200,120])*[1,-1]*(-P[:,2:])/F
    return P.reshape(-1,3,3)
def between(t,a,b,to_a,to_b):   # so that screen points a and b land on to_a and to_b
    a,b,to_a,to_b=(np.array(v,float) for v in (a,b,to_a,to_b)); u,v=b-a,to_b-to_a
    return place(t,a,to_a,np.linalg.norm(v)/np.linalg.norm(u),np.degrees(np.arctan2(v[1],v[0])-np.arctan2(u[1],u[0])))
# The blade lies nearly edge-on to the eye, a hairline; the game's reads as a broad, slightly bowed black
# blade. Widen it across its length on screen, from the guard out, and give it that bow.
def broaden(t,tip_to,guard,wide,bow):
    P=t.reshape(-1,3).copy(); s=proj(P); g=np.array(guard,float); a=np.array(tip_to,float)-g
    L=np.linalg.norm(a); a/=L; n=np.array([-a[1],a[0]])
    if n[1]>0: n=-n                                     # n points up the screen
    along=(s-g)@a/L; across=(s-g)@n; m=along>0.08
    u=np.clip(along,0,1); mid=0
    s[m]=g+np.outer(along[m]*L,a)+np.outer(mid+(across[m]-mid)*wide+bow*np.sin(np.pi*u[m]),n)
    P[:,:2]=(s-[200,120])*[1,-1]*(-P[:,2:])/F
    return P.reshape(-1,3,3)
# the katana's white cutting edge: a thin strip along the top of the broadened blade
def edge(t,tip_to,guard):
    s=proj(t.reshape(-1,3)); z=t.reshape(-1,3)[:,2]; g=np.array(guard,float); a=np.array(tip_to,float)-g
    L=np.linalg.norm(a); a/=L; n=np.array([-a[1],a[0]]); n=-n if n[1]>0 else n
    u=(s-g)@a/L; v=(s-g)@n; pts=[]
    for lo in np.linspace(0.1,0.94,10):
        m=(u>=lo-0.06)&(u<lo+0.06)
        if m.any(): i=np.where(m)[0][v[m].argmax()]; pts.append((g+a*L*u[i]+n*v[i],n,z[i]*0.99))
    def P(q,k,d): c=q+k*d; return [(c[0]-200)*(-d)/F,(120-c[1])*(-d)/F,d]
    out=[]
    for (p,n0,d0),(q,n1,d1) in zip(pts,pts[1:]):
        a_,b_,c_,e_=P(p,n0*0.4,d0),P(q,n1*0.4,d1),P(q,-n1*1.6,d1),P(p,-n0*1.6,d0)
        out+=[[a_,b_,c_],[a_,c_,e_],[a_,c_,b_],[a_,e_,c_]]
    return np.array(out)
def far(t): P=t.reshape(-1,3); return proj(P[P[:,2]<P[:,2].min()+0.02]).mean(0)   # the muzzle, on screen
def top(t): P=t.reshape(-1,3); s=proj(P); return s[s[:,1].argmin()]
def gun(t,to,scale,turn): return place(t,far(t),to,scale,turn)
# a thing held by the neck or rim, base up, as the game shows a bottle: filling the lower right corner
def up(k,flip,length,at):
    t=WORLD[k].reshape(-1,3).copy(); lo,hi=t.min(0),t.max(0)
    t-=lo+(hi-lo)*np.array([0.5,0.5,0.5])
    t=t@flip.T; t*=length/(t[:,1].max()-t[:,1].min())
    return (t+at).reshape(-1,3,3)
def at(px,py,z): f=120/np.tan(np.radians(30)); return np.array([(px-200)*z/f,(120-py)*z/f,-z])
FR=arm(right+np.array([0.02,-0.02,0]))
BP=np.array([0.1,-0.45,-1.45])
# the punching arm: fist towards the middle, forearm out through the side of the screen
rp=mag(right+np.array([0.02,-0.02,0])).reshape(-1,3); sp=proj(rp)
knuckle=sp[sp[:,1]<np.percentile(sp[:,1],25)].mean(0); elbow=sp[sp[:,1]>np.percentile(sp[:,1],92)].mean(0)
punch=between(mag(FR),knuckle,elbow,(212,112),(452,262))
pistol=mag(arm(part(WP+'PistolGun.prefab','player-pistol-with-hands-model')))
shotgun=mag(np.concatenate([arm(part(G,'hand')),arm(part(G,'hand_001')),part(G,'shotgun',None,1)]))
rifle=mag(arm(part(WP+'MachineGun.prefab','hand_karabin_baked NEW')))
katana=mag(arm(tip(part(WP+'Katana.prefab','hand_katana_baked'),38,12,np.array([0.17,-0.42,-1.25]))))
bat=mag(np.concatenate([tip(part(B,'crystal-baseballbat-model'),30,8,BP),arm(tip(part(B,'hand 1'),30,8,BP)),arm(tip(part(B,'hand 3'),30,8,BP))]))
VIEW={
 'fist':np.concatenate([punch,mirror(punch)]),
 'pistol':gun(pistol,(267,164),1.38,20),
 'shotgun':gun(shotgun,(250,152),1.05,6),
 'rifle':gun(rifle,(248,156),1.05,6),
 'katana':broaden(between(katana,top(katana),(214,143),(30,148),(262,236)),(30,148),(255,233),3.6,9),
 'bat':place(bat,top(bat),top(bat)+np.array([38,34]),1.05,0),
 'bottle':up('bottle',rot('x',90)@rot('z',0),0.95,at(350,195,1.2)),
 'vase':up('vase',rot('x',90),0.5,at(348,215,1.2)),
}
KINDS=['fist','pistol','shotgun','rifle','katana','bat','bottle','vase']
# the weapons, posed and animated as the game's own scripts do it (tools/anim.py)
sys.path.insert(0,os.path.expanduser('~/mnt/superhot_3ds/port/tools'))
import anim
def rootlocal(prefab,node,mesh_name=None,nth=0):   # a node's triangles relative to its prefab's root
    rows=tree(A+'/'+prefab); root=np.linalg.inv(rows[0][6])
    r=[r for r in rows if r[1]==node and r[3]][nth]; M=root@r[6]
    m=mesh('Mesh/%s.asset'%(mesh_name or r[3].split('/')[-1][:-6]))
    P=m['P'][:,:3].astype(float); v=(np.c_[P,np.ones(len(P))]@M.T)[:,:3]; I=m['I'].reshape(-1,3)
    if np.linalg.det(M[:3,:3])>0: I=I[:,[0,2,1]]   # our space mirrors z
    return v[I]
def posed(h,t,R=np.eye(3),off=(0,0,0)): return anim.ours(h.world(t.reshape(-1,3),R,off)).reshape(-1,3,3)
# guns keep the placement matched to the screenshots; only their recoil comes from the scripts
kat=rootlocal(WP+'Katana.prefab','hand_katana_baked')
VIEW['katana']=posed(anim.KH,kat,*anim.KATANA_REST)
hands=np.concatenate([rootlocal(B,'hand 1'),rootlocal(B,'hand 3')])
# the light intact model; each hit takes the triangles furthest from the hands (the shatter chunks are 8x as many)
club=rootlocal(B,'crystal-baseballbat-model'); grip=hands.reshape(-1,3).mean(0)
pts=club.reshape(-1,3); axis=pts[np.linalg.norm(pts-grip,axis=1).argmax()]-grip; axis/=np.linalg.norm(axis)
def clip(poly,h,keep):   # the part of a polygon below (keep=1) or above (keep=-1) height h along the bat
    out=[]
    for i,p in enumerate(poly):
        q=poly[(i+1)%len(poly)]; dp=keep*((p-grip)@axis-h); dq=keep*((q-grip)@axis-h)
        if dp<=0: out.append(p)
        if dp*dq<0: out.append(p+(q-p)*dp/(dp-dq))
    return out
along=(pts-grip)@axis; cuts=[along.min()-1]+[along.min()+(along.max()-along.min())*f for f in (0.4,0.55,0.7,0.85)]+[along.max()+1]
slabs=[]
for lo,hi in zip(cuts,cuts[1:]):
    tris=[]
    for t in club:
        poly=clip(clip(list(t),lo,-1),hi,1)
        tris+=[[poly[0],poly[i],poly[i+1]] for i in range(1,len(poly)-1)]
    slabs.append(np.array(tris).reshape(-1,3,3))
club=np.concatenate(slabs)
R0,o0=anim.bat_at(1)
VIEW['bat']=posed(anim.BH,np.concatenate([hands,club]),R0,o0)
kp=kat.reshape(-1,3); tip=kp[kp[:,2].argmax()]; grip=kp[np.linalg.norm(kp-tip,axis=1).argmax()]
trail=anim.katana_trail((tip,tip+(grip-tip)*0.45))
parts=list(3*(len(hands)+np.cumsum([len(c) for c in slabs])))
anim.header(os.path.expanduser('~/mnt/superhot_3ds/port/source/anim.h'),trail,parts)
def pack(o,t,sh):
    o.write(struct.pack('<I',len(t)*3))
    for tri,s in zip(t,sh):
        for p in tri: o.write(struct.pack('<3f4B',*p,s,s,min(255,s+3),255))
with open(os.path.expanduser('~/mnt/superhot_3ds/port/romfs/items.bin'),'wb') as o:
    o.write(struct.pack('<4sI',b'ITM1',len(KINDS)))
    for k in KINDS:
        w=WORLD.get(k,np.zeros((0,3,3))); v=VIEW[k]
        vs=shade(v,14,76)
        pack(o,w,shade(w,8,62)); pack(o,held(w) if len(w) else w,shade(w,8,62)); pack(o,v,vs)
        print(k,'world',len(w),'view',len(v),np.round(v.reshape(-1,3).min(0),2),np.round(v.reshape(-1,3).max(0),2))

# a picture of each hand as the screen shows it, to check the placing
from PIL import Image,ImageDraw
sheet=Image.new('RGB',(800,240*4),(216,216,216))
f=120/np.tan(np.radians(30))
for i,k in enumerate(KINDS):
    im=Image.new('RGB',(400,240),(216,216,216)); d=ImageDraw.Draw(im)
    t=VIEW[k]; sh=np.array(shade(t,14,76)); order=np.argsort(t[:,:,2].mean(1))
    for j in order:
        p=t[j]
        if (p[:,2]>-0.1).any(): continue
        s=int(sh[j]); d.polygon([(200+f*x/-z,120-f*y/-z) for x,y,z in p],fill=(s,s,s+3))
    d.line((195,120,205,120),fill=0); d.line((200,115,200,125),fill=0); d.text((4,4),k,fill=(0,0,0))
    d.rectangle((0,0,399,239),outline=(120,120,120))
    sheet.paste(im,((i%2)*400,(i//2)*240))
sheet.save(os.path.expanduser('~/mnt/superhot_3ds/port/build/items_hands.png'))
