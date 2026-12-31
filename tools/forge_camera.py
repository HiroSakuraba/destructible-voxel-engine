"""Forge camera library. Offline spectral approximations baked to a small player profile."""
from pathlib import Path
from bisect import bisect_left
import json
import math
import re

AIR="No stack"
BARE="No extra plate"
CLEAR="No external filter"
COATS=("Ideal","Uncoated","MgF2 at 550 nm","Custom film stack")
GLASS={"N-BK7":"schott/N-BK7","S-BSL7":"ohara/S-BSL7","J-BK7A":"hikari/J-BK7A","BSC7":"hoya/BSC7"}
WAVES=range(400,701,5)

def load(root):
    def read(path):
        return json.loads((root/path).read_bytes())
    data=read("CameraData/optics.json")
    data["lenses"]={x["key"]:x for x in read("SurfaceStop/Lenses.json")["lenses"]}
    data["stacks"]={x["id"]:x for x in read("SurfaceStop/Filters.json")["profiles"]}
    return data

def sample(rows,x):
    i=bisect_left(rows,x,key=lambda pair:pair[0])
    if i<len(rows) and rows[i][0]==x:return rows[i][1]
    if i==0 or i==len(rows):return None
    a,b=rows[i-1]
    c,d=rows[i]
    return b+(d-b)*(x-a)/(c-a)

def index(g,w):
    if "n" in g:return sample(g["n"],w)
    if not g.get("formula") or not g["range"][0]<=w/1000<=g["range"][1]:return None
    c=g["c"]
    u=w/1000
    if g["formula"]==2:
        return math.sqrt(1+c[0]+sum(b*u*u/(u*u-d) for b,d in zip(c[1::2],c[2::2])))
    return math.sqrt(c[0]+sum(b*u**d for b,d in zip(c[1::2],c[2::2])))

def mgf(w):
    u=(w/1000)**2
    return math.sqrt(1+sum(b*u/(u-c*c) for b,c in
        ((.48755108,.04338408),(.39875031,.09461442),(2.3120353,23.793604))))

def reflection(n,w,coat):
    if coat==COATS[0]:return 0
    if coat==COATS[1]:return ((1-n)/(1+n))**2
    m=mgf(w)
    a,b=(1-m)/(1+m),(m-n)/(m+n)
    phase=math.pi*550*m/(w*mgf(550))
    cross=2*a*b*math.cos(phase)
    return (a*a+b*b+cross)/(1+(a*b)**2+cross)

def defaults(lens):
    c=lens.get("catalog",{})
    def values(key):
        item=c.get(key) or {}
        v=item.get("marketing") or item.get("design")
        if isinstance(v,list):
            v=v[0] if v else None
        return v
    focal=values("focalLengthMm")
    if focal is None:
        focal=50.0
    fnum=values("fNumber") or 2.8
    return abs(float(focal)),float(fnum)

GENERIC="Generic RGB"
REAR="Lens rear plates"

def lens_path(item,glasses):
    # Axial path only. A catalog glass match is a proxy for the actual melt.
    media={e["id"]:e for e in item["elements"]}
    path=[]
    for s in item["surfaces"]:
        e=media.get(s.get("medium"))
        if e is None:
            path.append((1.,{},0))
            continue
        code=re.match(r"([A-Za-z0-9.-]+) \((OHARA|HOYA|HIKARI|SCHOTT|SUMITA|CDGM)\b",
                      e.get("glass") or "",re.I)
        g=glasses.get(code[2].lower()+"/"+code[1],{}) if code else {}
        path.append((max(1,e.get("nd") or 1.0),g,max(0,s.get("d") or 0)))
    return path

