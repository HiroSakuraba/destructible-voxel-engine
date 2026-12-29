"""Export a Stream Geometry point dump before Copy to Points expands it."""
import argparse
import json
import math
from pathlib import Path
import re


def alignment(normal):
    """Shortest rotation from local +Y to a Stream point normal, in XYZW order."""
    length = math.hypot(*normal)
    if length < 1e-12:
        return [0, 0, 0, 1]
    x, y, z = (v / length for v in normal)
    if y >= 1 - 1e-7:
        return [0, 0, 0, 1]
    if y <= -1 + 1e-7:
        return [0, 0, 1, 0]
    q = [z, 0, -x, 1 + y]
    norm = math.hypot(*q)
    return [v / norm for v in q]


def export(points, shapes, seed, scale, align=True, use_pscale=True):
    positions = points["positions"]
    count = len(positions)
    if count > 100000 or not shapes or any(not re.fullmatch(r"[A-Za-z0-9_-]{1,128}", s) for s in shapes):
        raise ValueError("Invalid prototype names or point count")
    if not 0 <= seed <= 0xffffffff or not math.isfinite(scale) or scale <= 0:
        raise ValueError("Expected a 32-bit seed and a positive scale")
    for key in ("normals", "colors", "pscale"):
        if len(points[key]) != count:
            raise ValueError(f"{key} must contain one value per point")
    instances = []
    for i, pos in enumerate(positions):
        normal, tint = points["normals"][i], points["colors"][i]
        if any(len(v) != 3 or not all(map(math.isfinite, v)) for v in (pos, normal, tint)):
            raise ValueError(f"Invalid point {i}")
        size = scale * (points["pscale"][i] if use_pscale else 1)
        if not 0.0001 <= size <= 1e6 or min(tint) < 0:
            raise ValueError(f"Invalid scale or tint at point {i}")
        instances.append({"id": i + 1, "shape": shapes[i % len(shapes)], "p": pos,
                          "q_xyzw": alignment(normal) if align else [0, 0, 0, 1],
                          "scale": [size] * 3, "tint": tint})
    return {"version": 1, "units": "m", "up": "Y", "seed": seed, "instances": instances}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("points", type=Path, help="Stream Geometry JSON from the target input")
    parser.add_argument("output", type=Path)
    parser.add_argument("--shape", action="append", required=True, help="dmesh stem, repeat for a library")
    parser.add_argument("--seed", type=int, default=42, help="source scatter seed for reproducibility")
    parser.add_argument("--scale", type=float, default=1)
    parser.add_argument("--no-align", action="store_true")
    parser.add_argument("--ignore-pscale", action="store_true")
    args = parser.parse_args()
    points = json.loads(args.points.read_text(encoding="utf-8"))
    result = export(points, args.shape, args.seed, args.scale, not args.no_align, not args.ignore_pscale)
    args.output.write_text(json.dumps(result, allow_nan=False, separators=(",", ":")), encoding="utf-8")
    print(f"{len(result['instances'])} placements, {len(set(args.shape))} prototypes")


if __name__ == "__main__":
    main()
