"""DVE front authoring. The native solver returns seconds in a Y,Z,X grid."""
from pathlib import Path
import struct
import subprocess
import tempfile

import numpy as np
from scipy.ndimage import gaussian_filter, binary_propagation

NAMES = ("Acid etch", "Edge rust", "Limestone cave", "Wood fire", "Melting ice")
HELP = (
    "The exposed pattern seeds an etch that can undercut the protected surface.",
    "Corrosion spreads inward from the outer rim. The oxide stays on the metal.",
    "Water enters a porous band on one side. Connected weak seams dissolve first.",
    "Ignition starts at one end. Grain channels carry the burn into the timber.",
    "The upper surface thaws first. The wet boundary drains as it advances.",
)


def field(mode, side=48, seed=7, variation=1., stock=None, mask=None):
    if not (mode in range(5) and 8 <= side <= 96 and 0 <= variation <= 2):
        raise ValueError("Invalid front settings")
    n = side
    y,z,x = np.ogrid[:n,:n,:n]
    y,z,x = [(v.astype("f")+.5)/n-.5 for v in (y,z,x)]
    rng = np.random.default_rng(seed)
    noise = gaussian_filter(rng.standard_normal((n,n,n),dtype=np.float32),max(1.,n/19))
    noise /= max(1.e-6,float(noise.std()))
    r = np.hypot(x,z)
    # Speed is expressed in workpiece widths per solver time unit.
    if mode == 0:
        solid = (np.maximum(abs(x),abs(z))<.434) & (abs(y)<.195)
        pattern = (abs(r-.277)<.025) | (abs(z-.11*np.sin(15*x))<.035)
        rate = .12*np.exp(.19*noise*variation)
    elif mode == 1:
        solid = (np.maximum(abs(x),abs(z))<.434) & (abs(y)<.105)
        rate = .085*np.exp(.53*noise*variation)
    elif mode == 2:
        solid = (np.maximum(abs(x),abs(z))<.465) & (abs(y)<.43)
        path = np.hypot(y+.11*np.cos(8*x),z-.17*np.sin(6*x))
        branch = np.hypot(x+.14*np.sin(8*z),y-.085*np.sin(11*z))
        seam = np.exp(-np.minimum(path,branch)**2/.009)
        # Erode the exposed ridgeline slightly so the fault opens into a cliff.
        solid = solid & (y < .31+.065*np.cos(10*x)*np.sin(7*z)+.025*noise)
        rate = (.016+.43*seam)*np.exp(.35*noise*variation)
    elif mode == 3:
        solid = (abs(x)<.458) & ((y/.21)**2+(z/.285)**2<1)
        grain = np.sin(96*np.hypot(z+.05*np.sin(5*x),y)+noise*.25)
        rate = .128*np.exp((.46*grain+.25*noise)*variation)
    else:
        solid = (abs(x)**5+abs(y)**5+abs(z)**5)<.375**5
        rate = .105*np.exp((.28*noise+.6*x)*variation)
    if stock is not None:
        if stock.shape != (n,n,n):
            raise ValueError("Unexpected stock size")
        solid = stock>0
        # Preserve differences between stock materials and their finishes.
        strength = np.array([1,1.1,1.75,1.2,1.85,1.3,.76,1.5,2.,1.25])
        substrate = np.where(solid,1+(stock.astype(int)-1)%9,0)
        finish = np.where(stock>18,1.2,np.where(stock>9,.9,1.))
        rate = rate/(strength[substrate]*finish)
    if not solid.any():
        raise ValueError("Choose a nonempty workpiece")
    # Exterior air is six-connected. Never start inside a sealed pore.
    outside = np.pad(~solid,1,constant_values=True)
    start = np.zeros_like(outside)
    start[0]=True
    outside = binary_propagation(start,mask=outside)
    top = outside[2:,1:-1,1:-1] & solid
    left = outside[1:-1,1:-1,:-2] & solid
    sides = (outside[1:-1,1:-1,2:] | outside[1:-1,:-2,1:-1]
             | outside[1:-1,2:,1:-1]) & solid
    if mask is not None:
        if mask.shape != (n,n):
            raise ValueError("Unexpected source mask")
        # Select only the first occupied voxel seen from above.
        sources = solid & (np.cumsum(solid[::-1],axis=0)[::-1]==1) & (mask>0)
    elif mode == 0:
        sources = top & pattern
    elif mode == 1:
        sources = (left | sides) & (noise>-.05)
    elif mode == 2:
        sources = left & (path<.08)
    elif mode == 3:
        sources = left & (np.hypot(z,y)<.108)
    else:
        sources = top & (x+z+noise*.12>-.25)
    if not sources.any():
        raise ValueError("No sources touch solid cells. Paint a wider mask.")
    return np.where(solid,rate,0).astype("<f4"),sources


