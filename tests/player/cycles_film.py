"""Exercise the Windows Cycles player and inspect its EXRs with an independent reader.

Requires OpenEXR 3.3+, numpy and Pillow. The oneAPI path is opt-in.
"""
import argparse
import json
import os
from pathlib import Path
import subprocess

import numpy as np
import OpenEXR
from PIL import Image


def require(value, message):
    if not value:
        raise RuntimeError(message)


def render(args, device, name, frames, *options):
    directory = args.output / name
    directory.mkdir(parents=True, exist_ok=True)
    project = Path(__file__).resolve().parents[2] / "assets/rainbow"
    cmd = [str(args.player), "--render-profile", "reference", "--project", str(project),
           "--headless", "--no-audio", "--fixed-dt", "0.033333", "--render-size", "160x90",
           "--frames", str(frames), "--cycles-samples", "4", "--cycles-bounces", "3",
           "--cycles-adaptive", "off", "--cycles-seed", "7", "--save-dir", str(directory / "save"),
           "--screenshot", str(directory / "preview.png"),
           "--cycles-exr", str(directory / "shot-{frame}.exr"), *options]
    env = dict(os.environ, DVE_CYCLES_DEVICE=device, DVE_CYCLES_PERSIST="1",
               DVE_CYCLES_CLOUDS="1", DVE_RENDER_AUDIT="1")
    result = subprocess.run(cmd, capture_output=True, env=env)
    log = result.stderr + result.stdout
    (directory / "player.log").write_bytes(log)
    require(result.returncode == 0 and b"dve_player: PASS" in log, f"Render failed in {directory}")
    if frames > 1:
        require(b"cycles-stats reuse=1 moved=1 " in log, "Moving scene was not reused")
    require(not list(directory.glob("*.tmp")), "Incomplete EXR publication")
    return directory


def read(directory, index, device):
    path = directory / f"shot-{index:04}.exr"
    image = OpenEXR.File(str(path), separate_channels=True)
    header = image.header()
    require(header["dve:engine"] == "Cycles " + device and header["dve:frame"] == index,
            f"Incorrect device or sequence index in {path}")
    channels = {k.removeprefix("ViewLayer."): ch.pixels for k, ch in image.channels().items()}
    for key, pixels in channels.items():
        require(pixels.shape == (90, 160) and np.isfinite(pixels).all(), f"Invalid channel {key}")
    return header, channels


def check_mattes(header, channels):
    names = {value: key[:-4] for key, value in header.items()
             if key.startswith("cryptomatte/") and key.endswith("/name")}
    for layer in ("CryptoObject", "CryptoMaterial"):
        key = names["ViewLayer." + layer]
        require(header[key + "hash"] == "MurmurHash3_32" and
                header[key + "conversion"] == "uint32_to_float32", "Invalid Cryptomatte metadata")
        manifest = json.loads(header[key + "manifest"])
        ids = set()
        for value in manifest.values():
            bits = int(value, 16)
            if ((bits >> 23) & 255) in (0, 255):
                bits ^= 1 << 23
            ids.add(bits)
        covered = set()
        for i in range(3):
            for id_channel, weight_channel in ("rg", "ba"):
                prefix = f"{layer}{i:02}."
                weight = channels[prefix + weight_channel]
                require(weight.min() >= 0 and weight.max() <= 1.001, "Invalid matte coverage")
                values = channels[prefix + id_channel].view(np.uint32)
                covered.update(np.unique(values[weight > 0]))
        require(len(covered) > 2 and covered <= ids, f"Unresolved {layer} ID")
        if layer == "CryptoObject":
            require(int(manifest["Glider.1"], 16) in covered, "Missing glider matte")


