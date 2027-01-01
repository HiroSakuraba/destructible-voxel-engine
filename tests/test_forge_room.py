"""Optional NumPy receiver preview regression tests."""
import sys
from pathlib import Path
import numpy as np
from PIL import Image

sys.path.insert(0,str(Path(__file__).resolve().parents[1]/"tools"))
from forge_room import render, intersect, planes

# A ray through the tilted panel centre returns its local origin for any rotation.
for turn in (-55,0,45):
    panel=list(planes(turn,False))[2]
    t,u,v,_=intersect(np.zeros(3),np.asarray([panel[0]]),panel)
    assert abs(t[0]-1)<1e-6 and abs(u[0])+abs(v[0])<1e-6

def preview(image,**options):
    return np.asarray(render(image,width=320,**options),dtype=float)

white=Image.new("RGB",(128,128),"white")
blocked=preview(white)
clear=preview(white,block=False)
# The wall just to the right of the boxes is visible from the eye but in shadow.
assert (clear[104:128,140:154]-blocked[104:128,140:154]).mean()>60
ramp=np.broadcast_to(np.arange(128,dtype=np.uint8)*2,(128,128))
slide=Image.fromarray(ramp).convert("RGB")
for reveal in (False,True):
    a=preview(slide,aim=-.2,reveal=reveal,block=False)
    b=preview(slide,aim=.4,reveal=reveal,block=False)
    # Interior of the rotating panel, in the flat part of both light cones.
    change=abs(a[82:98,177:187]-b[82:98,177:187]).mean()
    if reveal:
        assert change<1,change
    else:
        assert change>5,change
    assert abs(a-preview(slide,aim=-.2,turn=-40,reveal=reveal,block=False)).mean()>1
# Non-square landscape and non-RGB inputs must not index out of bounds.
landscape=Image.new("L",(160,80),200)
assert preview(landscape).shape==(180,320,3)
rgba=Image.new("RGBA",(120,60),(255,128,64,255))
assert preview(rgba).shape==(180,320,3)
print("Room occlusion, aim, rotation and registration passed")
