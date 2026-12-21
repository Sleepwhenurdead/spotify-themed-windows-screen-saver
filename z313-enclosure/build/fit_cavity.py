import numpy as np
from matplotlib.path import Path
z=np.load('vox_filled.npz'); M=z['M']; edt=z['edt']; o=z['origin']; p=0.4
fd=np.load('front_depth.npz'); u0=float(fd['u0']); v0=float(fd['v0'])
gpx=np.array([(85,348),(165,348),(195,320),(190,90),(170,65),(82,65),(60,88),(55,320)],float)
G=np.c_[u0+gpx[:,0]*0.25, v0+gpx[:,1]*0.25]   # grille outline, model x,z
gpath=Path(G)
# speaker (real mm)
W_bot, W_top, H, Dsp = 89.4, 72.0, 146.2, 81.0
clear=2.0; cable=12.0
def profile(n=400):
    # tapered rounded outline in (u,w), bottom at w=0
    wb=W_bot/2+clear; wt=W_top/2+clear; h=H+2*clear
    pts=[]
    rb,rt=8,12
    import math
    # corners: bottom-right, top-right, top-left, bottom-left
    def side_x(w): return wb+(wt-wb)*w/h
    cs=[(side_x(rb)-rb, rb, rb, -90, 0),(side_x(h-rt)-rt, h-rt, rt, 0, 90),
        (-(side_x(h-rt)-rt), h-rt, rt, 90, 180),(-(side_x(rb)-rb), rb, rb, 180, 270)]
    for cx,cw,r,a0,a1 in cs:
        for a in np.linspace(a0,a1,12): pts.append((cx+r*np.cos(np.radians(a)), cw+r*np.sin(np.radians(a))))
    return np.array(pts)
PROF=profile()
DEPTH=Dsp+clear+cable
def sample(step=2.0):
    pr=PROF; pp=Path(pr)
    us=np.arange(pr[:,0].min(),pr[:,0].max()+step,step); ws=np.arange(0,pr[:,1].max()+step,step)
    U,Wg=np.meshgrid(us,ws); face=np.c_[U.ravel(),Wg.ravel()]; face=face[pp.contains_points(face)]
    pts=[]; kind=[]
    for d in [0.0]:           # front face
        pts.append(np.c_[face[:,0],face[:,1],np.full(len(face),d)]); kind+= [0]*len(face)
    pts.append(np.c_[face[:,0],face[:,1],np.full(len(face),DEPTH)]); kind+=[2]*len(face)   # back face
    # side walls
    per=[]; 
    for i in range(len(pr)):
        a=pr[i]; b=pr[(i+1)%len(pr)]; L=np.linalg.norm(b-a); k=max(int(L/step),1)
        for t in np.linspace(0,1,k,endpoint=False): per.append(a+(b-a)*t)
    per=np.array(per)
    for d in np.arange(step,DEPTH,step):
        pts.append(np.c_[per[:,0],per[:,1],np.full(len(per),d)]); kind+=[1]*len(per)
    P=np.concatenate(pts); K=np.array(kind)
    bottom=P[:,1]<1.0
    K[bottom & (K==1)]=3
    return P,K
def to_model(P,s,theta,off):
    th=np.radians(theta)
    wv=np.array([0,np.sin(th),np.cos(th)]); nv=np.array([0,np.cos(th),-np.sin(th)])
    X=P[:,0][:,None]*np.array([1,0,0])+P[:,1][:,None]*wv+P[:,2][:,None]*nv
    return X/s+off
def edt_at(X):
    idx=np.floor((X-o)/p+0.5).astype(int)
    ok=np.all((idx>=0)&(idx<np.array(M.shape)),axis=1)
    out=np.zeros(len(X)); ii=idx[ok]; out[ok]=edt[ii[:,0],ii[:,1],ii[:,2]]; return out