def sequence(args, gpu):
    device = "oneapi" if gpu else "cpu"
    directory = render(args, device, device, 2, "--cycles-passes", "all",
                       "--cycles-exr-precision", "float" if gpu else "half",
                       "--cycles-film-transparent", "on")
    frames = []
    for index in (1, 2):
        header, c = read(directory, index, "oneAPI" if gpu else "CPU")
        require(len(c) == 112, "Pass or component missing")
        for channel, pixels in c.items():
            precise = channel.startswith(("Depth.", "Position.", "Vector.", "Denoising Depth.", "IndexOB.", "Crypto"))
            require(pixels.dtype == (np.float32 if gpu or precise else np.float16), channel)
        check_mattes(header, c)
        for band in "RGB":
            groups = sum(c[f"Combined_{name}.{band}"].astype(float)
                         for name in ("World", "Sun", "Local", "Emission"))
            unmasked = c["Combined." + band].astype(float) + c["Env." + band]
            require(np.mean(np.abs(groups - unmasked)) < .002, f"Light groups do not sum for {band}")
        require(c["Base Color.R"].max() > .8 and c["Metallic.V"].max() > .4 and
                c["Transmission.V"].max() == 0, "Material AOVs")
        require(c["Combined.R"].max() > 1.1, "Clipped HDR highlights")
        require(c["Combined.A"].min() == 0 and c["Combined.A"].max() == 1, "Film alpha")
        require(0 < c["Depth.Z"].min() < 10 and c["Depth.Z"].max() > 65504, "Depth truncated")
        require(0 < c["Mist.Z"].min() < c["Mist.Z"].max() <= 1, "Mist range")
        for layer in ("DiffDir.R", "GlossCol.G", "Denoising Albedo.B", "Normal.Y",
                      "Position.X", "UV.U", "UV.V", "Roughness.V", "AO.R", "VolumeDir.R"):
            require(np.max(np.abs(c[layer])) > 0.001, f"Empty {layer}")
        motion = np.hypot(c["Vector.X"], c["Vector.Y"])
        if index == 2:
            glider = c["IndexOB.X"] == 1
            require(glider.sum() > 1000 and -.9 < c["Vector.X"][glider].mean() < -.4,
                    "Glider motion is missing the rigid transform")
        require(motion.max() < .001 if index == 1 else motion.max() > 1, "Wrong motion history")
        require(np.hypot(c["Vector.Z"], c["Vector.W"]).max() < .001, "Spurious forward motion")
        frames.append(c)
    with Image.open(directory / "preview.png") as preview:
        alpha = np.asarray(preview)[:, :, 3] / 255
    require(np.max(np.abs(alpha - frames[-1]["Combined.A"])) < .003, "EXR orientation or PNG alpha")
    print(f"{device} passed all layer, metadata, precision and motion checks")
    return frames


