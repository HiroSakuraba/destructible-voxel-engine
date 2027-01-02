"""Repeatable Foundry compute A/B runs. Requires Python 3, NumPy and Pillow."""
import argparse
import csv
import json
import math
import os
from pathlib import Path
import re
import statistics
import subprocess
import numpy as np
from PIL import Image


def compare(reference, candidate):
    """Full-frame pixel error plus local 8x8 luminance SSIM on the active area."""
    def rgb(path):
        with Image.open(path) as im:
            return np.asarray(im.convert("RGB"), dtype=np.float64)
    a, b = rgb(reference), rgb(candidate)
    if a.shape != b.shape:
        raise ValueError("Image dimensions changed")
    h, w = a.shape[:2]
    diff = np.abs(a - b)
    # Restrict the SSIM window to the yard, excluding most of the static sky.
    def tiles(image):
        roi = image[h//8:7*h//8, w//4:3*w//4] @ np.array([.2126, .7152, .0722])
        r, c = (n//8 for n in roi.shape)
        return roi[:8*r, :8*c].reshape(r, 8, c, 8).transpose(0, 2, 1, 3).reshape(-1, 64)
    x, y = tiles(a), tiles(b)
    u, v = x.mean(1), y.mean(1)
    sigma = ((x - u[:, None]) * (y - v[:, None])).mean(1)
    ssim = (2*u*v+6.5025)/(u*u+v*v+6.5025) * (2*sigma+58.5225)/(x.var(1)+y.var(1)+58.5225)
    rms = math.sqrt((diff**2).mean())
    return dict(mae=round(float(diff.mean()), 5), peak=int(diff.max()),
                psnr_db=round(20*math.log10(255/rms), 3) if rms else "exact",
                yard_ssim=round(float(ssim.mean()), 6),
                changed_pct=round(float((diff.max(2)>0).mean()*100),4))


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("player", type=Path)
    ap.add_argument("output", type=Path)
    ap.add_argument("--adapter", default="B580")
    ap.add_argument("--size", default="960x540")
    ap.add_argument("--frames", type=int, nargs="+", default=[8, 32])
    ap.add_argument("--runs", type=int, default=1)
    ap.add_argument("--overview", action="store_true")
    args = ap.parse_args()
    out = args.output.resolve()
    out.mkdir(exist_ok=True, parents=True)
    env = dict(os.environ, DVE_VULKAN_ADAPTER=args.adapter, DVE_GPU_TIMESTAMPS="1", DVE_RENDER_AUDIT="1")
    # Each row changes only one simulation backend relative to its reference.
    cases = [
        ("reference", "cpu", "cpu", "off", "reference"),
        ("motion", "gpu", "cpu", "off", "reference"),
        ("gas", "cpu", "gpu", "off", "reference"),
        ("water_cpu", "cpu", "cpu", "cpu", "water_cpu"),
        ("water_gpu", "cpu", "cpu", "gpu", "water_cpu"),
        ("combined", "gpu", "gpu", "gpu", "water_cpu")]
    rows = []
    failed = []
    if args.runs<1:
        ap.error("At least one run is needed")
    for count in args.frames:
        if count < 6:
            ap.error("At least 6 frames are needed")
        for run in range(args.runs):
            prefix = f"{count:04}-{run:02}-"
            refs={}
            for case, motion, gas, liquid, ref in cases:
                stem = out/(prefix+case)
                flags = [str(args.player.resolve()), "--particle-lab", "--headless", "--no-audio",
                         "--quality", "reference", "--fixed-dt", "0.033333333", "--frames", str(count),
                         "--sim-audit", "--particle-sim", motion, "--gas-sim", gas, "--liquid", liquid,
                         "--render-size", args.size, "--save-dir", str(out/"saves"), "--hash",
                         "--screenshot", str(stem)+".png", "--frame-times", str(stem)+".csv"]
                if args.overview:
                    flags.append("--particle-overview")
                with stem.with_suffix(".log").open("w") as fp:
                    subprocess.run(flags, env=env, stdout=fp, stderr=subprocess.STDOUT, check=True)
                log = stem.with_suffix(".log").read_text(errors="replace")
                for marker in ["precision device="] + (["Foundry compute adapter="] if "gpu" in flags else []):
                    if not any(marker in line and args.adapter.lower() in line.lower() for line in log.splitlines()):
                        raise RuntimeError("Expected adapter missing in "+str(stem))
                times = [dict(re.findall(r"(\w+)=([\d.]+)", line)) for line in log.splitlines() if line.startswith("sim frame=")]
                with stem.with_suffix(".csv").open() as fp:
                    frames = list(csv.DictReader(fp))
                if len(times) != count or len(frames) != count or any(t["async"] != "0" for t in times):
                    raise RuntimeError("Incomplete synchronous timing set")
                def median(values, field):
                    return round(statistics.median(float(v[field]) for v in values[3:]), 5)
                if case==ref:
                    refs[case]=times
                if any(s["count"]!=t["count"] for s,t in zip(times,refs[ref])):
                    raise RuntimeError("Particle loss or emitter mismatch in "+str(stem))
                if gas=="gpu" and "MAC substeps=" not in log:
                    raise RuntimeError("Gas backend did not dispatch")
                if liquid!="off" and "water steps=" not in log:
                    raise RuntimeError("No coolant solver diagnostics")
                metrics = compare(out/(prefix+ref+".png"), stem.with_suffix(".png"))
                row = dict(case=case, frames=count, run=run, reference=ref,
                           **{k:median(times,k) for k in ("motion_ms","gas_ms","water_ms")},
                           **{k:median(frames,k) for k in ("frame_ms","gpu_ms")}, **metrics)
                row["residual_max"] = max(map(float,re.findall(r"residual=([\d.e+-]+)",log)),default=0)
                row["peak_density"] = max(map(float,re.findall(r"peakDensity=([\d.]+)",log)),default=0)
                if row["peak_density"]>1.2 or row["residual_max"]>1.e-3:
                    raise RuntimeError("Density or pressure outside the test limit")
                if metrics["yard_ssim"] < .99 or (metrics["psnr_db"]!="exact" and metrics["psnr_db"]<40):
                    failed.append(str(stem))
                rows.append(row)
                print(json.dumps(row), flush=True)
                with (out/"summary.csv").open("w",newline="") as fp:
                    writer=csv.DictWriter(fp,fieldnames=list(row))
                    writer.writeheader()
                    writer.writerows(rows)
    from foundry_report import generate
    generate(out)
    if failed:
        raise SystemExit("Image review required: "+", ".join(failed))


if __name__ == "__main__":
    main()