def bake(data,lens,stack,glass,external,coat,focal,aperture,height,mm,ev,diffusion,response=GENERIC,films=None):
    settings=dict(lens=lens,stack=stack,glass=glass,external=external,coat=coat,
                  focal=focal,aperture=aperture,height=height,mm=mm,ev=ev,diffusion=diffusion,response=response)
    if coat not in COATS:
        raise ValueError("Unknown coating")
    if coat==COATS[3]:
        from forge_coatings import validate
        films=settings["films"]=validate(films)
        # Cache the air-side film reflection amplitude and round-trip phase
        # per wavelength. Lens surfaces can have different substrate indices.
        import numpy as np
        wave=np.asarray(WAVES)
        A=np.ones(len(wave),complex)
        B=np.zeros_like(A)
        C,D=B.copy(),A.copy()
        last=1.
        for n,d in films:
            r=(last-n)/(last+n)
            phase=np.exp(4j*np.pi*n*d/wave)
            A,B,C,D=(A+B*r)*phase,A*r+B,(C+D*r)*phase,C*r+D
            last=n
        def surface(n,w):
            if n==1:return 0.
            i=(w-400)//5
            r=(last-n)/(last+n)
            return float(abs((A[i]*r+B[i])/(C[i]*r+D[i]))**2)
    else:
        def surface(n,w):
            return reflection(n,w,coat)
    if not (.01<=focal<=1e5 and .1<=aperture<=512 and .01<=height<=1000 and
            0<=mm<=100 and -24<=ev<=24 and 0<=diffusion<=1):
        raise ValueError("Check focal length, aperture, sensor, plate, EV or diffusion.")
    fov=2*math.atan(height/(2*focal))
    if not .001<=fov<=3.1:raise ValueError("FOV outside player limits. Change sensor height or focal length.")
    item=data["lenses"][lens]
    path=lens_path(item,data["glasses"])
    warnings=set()
    channels=None
    if response!=GENERIC:
        channels=[[(row[0],row[i]) for row in data["responses"][response]] for i in (1,2,3)]
        if stack!=AIR:warnings.add("Body response replaces stack.")
        if "BY-NC" in response:warnings.add("Glenn Butcher 2020, CC BY-NC-SA 4.0, includes 24-70 mm lens.")
    layers=[]
    if stack!=AIR and not channels:
        profile={"layers":item.get("rearPlates",[])} if stack==REAR else data["stacks"][stack]
        if not profile["layers"]:warnings.add("No rear plates listed.")
        if stack!=REAR and not set(profile["mounts"]).intersection(item["catalog"].get("lensMounts",[])):
            warnings.add("Mount match unverified.")
        for layer in profile["layers"]:
            key=GLASS.get(layer.get("glass","").split(" ")[0])
            layers.append((data["glasses"].get(key,{}),layer["thicknessMm"],layer["nd"]))
            if not key:warnings.add("Unknown glass uses nd only.")
    if glass!=BARE and mm>0:layers.append((data["glasses"][glass],mm,None))
    spec=data["spectra"][external]["samples"] if external!=CLEAR else None
    rgb=[0.]*3
    weights=[0.]*3
    curve=[]
    for w in WAVES:
        t=sample(spec,w) if spec else 1
        if t is None:
            warnings.add("Missing filter wavelengths treated as zero.")
            t=0
        t=min(1,max(0,t))
        prev=1.
        for nd,g,thick in path:
            n=index(g,w) or nd
            if abs(prev-n)>1e-9:
                if min(prev,n)==1:
                    t*=1-surface(max(prev,n),w)
                elif coat!=COATS[0]:
                    t*=1-((prev-n)/(prev+n))**2
            if thick:
                k=sample(g.get("k",[]),w)
                if k is not None:t*=math.exp(-4*math.pi*max(0,k)*thick*1e6/w)
            prev=n
        for g,thickness,nd in layers:
            n=index(g,w) or nd
            if n is None:
                warnings.add("Missing index. Surface loss omitted.")
            else:t*=(1-surface(n,w))**2
            k=sample(g.get("k",[]),w)
            if k is None:
                warnings.add("Missing absorption omitted.")
            else:t*=math.exp(-4*math.pi*max(0,k)*thickness*1e6/w)
        curve.append(t)
        for i,(centre,sigma) in enumerate(((610,38),(540,32),(460,26))):
            weight=max(0,sample(channels[i],w) or 0) if channels else math.exp(-.5*((w-centre)/sigma)**2)
            rgb[i]+=t*weight
            weights[i]+=weight
    if any(z<=0 for z in weights):
        raise ValueError("Selected RGB sensitivity has zero weight across 400 to 700 nm.")
    gains=[v/z*(2.8/aperture)**2*2**ev for v,z in zip(rgb,weights)]
    if max(gains)>64:raise ValueError("Gain above 64. Reduce EV or stop down.")
    return dict(settings=settings,verticalRadians=fov,gains=gains,transmission=curve,warnings=sorted(warnings))

def save_profile(path,result):
    values=[result["verticalRadians"],*result["gains"],result["settings"]["diffusion"]]
    path.write_text("DVE_CAMERA_1 "+" ".join(format(x,".12g") for x in values)+"\n"+
                    json.dumps(result["settings"],allow_nan=False,indent=2)+"\n",encoding="utf8")

def resolution(nm,na):
    if not (math.isfinite(nm) and math.isfinite(na) and nm>0 and na>0):raise ValueError("Invalid wavelength or NA")
    return .61*nm/na
