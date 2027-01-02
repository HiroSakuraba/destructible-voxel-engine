"""Shared world regression for the Windows player with optional rendering SDKs."""
import argparse
import os
from pathlib import Path
import shutil
import subprocess

import numpy as np
import OpenEXR
from PIL import Image


def require(condition, why):
    if not condition:
        raise RuntimeError(why)


def panorama(root):
    # One RGBE exposure for all pixels gives exactly the same values in EXR.
    # The glider camera sees blue at -Z. The opposite hemisphere is red.
    h, w = 64, 128
    y, x = np.mgrid[:h, :w]
    theta = (y + .5) * np.pi / h
    phi = ((x + .5) / w - .5) * 2 * np.pi
    z = np.sin(theta) * np.sin(phi)
    red = 4 + 92 * np.maximum(z, 0)
    green = 4 + 42 * np.maximum(np.cos(theta), 0)
    blue = 4 + 92 * np.maximum(-z, 0)
    rgb = np.stack([red, green, blue], axis=-1).astype(np.uint8)
    # Bright emitter above the camera, outside the primary field of view.
    rgb[6:12, 25:39, :] = 244
    with (root / "sky map.hdr").open("wb") as out:
        out.write(b"#?RADIANCE\nFORMAT=32-bit_rle_rgbe\n\n-Y 64 +X 128\n")
        for row in rgb:
            out.write(bytes([2, 2, 0, w]))
            for channel in row.T:
                out.write(bytes([w]) + channel.tobytes())
            out.write(bytes([192, 129, 192, 129]))
    channels = {k: np.ascontiguousarray(rgb[:, :, i], dtype=np.float32) / 128
                for i, k in enumerate("RGB")}
    OpenEXR.File({}, channels).write(str(root / "sky.exr"))
    (root / "world.dveworld").write_text('DVE_WORLD 1 "sky map.hdr" 1 0 off\n', encoding="utf-8")


def render(args, name, backend, *extra, pak=False):
    folder = args.output / name
    folder.mkdir(exist_ok=True)
    renderer = "cycles" if backend.startswith("cycles") else "vulkan" if backend == "xess" else backend
    source = ["--pak", str(args.output / "project.dvepak")] if pak else ["--project", str(args.project)]
    cmd = [str(args.player), *source, "--renderer", renderer, "--no-script", "--headless",
           "--no-audio", "--frames", "1", "--render-size", "192x108", "--fixed-dt", ".033333",
           "--save-dir", str(folder / "save"), "--screenshot", str(folder / "view.png")]
    if backend == "xess":
        cmd += ["--xess", "quality"]
    if renderer == "cycles":
        cmd += ["--cycles-exr", str(folder / "view.exr"), "--cycles-passes", "groups,data",
                "--cycles-samples", "8", "--cycles-adaptive", "off", "--cycles-bounces", "3"]
    env = dict(os.environ, DVE_CYCLES_DEVICE="oneapi" if backend.endswith("oneapi") else "cpu")
    result = subprocess.run(cmd + list(extra), capture_output=True, env=env)
    log = result.stdout + result.stderr
    (folder / "player.log").write_bytes(log)
    require(result.returncode == 0 and b"dve_player: PASS" in log and b"HDR world 128x64 sun=off" in log
            and b"VUID-" not in log and b"dve vulkan error" not in log, f"Failed render in {folder}")
    with Image.open(folder / "view.png") as image:
        return np.array(image.convert("RGB"), dtype=float)


def layers(folder):
    exr = OpenEXR.File(str(folder / "view.exr"), separate_channels=True)
    return {k.removeprefix("ViewLayer."): v.pixels.astype(float) for k, v in exr.channels().items()}


