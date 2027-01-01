#!/usr/bin/env python3
"""The animated splash, from the layer images in ~/Downloads/Splash, into romfs/splash.bin.
Run from port/ (needs numpy, scipy, Pillow):  python3 tools/intro.py [splash-folder]
Neither the images nor splash.bin go in the repository. The sound is the "splash" track from tools/music.sh."""
import math, struct, sys, os
import numpy as np
from PIL import Image, ImageDraw
from scipy import ndimage as nd
D=(sys.argv[1] if len(sys.argv)>1 else os.path.expanduser('~/Downloads/Splash'))+'/'
ASSETS='../ExportedProject/Assets/'
K=400/2550; F=30
def load(n): return Image.open(D+n).convert('RGBA')
def small(im): return im.convert('RGBa').resize((round(im.width*K),round(im.height*K)),Image.LANCZOS).convert('RGBA')

def find(layer, raster):  # where the layer sits in his finished raster (full resolution)
    r=np.array(Image.open(D+raster).convert('L'),float)[::3,::3]
    l=load(layer); a=np.array(l,float)[::3,::3]; t=a[:,:,:3].mean(2)*a[:,:,3]/255
    from numpy.fft import rfft2, irfft2
    s=(r.shape[0]+t.shape[0], r.shape[1]+t.shape[1])
    mask=(a[:,:,3]>200).astype(float)
    F_=lambda x: rfft2(x,s)
    # sum of squared differences under the layer's solid pixels
    ssd=irfft2(F_(r*r)*np.conj(F_(mask)),s) - 2*irfft2(F_(r)*np.conj(F_(t*mask)),s) + (t*t*mask).sum()
    ssd=ssd[:r.shape[0]-t.shape[0]+1 if r.shape[0]>=t.shape[0] else 1, :r.shape[1]-t.shape[1]+1]
    y,x=np.unravel_index(ssd.argmin(),ssd.shape)
    return x*3,y*3
hp=find('head.png','toprast.png'); sp=find('superhot.png','toprast.png')
bp=find('bullet.png','fullbottomrast.png'); tp=find('superhotteam.png','fullbottomrast.png')
print('positions head',hp,'logo',sp,'bullet',bp,'team',tp)
P=lambda p:(round(p[0]*K),round(p[1]*K))
head, logo, bullet, team = (small(load(n)) for n in ('head.png','superhot.png','bullet.png','superhotteam.png'))
bg_top=Image.open(D+'backg2.png').convert('RGBA').resize((400,240)); bg_bot=Image.open(D+'backg1.png').convert('RGBA').resize((320,240))
# split SUPER | HOT at the emptiest column
al=np.array(logo)[:,:,3].astype(float).sum(0); lo,hi=int(logo.width*.5),int(logo.width*.7)
cut=lo+int(al[lo:hi].argmin()); print('cut',cut,logo.width)
words=[(logo.crop((0,0,cut,logo.height)),0),(logo.crop((cut,0,logo.width,logo.height)),cut)]
# the head broken along the facets drawn in it, not a random grid
from scipy import ndimage as nd
H=head.width*2
big=load('head.png').convert('RGBa').resize((H,H),Image.LANCZOS).convert('RGBA')
A=np.array(big); rgb=A[:,:,:3].astype(float); solid=A[:,:,3]>235
grad=sum(np.hypot(nd.sobel(rgb[:,:,c],0),nd.sobel(rgb[:,:,c],1)) for c in range(3))
lab,_=nd.label(solid&(grad<100)); lab[np.bincount(lab.ravel())[lab]<25]=0
body,_=nd.label(solid); main_body=np.bincount(body.ravel())[1:].argmax()+1
_,(iy,ix)=nd.distance_transform_edt(lab==0,return_indices=True); lab=lab[iy,ix]*(body==main_body)
loose=(body!=main_body)&(body>0)                 # the little pieces already flying off in his picture
lab=np.where(loose,body+lab.max(),lab)
glow=big.copy(); glow.putalpha(Image.fromarray(np.where(solid,0,A[:,:,3]).astype(np.uint8)))
hole=(215*H/480,175*H/480)                       # the gap in the face: everything bursts from here
shards=[]
for i,box in enumerate(nd.find_objects(lab),1):
    if box is None: continue
    m=lab[box]==i; part=A[box].copy(); part[:,:,3]*=m
    ys,xs=np.nonzero(m); cx,cy=box[1].start+xs.mean(),box[0].start+ys.mean()
    shards.append((Image.fromarray(part),box[1].start,box[0].start,cx-hole[0],cy-hole[1],bool(loose[box][m].mean()>.5)))
print(len(shards),'pieces',sum(x[5] for x in shards),'loose')
def clamp(x): return max(0,min(1,x))
def out(x,p=4): return 1-(1-clamp(x))**p
def fade(im,a):
    if a>=1: return im
    c=im.copy(); c.putalpha(im.split()[3].point(lambda v:int(v*a))); return c