def check_sequence_controls(args, cpu):
    options = ("--cycles-passes", "all", "--cycles-film-transparent", "on")
    # Replay the first simulation step to initialize the camera and object poses,
    # but trace and publish only the second frame.
    chunk = render(args, "cpu", "chunk", 2, *options, "--cycles-frame-start", "2")
    require(not (chunk / "shot-0001.exr").exists(), "Pre-roll published a frame")
    _, part = read(chunk, 2, "CPU")
    for name in ("Combined.R", "IndexOB.X", "Vector.X", "Vector.Y"):
        require(np.mean(np.abs(part[name].astype(float)-cpu[1][name])) < .001, f"Range mismatch {name}")

    path = args.output / "cpu"
    timestamps = [(path / f"shot-{i:04}.exr").stat().st_mtime_ns for i in (1, 2)]
    render(args, "cpu", "cpu", 2, *options, "--cycles-resume", "on")
    log = (path / "player.log").read_bytes()
    require(log.count(b"Cycles resumed frame ") == 2, "Matching sequence was traced again")
    require(timestamps == [(path / f"shot-{i:04}.exr").stat().st_mtime_ns for i in (1, 2)],
            "Resume modified an existing frame")
    with Image.open(path / "preview.png") as im:
        require(np.max(np.abs(np.asarray(im)[:, :, 3]/255 - cpu[1]["Combined.A"])) < .003,
                "Restored preview orientation or alpha")

    # A separate fixture contains one complete frame and one truncated file.
    broken = args.output / "interrupted"
    broken.mkdir(parents=True, exist_ok=True)
    for i in (1, 2):
        source = path / f"shot-{i:04}.exr"
        data = source.read_bytes()
        (broken / source.name).write_bytes(data if i == 1 else data[:len(data)//2])
    render(args, "cpu", "interrupted", 2, *options, "--cycles-resume", "on")
    log = (broken / "player.log").read_bytes()
    require(b"Cycles resumed frame 1 " in log and b"Cycles resumed frame 2 " not in log,
            "Truncated file incorrectly reused")
    _, repaired = read(broken, 2, "CPU")
    require(np.allclose(repaired["Vector.X"], cpu[1]["Vector.X"], atol=.001),
            "Broken history across resumed and rendered frames")
    render(args, "cpu", "interrupted", 2, *options, "--cycles-resume", "on", "--cycles-mist-depth", "50")
    require(b"Cycles resumed frame " not in (broken / "player.log").read_bytes(), "Stale mist pass reused")
    _, modified = read(broken, 2, "CPU")
    require(modified["Mist.Z"].mean() > repaired["Mist.Z"].mean(), "Changed mist depth ignored")
    print("Frame range, resume, truncated-file recovery and cache invalidation passed")


def check_shutter(args, sharp):
    options = ("--cycles-passes", "all", "--cycles-film-transparent", "on",
               "--cycles-rolling-shutter", ".25", "--cycles-shutter", "270")
    path = render(args, "cpu", "motion", 2, *options)
    header, blurred = read(path, 2, "CPU")
    require(header["dve:shutterDegrees"] == 270 and header["dve:rollingFraction"] == .25,
            "Missing exposure metadata")
    require(set(blurred) == set(sharp) - {f"Vector.{s}" for s in "XYZW"},
            "Only Vector should be unavailable during exposure")
    require(np.mean(np.abs(blurred["Combined.A"] - sharp["Combined.A"])) > .0001,
            "No change to the moving silhouette")
    if args.oneapi:
        gpu = render(args, "oneapi", "motion-gpu", 2, *options)
        _, other = read(gpu, 2, "oneAPI")
        for key in ("Combined.R", "Combined.G", "Combined.B", "Combined.A", "CryptoObject00.g"):
            delta = np.abs(blurred[key].astype(float) - other[key]).mean()
            require(delta < .01, f"Blurred CPU/oneAPI mismatch for {key} ({delta})")
    chunk = render(args, "cpu", "motion-chunk", 2, *options, "--cycles-frame-start", "2")
    _, other = read(chunk, 2, "CPU")
    for key in ("Combined.R", "Combined.A", "IndexOB.X"):
        require(np.mean(np.abs(blurred[key].astype(float)-other[key])) < .001,
                f"Missing shutter history after pre-roll for {key}")
    render(args, "cpu", "motion", 2, *options, "--cycles-resume", "on")
    require((path / "player.log").read_bytes().count(b"Cycles resumed frame ") == 2,
            "Unchanged shutter was not resumed")
    render(args, "cpu", "motion", 2, *options[:-1], "90", "--cycles-resume", "on")
    require(b"Cycles resumed frame " not in (path / "player.log").read_bytes(), "Stale shutter reused")
    print("Shutter, scan, motion history, channel availability and recovery passed")


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--player", type=Path, required=True)
    parser.add_argument("--output", type=Path, required=True)
    parser.add_argument("--oneapi", action="store_true")
    args = parser.parse_args()
    cpu = sequence(args, False)
    if args.oneapi:
        gpu = sequence(args, True)
        for a, b in zip(cpu, gpu):
            for k in ("Combined.R", "Combined.G", "Combined.B", "Combined.A", "Normal.X",
                      "Mist.Z", "Denoising Albedo.G", "CryptoObject00.g", "CryptoMaterial00.g",
                      "Vector.X", "Vector.Y", "DiffDir.R", "GlossCol.R"):
                delta = np.mean(np.abs(a[k].astype(float) - b[k]))
                require(delta < .01, f"{k}: CPU/oneAPI mean difference {delta}")
            require(np.mean(a["IndexOB.X"] != b["IndexOB.X"]) < .002, "CPU/oneAPI object mismatch")
        print("CPU and oneAPI frame comparison passed")
    check_sequence_controls(args, cpu)
    check_shutter(args, cpu[-1])
    # Auxiliary passes must not move the geometry. Display exposure must
    # not be baked into Combined. Compare with a beauty-only sequence.
    directory = render(args, "cpu", "beauty", 2, "--cycles-film-transparent", "on",
                       "--exposure", "3", "--cycles-exr-precision", "float")
    _, beauty = read(directory, 2, "CPU")
    require(set(beauty) == {f"Combined.{s}" for s in "RGBA"}, "Unexpected beauty channels")
    for name in beauty:
        require(np.abs(cpu[-1][name].astype(float) - beauty[name]).mean() < .01,
                f"Auxiliary passes or exposure changed {name}")
    directory = render(args, "cpu", "shadow", 1, "--cycles-shadow-catcher", "lane",
                       "--cycles-film-transparent", "on")
    _, shadow = read(directory, 1, "CPU")
    require(shadow["Shadow Catcher.R"].std(dtype=float) > .01 and
            shadow["Shadow Catcher Matte.A"].mean() < cpu[0]["Combined.A"].mean() - .1,
            "Track was not removed by the shadow catcher")
    directory = render(args, "cpu", "denoised", 1, "--cycles-passes", "all", "--denoise", "intel")
    _, denoised = read(directory, 1, "CPU")
    require(np.mean(np.abs(denoised["Combined.R"] - denoised["Noisy Image.R"])) > .001,
            "No distinct raw pass with OIDN")
    require(denoised["Combined.A"].min() == 1, "Opaque film unexpectedly transparent")
    print("Beauty, exposure, shadow catcher and OIDN comparisons passed")


if __name__ == "__main__":
    main()
