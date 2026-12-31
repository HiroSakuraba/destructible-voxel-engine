"""Small CPU receiver preview for Forge. All coordinates are in metres."""
import math
import numpy as np
from PIL import Image

def planes(turn, block):
    angle=math.radians(turn)
    c,s=math.cos(angle),math.sin(angle)
    # Centre, local horizontal and vertical axes, half extents and finish.
    up=(0,1,0)
    right=(1,0,0)
    yield (0,0,6),right,up,6,2,"wall"
    yield (0,-1.65,3),right,(0,0,-1),6,3,"floor"
    yield (.72,0,4.55),(c,0,s),up,.87,1.05,"panel"
    if block:
        for y in (-1.2,-.3):
            yield (-.94,y,3.65),right,up,.45,.45,"block"
            yield (-.94,y+.45,4.1),right,(0,0,-1),.45,.45,"block"
            for x in (-1.39,-.49):
                yield (x,y,4.1),(0,0,1),up,.45,.45,"block"

def dot(v,w):
    if np.ndim(w)==1:
        return v[...,0]*w[0]+v[...,1]*w[1]+v[...,2]*w[2]
    return (v*w).sum(axis=-1)

def intersect(origin,rays,plane):
    centre,u,v,w,h,_=plane
    n=np.cross(u,v)
    den=dot(rays,n)
    t=np.divide(dot(np.asarray(centre)-origin,n),den,out=np.full_like(den,np.inf),
                where=np.abs(den)>1e-7)
    d=np.where(np.isfinite(t),t,0)
    offset=origin-np.asarray(centre)
    x=dot(offset,u)+dot(rays,u)*d
    y=dot(offset,v)+dot(rays,v)*d
    return np.where((t>.0001)&(abs(x)<=w)&(abs(y)<=h),t,np.inf),x/w,y/h,n

def render(image,aim=0,turn=24,reveal=False,block=True,width=640):
    height=width*9//16
    y,x=np.indices((height,width),dtype=np.float32)
    rays=np.stack(((x+.5-width/2)/width*1.52,(height/2-y-.5)/width*1.52,np.ones_like(x)),axis=-1)
    objects=list(planes(turn,block))
    depth=np.full(x.shape,np.inf)
    normal=np.zeros_like(rays)
    local=np.zeros((*x.shape,2))
    finish=np.full(x.shape,-1)
    for i,plane in enumerate(objects):
        t,u,v,n=intersect(np.zeros(3),rays,plane)
        hit=t<depth
        depth[hit]=t[hit]
        local[hit]=np.stack((u[hit],v[hit]),axis=-1)
        normal[hit]=n if dot(n,plane[0])<0 else -n
        finish[hit]=i
    p=rays*np.where(np.isfinite(depth),depth,0)[...,None]
    lamp=np.array([-1.9,1.15,.4])
    beam=p-lamp
    axis=np.array([aim,0,5.2])-lamp
    axis/=np.linalg.norm(axis)
    right=np.cross([0,1,0],axis)
    right/=np.linalg.norm(right)
    up=np.cross(axis,right)
    z=dot(beam,axis)
    uv=np.stack((dot(beam,right),dot(beam,up)),axis=-1)/(.36*np.maximum(z,.001)[...,None])
    lit=(z>0)&(finish>=0)&(abs(uv)<=1).all(axis=-1)
    # Shadow rays stop just short of the receiver. The two boxes sit on the floor.
    for plane in objects[2:]:
        t,*_=intersect(lamp,beam,plane)
        lit &= t>=.9999
    dist=np.maximum(np.linalg.norm(beam,axis=-1),.01)
    light=lit*np.maximum(0,-dot(normal,beam)/dist)*25/dist**2
    # Use the sensor's centre half as the slide gate. Reveal uses each face's own frame.
    image=image.convert("RGB")
    st=local if reveal else uv
    dims=np.array([image.width,image.height],dtype=float)
    px=np.clip((st*[1,-1]*.25+.5)*dims-.5,0,dims-1)
    ix,iy=px.astype(int).transpose(2,0,1)
    dx,dy=(px[...,0]-ix)[...,None],(px[...,1]-iy)[...,None]
    jx,jy=np.minimum(ix+1,image.width-1),np.minimum(iy+1,image.height-1)
    source=np.asarray(image,dtype=float)/255
    ink=(1-dy)*((1-dx)*source[iy,ix]+dx*source[iy,jx])+dy*((1-dx)*source[jy,ix]+dx*source[jy,jx])
    if reveal:
        light*=np.clip((1-np.linalg.norm(uv,axis=-1))*5,0,1)
    palette=np.array([[36,49,65],[26,37,46],[63,82,95]]+[[48,68,76]]*8)
    base=palette[finish].astype(float)
    seam=(abs(local)>.984).any(axis=-1)
    base[seam]*=.42
    floor=finish==1
    base[floor & ((abs(p[...,0]-np.round(p[...,0]))<.012)|(abs(p[...,2]-np.round(p[...,2]))<.012))]*=.5
    base[finish<0]=[12,19,27]
    tint=[135,255,218] if reveal else [255,224,156]
    rgb=base+light[...,None]*(14+ink*tint)
    return Image.fromarray(np.clip(rgb,0,255).astype('uint8'))