def paste(dst,im,x,y):
    x,y=int(round(x)),int(round(y))
    l,t=max(0,-x),max(0,-y); r,b=min(im.width,dst.width-x),min(im.height,dst.height-y)
    if r>l and b>t: dst.alpha_composite(im.crop((l,t,r,b)),(x+l,y+t))
# the game's own bullet model (romfs/bullet.bin), lit so it reads on black
_b=open('romfs/bullet.bin','rb').read(); _n=int.from_bytes(_b[:4],'little')
V=np.frombuffer(_b,np.dtype([('p','<f4',3),('c','u1',4)]),_n,4)
tri=V['p'].astype(float).reshape(-1,3,3)
tri=tri-(tri.reshape(-1,3).max(0)+tri.reshape(-1,3).min(0))/2
z=tri[:,:,2].ravel(); rad=np.hypot(tri[:,:,0],tri[:,:,1]).ravel()
nose=1 if rad[z>z.max()-.006].mean()<rad[z<z.min()+.006].mean() else -1
LEN=11; S=8
def rot(a,i,j):
    m=np.eye(3); m[i,i]=m[j,j]=math.cos(a); m[i,j]=-math.sin(a); m[j,i]=math.sin(a); return m
# The game's bullet is "Dark Crystal Pianoblack": black, mirroring a glass cubemap, one flat normal per facet.
# Its shader is only in compiled form, so the mix below is matched by eye from the material's numbers and colours.
CUBE=np.array(Image.open(ASSETS+'Cubemap/xulm szklo cubemap.png').convert('L').crop((0,0,1024,1024)).resize((128,128),Image.LANCZOS),float)/255
def mirror(r):                                   # all six faces of the cubemap are the same picture
    ax=np.abs(r).argmax(-1); major=np.take_along_axis(np.abs(r),ax[...,None],-1)[...,0]+1e-9
    u=np.choose(ax,[r[...,2],r[...,0],r[...,0]])/major; v=np.choose(ax,[r[...,1],r[...,2],r[...,1]])/major
    return CUBE[((1-v)*63.5).astype(int).clip(0,127),((u+1)*63.5).astype(int).clip(0,127)]
def bullet3d(roll):
    R=rot(-.3,2,0)@rot(.08,1,2)@np.array([[0,0,nose],[0,1,0],[-nose,0,0]],float)@rot(roll,0,1)
    p=tri@R.T*(LEN/np.ptp(tri[:,:,2]))*S
    W=32*S; img=np.zeros((W,W,4)); yy,xx=np.mgrid[0:W,0:W]+.5
    key=np.array([-.3,.8,.52]); key/=np.linalg.norm(key)
    for i in np.argsort(p[:,:,2].mean(1)):
        q=p[i]; sx=W/2+q[:,0]; sy=W/2-q[:,1]
        d=(sy[1]-sy[2])*(sx[0]-sx[2])+(sx[2]-sx[1])*(sy[0]-sy[2])
        if abs(d)<1e-6: continue
        x0,x1=int(max(0,sx.min())),int(min(W,sx.max()+1)); y0,y1=int(max(0,sy.min())),int(min(W,sy.max()+1))
        X,Y=xx[y0:y1,x0:x1],yy[y0:y1,x0:x1]
        l0=((sy[1]-sy[2])*(X-sx[2])+(sx[2]-sx[1])*(Y-sy[2]))/d
        l1=((sy[2]-sy[0])*(X-sx[2])+(sx[0]-sx[2])*(Y-sy[2]))/d
        inside=(l0>=-.01)&(l1>=-.01)&(l0+l1<=1.01)
        if not inside.any(): continue
        n=np.cross(q[1]-q[0],q[2]-q[0]); n/=np.linalg.norm(n)+1e-9
        if n@q.mean(0)<0: n=-n
        if n[2]<-.05: continue                      # facing away
        view=np.stack([(X-W/2),-(Y-W/2),np.full(X.shape,-LEN*S*1.2)],-1); view/=np.linalg.norm(view,axis=-1)[...,None]
        r=view-2*(view@n)[...,None]*n
        glass=mirror(r); fres=(1-abs(n[2]))**1.5
        col=(np.array([4,8,10])+glass[...,None]*np.array([80,96,108])*(.5+.5*fres)
             +fres*np.array([24,40,48])+max(0,n@key)**24*np.array([120,124,130])+max(0,-n[1])*np.array([70,6,4]))
        sub=img[y0:y1,x0:x1]; sub[inside,:3]=col.clip(0,255)[inside]; sub[inside,3]=255
    return Image.fromarray(img.astype(np.uint8),'RGBA').convert('RGBa').resize((32,32),Image.LANCZOS).convert('RGBA')
