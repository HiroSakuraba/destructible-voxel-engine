"""Exercise actual Foundry snapshots, light transport and Cycles EXR recovery."""
import argparse
import json
import os
import re
import subprocess
from pathlib import Path

import numpy as np
import OpenEXR


def require(ok, message):
    if not ok:
        raise RuntimeError(message)


def render(args, device, tag, mask, resume=False):
    directory = args.output / device
    directory.mkdir(parents=True, exist_ok=True)
    env = dict(os.environ, DVE_CYCLES_DEVICE=device, DVE_CYCLES_CLOUDS="0",
               DVE_CYCLES_PERSIST="1", DVE_RENDER_AUDIT="1")
    command = [str(args.player), "--renderer", "cycles", "--particle-lab", "--particle-mask", str(mask),
               "--headless", "--no-audio", "--render-size", "192x108", "--threads", "2",
               "--rtp-quality", "low", "--cycles-samples", "4", "--cycles-bounces", "3",
               "--fixed-dt", "0.033333", "--frames", "2", "--save-dir", str(directory / "save"),
               "--cycles-exr", str(directory / "f-{frame}.exr"), "--cycles-passes", "lighting,crypto",
               "--cycles-resume", "on" if resume else "off"]
    result = subprocess.run(command, env=env, capture_output=True)
    log = result.stderr + result.stdout
    (directory / (tag + ".log")).write_bytes(log)
    require(result.returncode == 0 and b"dve_player: PASS" in log, f"Render failed in {directory}/{tag}")
    require(b"Maximum number of closures exceeded" not in log, "Volume exceeded closure budget")
    require(b"cycles-stats reuse=1" in log, "Session rebuilt for particle motion")
    rows = re.findall(rb"gas=(\d+) points=(\d+)", log)
    require(len(rows) == 2 and all(int(n) > 0 and int(p) > 0 for n, p in rows), "Missing simulation")
    require(log.count(b"Cycles resumed frame") == (2 if tag == "resume" else 0), "Wrong EXR recovery")
    return directory


def inspect(directory, index):
    image = OpenEXR.File(str(directory / f"f-{index:04}.exr"), separate_channels=True)
    names = [json.loads(v) for k, v in image.header().items() if k.endswith("/manifest")]
    require(len(names) == 2 and all("Foundry particles" in m for m in names), "Particle mattes missing")
    channels = image.channels()
    rgb = {}
    for name in ("Combined", "VolumeDir", "VolumeInd", "Emit"):
        a = np.stack([channels[f"ViewLayer.{name}.{c}"].pixels for c in "RGB"]).astype(float)
        require(np.isfinite(a).all() and a.sum() > 0, f"Invalid {name} lighting")
        rgb[name] = a
    return rgb


def check(args, device):
    directory = render(args, device, "full", 63)
    first, last = (inspect(directory, i) for i in (1, 2))
    require(not np.array_equal(first["Emit"], last["Emit"]), "Frozen emission")
    require(not np.array_equal(first["VolumeDir"], last["VolumeDir"]), "Frozen volume")
    render(args, device, "resume", 63, True)
    # Keep smoke, particle counts, frame numbers and geometry unchanged.
    # Turning off combustion must invalidate both previously rendered frames.
    render(args, device, "cold", 61, True)
    cold = inspect(directory, 2)
    require(last["Emit"][0].sum() > cold["Emit"][0].sum() + 50, "No visible fire contribution")
    energy = np.array([last[name].sum() for name in ("Combined", "Emit", "VolumeDir")])
    print(device, energy)
    return energy


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--player", required=True, type=Path)
    parser.add_argument("--output", required=True, type=Path)
    parser.add_argument("--oneapi", action="store_true")
    args = parser.parse_args()
    cpu = check(args, "cpu")
    if args.oneapi:
        gpu = check(args, "oneapi")
        require(np.all(np.abs(gpu / cpu - 1) < [.06, .10, .30]), "Foundry CPU and oneAPI disagree")


if __name__ == "__main__":
    main()
