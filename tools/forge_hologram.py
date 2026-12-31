"""Phase-only Fourier holograms and DVE live slides. Linear RGB throughout."""
from pathlib import Path
import json

import numpy as np
from PIL import Image, ImageDraw, ImageOps
from scipy.fft import fft2, fftshift, ifft2, ifftshift
from scipy.ndimage import affine_transform


def demo(side=256):
    """Three primary rings with a white diamond to check registration."""
    im = Image.new("RGB", (512, 512))
    draw = ImageDraw.Draw(im)
    for x, y, color in [(256, 169, "#ff5230"), (183, 301, "#35ffb1"), (329, 301, "#366aff")]:
        draw.ellipse((x-103, y-103, x+103, y+103), outline=color, width=19)
    draw.polygon([(256, 200), (287, 251), (256, 302), (225, 251)], fill="white")
    return linear_image(im, side)


def linear_image(image, side=256):
    image = ImageOps.exif_transpose(image).convert("RGBA")
    bg = Image.new("RGB", image.size)
    bg.paste(image, mask=image.getchannel("A"))
    image = ImageOps.pad(bg, (side, side), method=Image.Resampling.LANCZOS)
    v = np.asarray(image, dtype=float)/255
    return np.where(v <= .04045, v/12.92, ((v+.055)/1.055)**2.4)


def preview(rgb):
    v = np.clip(rgb, 0, 1)
    srgb = np.where(v <= .0031308, v*12.92, 1.055*v**(1/2.4)-.055)
    return Image.fromarray(np.rint(srgb*255).astype(np.uint8))


def zoom(a, ratio):
    # The Fourier origin is the central sample, not the gap between pixels.
    c = a.shape[0]//2
    return affine_transform(a, np.eye(2)*ratio, offset=c*(1-ratio),
                            order=1, mode="constant")


def replay(codes):
    pupil = np.exp(2j*np.pi*codes/256)
    return np.abs(fftshift(fft2(ifftshift(pupil), norm="ortho")))**2


def solve_plane(intensity, iterations, seed):
    """Gerchberg-Saxton with quantized replay and best-iterate retention."""
    power = float(intensity.mean())
    if power == 0:
        return np.zeros_like(intensity, dtype=np.uint8), dict(power=0, initial=0, error=0)
    goal = np.sqrt(intensity/power)
    rng = np.random.default_rng(seed)
    phase = rng.uniform(-np.pi, np.pi, goal.shape)
    best_error = np.inf
    for step in range(iterations+1):
        pupil = fftshift(ifft2(ifftshift(goal*np.exp(1j*phase)), norm="ortho"))
        codes = (np.rint(np.angle(pupil)*(256/(2*np.pi))) % 256).astype(np.uint8)
        field = fftshift(fft2(ifftshift(np.exp(2j*np.pi*codes/256)), norm="ortho"))
        error = float(np.sqrt(np.mean((np.abs(field)-goal)**2)))
        if step == 0:
            initial = error
        if error < best_error:
            best, best_error = codes, error
        phase = np.angle(field)
    return best, dict(power=power, initial=initial, error=best_error)


def solve(target, rgb=True, iterations=24, focal_mm=50, pitch_um=8, nm=532):
    """Independent sequential exposures, registered to the narrowest field."""
    n = len(target)
    if (target.shape != (n, n, 3) or not 16 <= n <= 1024 or not np.isfinite(target).all()
            or target.min() < 0 or target.max() <= 0):
        raise ValueError("Use a non-black square RGB target between 16 and 1024 pixels")
    if not (1 <= iterations <= 200 and 1 <= focal_mm <= 5000 and 1 <= pitch_um <= 100
            and 380 <= nm <= 780):
        raise ValueError("Check iterations, focal length, pitch and wavelength")
    waves = (638, 532, 450) if rgb else (nm,)
    fields = [target[:, :, i] for i in range(3)] if rgb else [target @ [.2126, .7152, .0722]]
    masks, replayed, stats = {}, [], []
    for wave, plane in zip(waves, fields):
        ratio = wave/min(waves)
        native = zoom(plane, ratio)
        mask, info = solve_plane(native, iterations, wave)
        masks[wave] = mask
        info.update(nm=wave, native_pixel_um=focal_mm*wave/(pitch_um*n))
        stats.append(info)
        replayed.append(zoom(replay(mask)*info["power"], 1/ratio))
    result = np.stack(replayed if rgb else replayed*3, axis=-1)
    meta = dict(model="Fourier, sequential" if rgb else "Fourier, monochrome luminance",
                pitch_um=pitch_um, focal_mm=focal_mm, iterations=iterations,
                field_mm=focal_mm*min(waves)/1000/pitch_um, channels=stats,
                phase_radians_per_code=2*np.pi/256, side=n)
    return masks, result, meta


# The Prism Gallery uses Z-up. The default light points down onto its stage.
POSE = (1.2, 0, -.1, 0, 0, -1, 0, 1, 0, 40, 1800, 8)


def write_slide(path, rgb, pose=POSE, side=64):
    if not (2 <= side <= 256 and len(pose) == 12 and np.isfinite(pose).all()
            and 1 <= pose[9] <= 150 and 0 <= pose[10] <= 10000 and .01 < pose[11] <= 10000
            and np.linalg.norm(np.cross(pose[3:6], pose[6:9])) > 1e-5):
        raise ValueError("Check projector pose, FOV, power and range")
    pixels = [np.asarray(Image.fromarray(p.astype("f")).resize(
        (side, side), Image.Resampling.BOX)) for p in np.moveaxis(rgb, -1, 0)]
    frame = np.clip(np.stack(pixels, axis=-1), 0, 1)
    with Path(path).open("w", encoding="ascii") as out:
        print("DVE_PROJECTOR_1", side, *pose, file=out)
        np.savetxt(out, frame.reshape(-1, 3), fmt="%.7g")


def export(folder, target, solution, pose=POSE, side=64):
    folder = Path(folder)
    folder.mkdir(parents=True, exist_ok=True)
    masks, result, meta = solution
    for wave, codes in masks.items():
        Image.fromarray(codes).save(folder/f"phase-{wave}.png")
    preview(target).save(folder/"target.png")
    preview(result).save(folder/"reconstruction.png")
    (folder/"job.json").write_text(json.dumps(meta, indent=2), encoding="utf8")
    slide = folder/"projection.dveproj"
    write_slide(slide, result, pose, side)
    return slide


def gallery_args(player, slide):
    root = Path(__file__).resolve().parents[1]
    return [str(player), "--project", str(root/"tests/data/prism_gallery"),
            "--prism-gallery", "--renderer", "vulkan", "--quality", "fast",
            "--ao", "off", "--exposure", ".24", "--render-size", "960x540",
            "--caustics", "realtime", "--projector", str(slide),
            "--save-dir", str(slide.parent/"save")]
