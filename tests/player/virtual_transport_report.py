"""Compare every measured DVE virtual transport frame and summarize warm timings."""
import csv
import json
import sys
from pathlib import Path
import statistics as st

NAMES = {0: "Baseline", 1: "Planar meshlet LOD", 2: "Incremental BLAS", 4: "Voxel surface pages",
         8: "Texture pages", 16: "Ray-driven geometry pages", 32: "Cloud lattice cache",
         60: "Fixed cache partitions", 64: "Shared cache budget", 127: "All enabled"}


def capture(folder, scene, frame):
    data = (folder / f"{scene}{frame}.ppm").read_bytes()
    header = b"P6\n384 216\n255\n"
    if len(data) != len(header) + 384 * 216 * 3 or not data.startswith(header):
        raise ValueError(f"Invalid capture {folder} {scene} {frame}")
    return data[len(header):]


def measure(folder, scene, reference):
    with (folder / "frames.csv").open() as stream:
        rows = [r for r in csv.DictReader(stream) if r["scene"] == scene and int(r["frame"]) >= 0]
    if [int(r["frame"]) for r in rows] != list(range(18)):
        raise ValueError(f"Incomplete run {folder}")
    peak, mean, changed = 0, 0.0, 0
    for i, original in enumerate(reference):
        trial = capture(folder, scene, i)
        if trial == original:
            continue
        diff = [abs(x-y) for x,y in zip(original, trial)]
        peak = max(peak, max(diff))
        mean = max(mean, sum(diff)/len(diff))
        changed += sum(1 for n in range(0,len(diff),3) if any(diff[n:n+3]))
    wall = [float(r["wall_ms"]) for r in rows]
    gpu = [float(r["effects_ms"]) for r in rows]
    return dict(wall=st.median(wall), gpu=st.median(gpu), edit=st.median(wall[::3]),
                peak=peak, max_mean=mean, changed=changed)


def analyze(root):
    trials = len(list(root.glob("r*-end")))
    if not trials:
        raise ValueError("Missing completed rounds")
    summary, runs = [], {}
    for scene in ("polygons", "voxels"):
        ref = [capture(root/"ref", scene, i) for i in range(18)]
        for mode, name in NAMES.items():
            series = []
            for i in range(1, trials+1):
                for suffix in ([0, "end"] if mode == 0 else [mode]):
                    tag = f"r{i}-{suffix}"
                    sample = measure(root/tag, scene, ref)
                    runs[f"{tag}/{scene}"] = sample
                    series.append(sample)
            metrics = {k: st.median(s[k] for s in series) for k in ("wall", "gpu", "edit")}
            baseline = next((r for r in summary if r["scene"] == scene and r["mode"] == (60 if mode == 64 else 0)), metrics)
            peak = max(r["peak"] for r in series)
            mae = max(r["max_mean"] for r in series)
            entry = dict(scene=scene, mode=mode, name=name, **metrics,
                         saved=100*(1-metrics["wall"]/baseline["wall"]),
                         edit_saved=100*(1-metrics["edit"]/baseline["edit"]),
                         peak=peak, worst_mean=mae, passed=peak<=1 and mae<=0.05,
                         changed=sum(r["changed"] for r in series))
            summary.append(entry)
            print(scene, mode, *(round(entry[k],3) for k in ("wall","gpu","edit","saved","edit_saved","peak")), entry["passed"])
    with (root/"results.csv").open("w",newline="") as f:
        writer = csv.DictWriter(f, fieldnames=summary[0].keys())
        writer.writeheader()
        writer.writerows(summary)
    (root/"trials.json").write_text(json.dumps(runs, indent=2))
    return all(r["passed"] for r in summary)


if __name__ == "__main__":
    sys.exit(0 if analyze(Path(sys.argv[1])) else 1)
