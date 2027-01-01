"""File outputs for Forge inverse designs. Exports never overwrite an earlier run."""

import html
import json
import subprocess
import tempfile
from dataclasses import asdict
from pathlib import Path

import numpy as np
from forge_inverse import SHADOWS, gray, project, sun
from PIL import Image
from skimage.measure import find_contours, marching_cubes

OPTIONS = (
    "Mask PNG",
    "Polygon DMESH",
    "Voxel DVOX",
    "Height PNG",
    "SVG contours",
    "STL",
    "Simulation PNG",
)


def picture(a):
    return Image.fromarray(np.rint(np.clip(a, 0, 1) * 255).astype("uint8"))


def errors(t, p, threshold):
    target = gray(t) >= threshold
    pred = gray(p) >= threshold
    color = np.empty((*target.shape, 3), np.uint8)
    color[:] = [15, 24, 35]
    color[target & pred] = [63, 118, 113]
    color[target & ~pred] = [255, 111, 83]
    color[pred & ~target] = [95, 202, 255]
    return Image.fromarray(color)


def svg(path, mask, width):
    # Pixel boundary coordinates, including holes. Contours around the solid.
    paths = []
    for contour in find_contours(np.pad(mask.astype(float), 1), 0.5):
        paths.append(
            "M" + " L".join(f"{x - 0.5:g},{y - 0.5:g}" for y, x in contour[:-1]) + " Z"
        )
    n = len(mask)
    path.write_text(
        f'<svg xmlns="http://www.w3.org/2000/svg" width="{width}mm" height="{width}mm" '
        f'viewBox="0 0 {n} {n}"><path fill-rule="evenodd" d="{" ".join(paths)}"/></svg>',
        "utf8",
    )


def print_shell(path, volume, pitch, depth=None):
    # A padded isosurface avoids open edges and greedy-quad T junctions.
    points, faces, _, _ = marching_cubes(
        np.pad(volume, 1).astype("f"), 0.5, allow_degenerate=False
    )
    points = (points[:, [2, 1, 0]] - 0.5) * pitch
    points[:, 1] = len(volume) * pitch - points[:, 1]
    if depth is not None:
        points[:, 2] *= depth / points[:, 2].max()
    a, b, c = points[faces].transpose(1, 0, 2)
    normals = np.cross(b - a, c - a)
    if np.einsum("ij,ij->", a, normals) < 0:
        b, c = c, b
        normals = -normals
    sizes = np.linalg.norm(normals, axis=1)
    if not np.all(sizes > 0):
        raise ValueError("Degenerate STL. Change grid resolution.")
    rows = np.zeros(len(a), dtype=[("coords", "<f4", (4, 3)), ("attr", "<u2")])
    rows["coords"][:] = np.stack([normals / sizes[:, None], a, b, c], axis=1)
    with path.open("wb") as f:
        f.write(b"DVE Forge | mm | Z up".ljust(80, b" "))
        f.write(len(a).to_bytes(4, "little"))
        f.write(rows.tobytes())


def geometry(folder, s, r, exe, choices):
    polygon, voxel, stl = [OPTIONS[i] in choices for i in (1, 2, 5)]
    relief = s.mode == "Engraved relief"
    if not (polygon or voxel or stl):
        return
    if not r["volume"].any():
        raise ValueError("Empty geometry. Export images only or change the targets.")
    if stl and not relief:
        print_shell(
            folder / "design.stl",
            r["volume"],
            s.width / r["n"],
            None if s.mode in SHADOWS else s.depth,
        )
    if polygon or voxel or (stl and relief):
        if not exe.is_file() and exe.suffix == "" and exe.with_suffix(".exe").is_file():
            exe = exe.with_suffix(".exe")
        if not exe.is_file():
            raise ValueError(
                "Build dve_inverse_export beside dve_optics for native geometry."
            )
        with tempfile.TemporaryDirectory(dir=folder) as tmp:
            path = Path(tmp)
            if voxel or (polygon and not relief):
                r["volume"].astype("uint8").tofile(path / "solid.raw")
            with (path / "geometry.txt").open("w") as f:
                print(
                    r["n"],
                    s.width,
                    int(polygon),
                    int(voxel),
                    int(relief),
                    int(stl and relief),
                    file=f,
                )
                if relief:
                    np.savetxt(f, r["height"], fmt="%.9g")
            p = subprocess.run(
                [str(exe.resolve())],
                cwd=tmp,
                capture_output=True,
                check=False,
                timeout=180,
                creationflags=getattr(subprocess, "CREATE_NO_WINDOW", 0),
            )
            if p.returncode:
                raise ValueError(
                    p.stderr.decode(errors="replace") or "Native export failed"
                )
            for file in path.glob("design.*"):
                file.rename(folder / file.name)


