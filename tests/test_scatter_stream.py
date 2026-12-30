"""Vulkan integration test. Run with the path to the built dve_player."""
import json
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile


def check(player):
    with tempfile.TemporaryDirectory() as work:
        project = Path(work) / "Ground"
        shutil.copytree(Path(__file__).resolve().parents[1] / "examples/ground_starter", project)
        script = project / "walk.lua"
        script.write_text('world.ground_instance("Stone.dmesh",0,0.1,0,0,1)\n')
        # Exercise a partial mask word, plus visible bits at both word boundaries.
        places = [dict(id=i+1, shape="Grass", q_xyzw=[0,0,0,1], scale=[1,1,1], tint=[1,1,1],
                       p=[i*.01 if i in (0,31,32,64) else 500+i,.1,0]) for i in range(65)]
        manifest = project / "scatter.json"
        def run(name, args, expected, frames=12):
            target = project / (name+".png")
            cmd = [str(player),"--project",str(project),"--placements",str(manifest),
                   "--renderer","vulkan","--quality","fast","--ao","off","--headless",
                   "--render-size","480x270","--frames",str(frames),"--fixed-dt","0.033",
                   "--save-dir",str(project/"saves"),"--screenshot",str(target)] + args
            result = subprocess.run(cmd,capture_output=True,text=True,timeout=180)
            log = result.stdout + result.stderr
            assert not result.returncode and expected in log, log[-2000:]
            print(name, expected, flush=True)
            return target.read_bytes()
        def write():
            manifest.write_text(json.dumps(dict(version=1,units="m",up="Y",instances=places)))
        write()
        # Compare identical frames with the 61 far-away entries physically removed.
        vr = run("vr",["--scatter-vr"],"scatter_resident=5 of 66 gpu_mask=1")
        near = run("near",["--scatter-range","15"],"scatter_resident=5 of 66 gpu_mask=1")
        places[-2]["p"] = [.2,10,12]
        write()
        run("rear",["--scatter-range","20"],"scatter_resident=5 of 66 gpu_mask=1")
        run("turn",["--scatter-vr","--scatter-range","20"],"scatter_resident=6 of 66 gpu_mask=1")
        places[-2]["p"] = [500,.1,0]
        places[:] = [e for e in places if e["p"][0] < 1]
        write()
        baseline = run("reference",[],"scatter_resident=5 of 5 gpu_mask=0")
        assert vr == near == baseline, "visible frame changed"
        script.write_text(script.read_text()+"""
local n=0
world.on_tick(function()
    n=n+1
    if n==5 then
        world.ground_clear()
        assert(world.ground_instance("Stone.dmesh",0,0.1,-1.75,0,1))
    end
end)
""")
        run("replaced",["--scatter-vr","--scatter-range","3.5"],"scatter_resident=4 of 5 gpu_mask=1")


if __name__ == "__main__":
    check(Path(sys.argv[1]).resolve())