def path(t):   # screen x of the bullet: quick in, crawl through the middle, quick out
    keys=[(.35,-40),(.6,60),(.85,112),(1.3,140),(2.25,196),(2.5,240),(2.8,420),(3.0,560)]
    xs=np.array([k[0] for k in keys]); ys=np.array([k[1] for k in keys])
    fine=np.linspace(max(xs[0],t-.06),min(xs[-1],t+.06),25)       # rounds off the corners
    return float(np.interp(fine,xs,ys).mean())
def flight(bot,t):
    x=path(t); y=112
    tail=x-LEN*.45; start=max(-10, path(max(.35,t-.9))-LEN)
    gone=clamp((t-2.7)/.6)
    if tail>start and gone<1:
        lay=np.zeros((240,320,4),float)
        xx,yy=np.meshgrid(np.arange(320),np.arange(240))
        u=(xx-start)/max(1,tail-start); inside=(u>=0)&(u<=1)
        u=np.clip(u,0,1); dy=np.abs(yy-y)
        a=np.clip(1.5-dy+.5,0,1)*np.clip(u*4,0,1)*inside*(1-gone)
        lay[...,0]=240; lay[...,1]=24; lay[...,2]=16; lay[...,3]=a*255
        bot.alpha_composite(Image.fromarray(lay.astype(np.uint8),'RGBA'))
    if -40<x<360: paste(bot,bullet3d(t*2.6),x-16,y-16)

def frame(t):
    top=bg_top.copy(); bot=bg_bot.copy()
    hx,hy=P(hp)
    whole=clamp((t-1.35)/.15)           # facets hand over to the untouched head
    if whole<1:
        lay=Image.new('RGBA',(800,480)); ox,oy=hx*2,hy*2   # the whole screen, so nothing is cut off
        if t>.8: paste(lay,fade(glow,clamp((t-.8)/.6)),ox,oy)
        for part,x,y,dx,dy,is_loose in shards:
            if is_loose:                  # debris: thrown out from the hole, slowing to where he drew it
                k=out((t-.25)/1.5,4); off=(k-1)
            else:                         # facets: the same burst in reverse, straight along their own line
                k=out((t-math.hypot(dx,dy)/H*.25)/1.25,5); off=2.2*(1-k)
            paste(lay,part,ox+x+dx*off,oy+y+dy*off)
        s2=lay.convert('RGBa').resize((400,240),Image.LANCZOS).convert('RGBA')
        paste(top,fade(s2,clamp(t/.15)),0,0)
    if whole>0: paste(top,fade(head,whole),hx,hy)
    lx,ly=P(sp); shake=0
    for (w,off),start in zip(words,(1.40,1.80)):
        k=clamp((t-start)/.16)
        if k>0:
            z=1+.45*(1-out(k,3))
            s=w.resize((round(w.width*z),round(w.height*z)),Image.LANCZOS) if z>1.001 else w
            paste(top,fade(s,clamp(k*2)),lx+off+w.width/2-s.width/2,ly+w.height/2-s.height/2)
        if 0<=t-start-.16<.14: shake=3*(1-(t-start-.16)/.14)
    if shake:
        top2=bg_top.copy(); paste(top2,top,round(shake*math.sin(t*140)),round(shake*math.cos(t*110))); top=top2
    if t>.35: flight(bot,t)
    a=clamp((t-2.10)/.45)
    if a>0:
        x,y=P(tp); paste(bot,fade(team,a),x,y+4*(1-out(a,3)))
    return top,bot

# ---- the file: "SPL1", frames, rate; then for each frame and each screen (top, bottom) the runs of pixels
# that changed since the frame before: u32 runs, then u32 first pixel, u32 count, count * BGR, in framebuffer order
END=3.6; n=int(END*F)
data=[struct.pack('<4sII',b'SPL1',n,F)]
was=[np.zeros((400*240,3),np.uint8), np.zeros((320*240,3),np.uint8)]
for f in range(n):
    for screen,im in enumerate(frame(f/F)):
        px=np.rot90(np.array(im.convert('RGB')),-1)[:,:,::-1].reshape(-1,3)
        at=np.flatnonzero((px!=was[screen]).any(1))
        runs=[]
        if len(at):
            for g in np.split(at,np.flatnonzero(np.diff(at)>4)+1):   # a short unchanged gap is cheaper sent
                runs.append(struct.pack('<II',g[0],g[-1]+1-g[0])+px[g[0]:g[-1]+1].tobytes())
        data.append(struct.pack('<I',len(runs))+b''.join(runs))
        was[screen]=px.copy()
open('romfs/splash.bin','wb').write(b''.join(data))
print('romfs/splash.bin',n,'frames',sum(map(len,data))//1024,'KiB')