def daylight(s, r):
    """Pack predictions in one filmstrip for offline review without a server."""
    n = r["n"]
    strip = Image.new("L", (33 * n, n), 0)
    for k in range(33):
        try:
            pose = sun(8 + k / 4, s.latitude, s.declination)
        except ValueError:
            return ""
        frame = picture(project(r["volume"], pose, s))
        strip.paste(frame, (k * n, 0))
    import base64
    from io import BytesIO

    stream = BytesIO()
    strip.save(stream, format="PNG")
    encoded = base64.b64encode(stream.getvalue()).decode()
    return f"""<section><h2>Local solar time &nbsp; <output id="clock">08:00</output></h2>
    <div style="overflow:hidden;width:300px"><img id="strip" alt="Shadow sweep"
    style="width:3300%;display:block;filter:invert(1)" src="data:image/png;base64,{encoded}"></div>
    <input aria-label="Local solar time" style="width:300px" type="range" min="0" max="32" value="0"
    oninput="document.getElementById('strip').style.marginLeft=(-100*this.value)+'%';
    document.getElementById('clock').textContent=String(8+Math.floor(this.value/4)).padStart(2,'0')+':'+String(15*(this.value%4)).padStart(2,'0')">
    <p>08:00 to 16:00 in 15-minute steps. Each screen faces the sun at {s.latitude:g}&deg; latitude and {s.declination:g}&deg; declination.</p></section>"""


def export(parent, s, r, exe, choices=OPTIONS):
    if not choices:
        raise ValueError("Select at least one output.")
    parent.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=parent, prefix=".forge-") as temp:
        folder = Path(temp) / "result"
        folder.mkdir()
        geometry(folder, s, r, exe, choices)
        if OPTIONS[0] in choices:
            picture(r["mask"]).save(folder / "mask.png")
        if OPTIONS[3] in choices:
            scale = max(0.00001, float(r["height"].max()))
            Image.fromarray(np.rint(65535 * r["height"] / scale).astype("uint16")).save(
                folder / "height.png"
            )
        if OPTIONS[4] in choices:
            silhouette = (
                r["mask"]
                if s.mode in SHADOWS or s.mode == "Engraved relief"
                else ~r["mask"]
            )
            svg(folder / "contours.svg", silhouette, s.width)
        summary = {
            "settings": asdict(s),
            "angles": r.get("angles", []),
            "scores": r["scores"],
            "grid": r["n"],
            "initial": r["initial"],
            "final": r["loss"],
            "components": int(r["components"]),
            "heightMaxMm": float(r["height"].max()),
            "occupiedCells": int(r["volume"].sum()),
        }
        (folder / "settings.json").write_text(
            json.dumps(summary, indent=2, allow_nan=False), "utf8"
        )
        report = [
            "<!doctype html><meta charset=utf-8><title>Forge | Design review</title>",
            "<style>body{background:#101921;color:#eee;max-width:1100px;margin:3% auto;font:17px system-ui}img{width:31%;image-rendering:pixelated;margin-right:1%}a{color:#71e3ca}b{color:#ffbd83}</style>",
            f"<h1>{html.escape(s.mode)}</h1><p>{r['n']} cells across &middot; {s.width:g} mm &middot; {r['components']} connected piece{'s' if r['components'] != 1 else ''}</p>",
        ]
        if OPTIONS[6] in choices:
            if s.mode in SHADOWS:
                report.append(daylight(s, r))
            report.append(
                "<p>Target / simulation / error. Orange marks missing area and blue marks excess.</p>"
            )
            for i, (t, p, m) in enumerate(
                zip(r["targets"], r["outputs"], r["scores"]), 1
            ):
                angle = r.get("angles", [])
                view = (
                    " / {:.1f}&deg; azimuth, {:.1f}&deg; elevation".format(
                        *tuple(angle[i - 1])
                    )
                    if angle
                    else ""
                )
                report.append(
                    f"<h2>View {i}{view}</h2><p><b>{m['iou']:.1%} overlap</b> &middot; RMSE {m['rmse']:.4f} &middot; {m['missing']} missing / {m['extra']} extra</p>"
                )
                for name, image in (
                    ("target", picture(t)),
                    ("simulation", picture(p)),
                    ("error", errors(t, p, s.threshold)),
                ):
                    file = f"{name}-{i}.png"
                    image.save(folder / file)
                    report.append(f'<img alt="{name}" src="{file}">')
        report.append(
            "<p>Digital predictions only. Check dimensions, islands, supports and feature widths in a slicer.</p>"
        )
        for file in sorted(folder.iterdir()):
            report.append(f'<a href="{file.name}">{file.name}</a> &nbsp;')
        (folder / "review.html").write_text("\n".join(report), "utf8")
        for i in range(1, 10000):
            dest = parent / f"Forge {s.mode} {i:03}"
            if not dest.exists():
                folder.rename(dest)
                return dest
        raise ValueError("No unused output directory.")