def solve(exe, speed, sources):
    n = len(speed)
    if speed.shape != (n,n,n) or sources.shape != speed.shape or not 1 <= n <= 256:
        raise ValueError("Expected matched cubic arrays")
    with tempfile.TemporaryDirectory(prefix="dve-front-") as temp:
        folder = Path(temp)
        (folder/"front.txt").write_text(f"{n} {1/n:.12g}",encoding="ascii")
        np.asarray(speed,dtype="<f4").tofile(folder/"speed.f32")
        np.asarray(sources,dtype=np.uint8).tofile(folder/"sources.raw")
        run = subprocess.run([str(Path(exe).resolve()),"--arrival"], cwd=folder,
                             capture_output=True,text=True,timeout=90,
                             creationflags=getattr(subprocess,"CREATE_NO_WINDOW",0))
        if run.returncode:
            raise RuntimeError(run.stderr or "Build dve_inverse_export with --arrival support")
        return np.fromfile(folder/"arrival.f32",dtype="<f4").reshape(speed.shape)


def bake(exe, mode, side, seed, variation, stock=None, mask=None):
    speed, sources = field(mode,side,seed,variation,stock,mask)
    arrival = solve(exe,speed,sources)
    # End early for caves to retain the strong matrix around the seam.
    horizon = float(np.percentile(arrival[np.isfinite(arrival)], [80,94,18,96,93][mode]))
    return speed, sources, arrival, max(.001,horizon)


def encode(speed, arrival, horizon):
    if not (0 < horizon < np.inf and speed.shape==arrival.shape and 8 <= len(speed) <= 96):
        raise ValueError("Invalid front field or end time")
    q = np.full(speed.shape,65534,"<u2")
    hit = arrival <= horizon
    q[hit] = np.rint(arrival[hit]*(65533/horizon)).clip(0,65533).astype("<u2")
    q[speed==0] = 65535
    return q


def write(path, mode, q, seconds=10):
    if mode not in range(5) or not 1<=seconds<=120 or q.shape!=(len(q),)*3 or not 8<=len(q)<=96:
        raise ValueError("Invalid playback settings")
    Path(path).write_bytes(struct.pack("<8sHHH",b"DVEFRNT1",len(q),mode,seconds)+
                           np.asarray(q,dtype="<u2").tobytes())


def state(q, mode, fraction):
    dt = round(65533*fraction)-q.astype(np.int32)
    result = (q!=65535).astype(np.uint8)
    reached = (q<65534) & (dt>=0)
    result[reached] = 2
    result[reached & (dt>=3600)] = 3 if mode in (1,3) else 0
    if mode == 3:
        result[reached & (dt>=11000)] = 0
    return result


def snapshot(q, mode, fraction, stock=None):
    stages = state(q,mode,fraction)
    source = stock if stock is not None else np.full(q.shape,[3,2,9,6,5][mode],np.uint8)
    # Forge has nine stock types. Keep existing IDs, marking altered faces matte.
    out = np.where(stages,source,0).astype(np.uint8)
    changed = stages>1
    out[changed] = 10+(out[changed]-1)%9
    return out


def player_args(player, path):
    folder = path.parent
    (folder/"game.dvegame").write_text("DVE_GAME 1\nname=Forge fronts\nversion=1.0.0\n"
        "entryScene=front.dvoxscene.json\nstartupScript=front.lua\n",encoding="ascii")
    (folder/"front.dvoxscene.json").write_text(
        '{"format":"DVOXSCENE","version":1,"name":"Forge fronts","objects":[]}',encoding="ascii")
    (folder/"front.lua").write_text("function update(dt) end\n",encoding="ascii")
    return [str(player),"--project",str(folder),"--renderer","vulkan","--quality","fast",
            "--front",str(path),"--free-camera","--render-size","960x540","--save-dir",str(folder/"save")]
