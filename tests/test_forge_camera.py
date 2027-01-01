"""Run with python -B tests/test_forge_camera.py [local-data-root]."""
import json
import math
from pathlib import Path
import sys
import tempfile

sys.path.insert(0,str(Path(__file__).resolve().parents[1]/"tools"))
from forge_camera import AIR, BARE, CLEAR, COATS, REAR, bake, defaults, index, load, reflection, resolution, sample, save_profile

assert sample([[400,.25],[500,.75]],450)==.5
assert sample([[400,0],[500,0]],510) is None
assert abs(reflection(1.5,550,COATS[1])-.04)<1e-9
assert reflection(1.5,550,COATS[2])<.04
assert math.isclose(resolution(13.5,.55),14.972727,rel_tol=1e-6)
data=dict(lenses={"test":{"catalog":{},"elements":[{"id":1,"nd":1.5}],
                           "surfaces":[{"medium":1,"d":2},{}]}},
          spectra={"ND":{"samples":[[400,.25],[700,.25]]}},glasses={})
args=dict(lens="test",stack=AIR,glass=BARE,external=CLEAR,coat=COATS[0],focal=50,
          aperture=2.8,height=24,mm=1,ev=0,diffusion=0)
def check(**options):
    result=bake(data,**{**args,**options})
    assert all(math.isfinite(v) and 0<=v<=1 for v in result["transmission"])
    return result
assert check()["gains"]==[1]*3
assert check(external="ND")["gains"]==[.25]*3
assert check(aperture=5.6)["gains"]==[.25]*3
assert check(focal=100)["verticalRadians"]<check()["verticalRadians"]
assert math.isclose(check(coat=COATS[1])["gains"][0],.96**2)
# Air-to-air dummy stops (prev == n == 1.0) must not lose ~9.7% under MgF2 coating.
air_data=dict(lenses={"stop":{"catalog":{},"elements":[],"surfaces":[{},{}]}},spectra={},glasses={})
air_res=bake(air_data,**{**args,"lens":"stop","coat":COATS[2]})
assert all(math.isclose(v,1.0,rel_tol=1e-9) for v in air_res["transmission"])
for value in [0,float("nan"),float("inf")]:
    try:check(focal=value)
    except ValueError:pass
    else:raise AssertionError("bad focal length accepted")
with tempfile.TemporaryDirectory() as folder:
    path=Path(folder)/"test.dvecam"
    save_profile(path,check())
    header,settings=path.read_text().split("\n",1)
    assert len(header.split())==6 and json.loads(settings)["lens"]=="test"
if len(sys.argv)>1:
    data=load(Path(sys.argv[1]))
    args.update(lens="nikon-z-58f095-noct",coat=COATS[2])
    assert abs(index(data["glasses"]["schott/N-BK7"],587.56)-1.5168)<.0001
    for lens,item in data["lenses"].items():
        f,n=defaults(item)
        assert f>0 and n>0
        check(lens=lens,stack=REAR)
    for k,group in [("response","responses"),("stack","stacks"),("glass","glasses"),("external","spectra")]:
        for name in data[group]:check(**{k:name})
        print(group,len(data[group]))
print("Forge camera passed")