def invalid_worlds(args):
    def reject(marker, *options):
        cmd = [str(args.player), "--project", str(args.project), "--renderer", "cpu",
               "--no-script", "--headless", "--no-audio", "--frames", "1",
               "--save-dir", str(args.output / "invalid-save"), *options]
        result = subprocess.run(cmd, capture_output=True)
        require(result.returncode != 0 and marker in result.stderr,
                f"Missing error for {options} ({result.stderr[:180]!r})")

    reject(b"cannot be negative", "--hdri-strength", "-1")
    reject(b"finite number", "--hdri-rotation", "nan")
    reject(b"Choose --sky", "--hdri-sun", "off", "--sky", "physical")
    broken = args.output / "invalid.hdr"
    broken.write_bytes(b"#?RADIANCE\nFORMAT=32-bit_rle_rgbe\n\n-Y 2 +X 8\n")
    reject(b"Truncated Radiance HDR", "--hdri", str(broken))
    # Even a real file adjacent to the project cannot be read via a content path.
    config = args.project / "world.dveworld"
    valid = config.read_bytes()
    try:
        config.write_text('DVE_WORLD 1 "../invalid.hdr" 1 0 on', encoding="utf-8")
        reject(b"Cannot read panorama from game content")
        config.write_text('DVE_WORLD 1 "sky map.hdr" -1 0 off', encoding="utf-8")
        reject(b"Expected DVE_WORLD")
    finally:
        config.write_bytes(valid)


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--player", type=Path, required=True)
    parser.add_argument("--pack", type=Path, required=True)
    parser.add_argument("--output", type=Path, required=True)
    args = parser.parse_args()
    args.project = args.output / "project"
    source = Path(__file__).resolve().parents[2] / "assets/rainbow"
    shutil.copytree(source, args.project, dirs_exist_ok=True)
    panorama(args.project)
    invalid_worlds(args)
    subprocess.run([str(args.pack), str(args.project), str(args.output / "project.dvepak"), "--all"], check=True)
    wings = {}
    for backend in ("cpu", "vulkan", "xess", "raysynapse", "cycles-cpu", "cycles-oneapi"):
        front = render(args, backend, backend)
        back = render(args, backend + "-back", backend, "--hdri-rotation", "180")
        a = front[8:22, 64:128].mean(axis=(0, 1))
        b = back[8:22, 64:128].mean(axis=(0, 1))
        print(backend, "front", a, "back", b, flush=True)
        require(a[2] > a[0] + 50 and b[0] > b[2] + 50, f"{backend} panorama orientation")
        # A matte patch inside the left wing is fully covered on all paths.
        # Its illumination must rotate even if the background itself is correct.
        patches = np.array([p[84:89, 55:68].mean(axis=(0, 1)) for p in (front, back)])
        wings[backend] = patches
        require(patches[0, 2] - patches[0, 0] > 5 and patches[1, 0] - patches[1, 2] > 5,
                f"{backend} reflected environment did not turn")
        if backend == "cpu":
            packed = render(args, "packed", backend, pak=True)
            require(np.abs(front - packed).mean() < 1, "Pak lost world")
        if backend == "cycles-cpu":
            exr = render(args, "exr", backend, "--hdri", str(args.project / "sky.exr"),
                         "--hdri-sun", "off")
            require(np.abs(exr - front).mean() < .1, "RGBE and EXR colour mismatch")
            dark = render(args, "dark", backend, "--hdri-strength", "0")
            require(dark[:20].max() < 2, "Zero strength world is still visible")

    for name, patches in wings.items():
        delta = np.abs(patches - wings["cycles-cpu"]).mean()
        print(name, "wing RGB mean absolute difference from Cycles", round(delta, 2))
        require(delta < 16, f"{name} wing illumination differs from Cycles by {delta}")
    cpu, gpu = [layers(args.output / ("cycles-" + dev)) for dev in ("cpu", "oneapi")]
    obj = cpu["IndexOB.X"] > 0
    require(obj.sum() > 100, "Missing glider")
    for k in "RGB":
        for key in ("Combined." + k, "Combined_World." + k):
            require(np.abs(cpu[key]-gpu[key]).mean() < .01, "Device mismatch for " + key)
    for device in (cpu, gpu):
        light = device["Combined_World.B"]
        require(light[obj].mean() > .01 and light[~obj].mean() > .3, "Missing world illumination")
    print("Shared world, pak, HDR and EXR inputs, rotation, lighting and device checks passed")


if __name__ == "__main__":
    main()
