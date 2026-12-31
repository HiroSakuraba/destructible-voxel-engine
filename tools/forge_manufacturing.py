"""Forge manufacturing jobs. Dimensions in mm, grid in Y,Z,X order."""

import json
import os
import subprocess
import tempfile
from pathlib import Path

import numpy as np
from forge_inverse_export import print_shell
from PIL import Image, ImageOps
from scipy import ndimage as nd

MATERIALS = (
    "Air",
    "Bronze",
    "Steel",
    "Copper",
    "Gold",
    "Glass",
    "Polymer",
    "Silicon",
    "Resist",
    "Mold",
)
COLORS = np.array(
    [
        [13, 22, 33],
        [184, 115, 66],
        [161, 181, 196],
        [236, 141, 84],
        [249, 204, 89],
        [117, 208, 224],
        [73, 151, 220],
        [94, 101, 142],
        [228, 103, 184],
        [180, 165, 139],
    ],
    float,
)
OPS = {
    "Additive build": "deposit",
    "CNC milling": "mill",
    "Laser engraving": "laser",
    "Sandblasting": "blast",
    "Electroplating": "plate",
    "Chemical etch": "etch",
    "Metal casting": "cast",
    "Remove mold": "demold",
    "Glass grinding": "grind",
    "Polishing": "polish",
    "Contact wear": "wear",
    "Corrosion": "corrode",
    "Pattern resist": "resist",
    "Strip resist": "strip",
}
STOCK = ("Wafer", "Plate", "Disc", "Glass blank", "Open mold", "Empty bed")
PRESETS = (
    "Circuit wafer",
    "Machined rotor",
    "Cast ring",
    "Frosted glass",
    "Printed badge",
    "Weathered steel",
    "Engraved medallion",
)


def stock(kind, n, material):
    y, z, x = np.ogrid[:n, :n, :n]
    r = np.hypot((x + 0.5) / n - 0.5, (z + 0.5) / n - 0.5)
    v = np.zeros((n, n, n), np.uint8)
    if kind == "Wafer":
        v[: n // 8, r[0] < 0.45] = 7
        v[n // 8 : n // 8 + 2, r[0] < 0.45] = 3
    elif kind == "Plate":
        v[: n // 4, 2:-2, 2:-2] = material
    elif kind == "Disc":
        v[: n // 5, r[0] < 0.43] = material
    elif kind == "Glass blank":
        v[(r < 0.43) & (y < n * (0.33 - r * r * 0.65))] = 5
    elif kind == "Open mold":
        v[: n // 3] = 9
        v[2 : n // 3, (r[0] > 0.18) & (r[0] < 0.39)] = 0
    elif kind != "Empty bed":
        raise ValueError("Unknown stock")
    return v


def pattern(name, n):
    z, x = np.indices((n, n), dtype=float)
    x = (x + 0.5) / n - 0.5
    z = (z + 0.5) / n - 0.5
    r = np.hypot(x, z)
    a = np.arctan2(z, x)
    if name == "All":
        im = np.ones_like(r)
    elif name == "Circuit":
        # Rotate a trace and three pads around the die.
        im = np.maximum(abs(x), abs(z)) < 0.145
        for _ in range(4):
            for k in (-0.085, 0, 0.085):
                im |= ((x > 0.13) & (x < 0.35) & (abs(z - k) < 0.017)) | (
                    np.hypot(x - 0.345, z - k) < 0.035
                )
            x, z = -z, x
    elif name == "Rotor":
        im = (r < 0.095) | ((r > 0.17) & (r < 0.34) & (np.cos(6 * a) > 0.0))
    elif name == "Rosette":
        im = (
            (abs(r - 0.235 - 0.072 * np.cos(7 * a)) < 0.028)
            | (r < 0.065)
            | (abs(r - 0.365) < 0.018)
        )
    elif name == "Dome":
        im = np.maximum(0, 1 - (r / 0.39) ** 2)
    elif name == "Ring":
        im = (r > 0.18) & (r < 0.39)
    else:
        raise ValueError("Unknown pattern")
    return np.rint(im * 255).astype(np.uint8)


def artwork(path, n):
    with Image.open(path) as im:
        rgba = ImageOps.exif_transpose(im).convert("RGBA")
        bg = Image.new("RGB", rgba.size)
        bg.paste(rgba, mask=rgba.getchannel("A"))
        return np.asarray(
            ImageOps.pad(bg.convert("L"), (n, n), method=Image.Resampling.LANCZOS)
        ).copy()


def run(exe, folder, args):
    p = subprocess.run(
        [str(Path(exe).resolve()), *args],
        cwd=folder,
        capture_output=True,
        creationflags=getattr(subprocess, "CREATE_NO_WINDOW", 0),
        timeout=120,
        check=False,
    )
    if p.returncode:
        raise ValueError(
            p.stderr.decode(errors="replace").strip() or "Native process failed"
        )
    return p.stdout.decode().strip()


class Part:
    def __init__(self, exe, cells, width):
        n = len(cells)
        if (
            cells.shape != (n, n, n)
            or not 8 <= n <= 256
            or cells.dtype != np.uint8
            or cells.max() > 27
        ):
            raise ValueError("Expected a cubic Forge volume, 8 to 256 cells")
        if not 1 <= width <= 5000:
            raise ValueError("Width must be 1 to 5000 mm")
        self.n, self.width, self.exe = n, float(width), exe
        self.origin = cells.copy()
        self.cells = self.origin.copy()
        self.steps = []
        self.pos = 0
        self.mask = pattern("All", n)

    @property
    def pitch(self):
        return self.width / self.n

    def apply(self, op, layers=1, feed=3, target=0, radius=1, seed=1, mask=None):
        if op not in OPS.values():
            raise ValueError("Unknown operation")
        mask = self.mask if mask is None else mask
        if mask.shape != (self.n, self.n) or mask.dtype != np.uint8:
            raise ValueError("Invalid mask")
        params = {
            "op": op,
            "layers": int(layers),
            "feed": int(feed),
            "target": int(target),
            "radius": int(radius),
            "seed": int(seed),
        }
        if not (
            1 <= params["layers"] <= self.n
            and 1 <= params["feed"] <= 9
            and 0 <= params["target"] <= 9
            and 0 <= params["radius"] <= 16
            and 0 <= params["seed"] < 2**32
        ):
            raise ValueError("Check layer count, material, radius and seed")
        if self.pos >= 128:
            raise ValueError(
                "Save this part before starting a new sequence. Limit is 128 steps."
            )
        with tempfile.TemporaryDirectory() as temp:
            d = Path(temp)
            self.cells.tofile(d / "solid.raw")
            mask.tofile(d / "mask.raw")
            (d / "step.txt").write_text(
                f"{self.n} "
                + "{op} {layers} {radius} {feed} {target} {seed}".format(**params),
                encoding="ascii",
            )
            delta = tuple(map(int, run(self.exe, d, ["--process"]).split()))
            result = np.fromfile(d / "result.raw", np.uint8).reshape(self.cells.shape)
        idx = np.flatnonzero(self.cells.ravel() != result.ravel()).astype(np.int32)
        if len(idx) != sum(delta) or len(delta) != 3:
            raise ValueError("Invalid process response")
        if not len(idx):
            raise ValueError("No change. Check the mask, stock and selected substrate.")
        if sum(step[2].size for step in self.steps[: self.pos]) + len(idx) > 32_000_000:
            raise ValueError(
                "Undo memory limit reached. Start a new sequence from current stock."
            )
        self.steps[self.pos :] = [
            (
                params,
                mask.copy(),
                idx,
                self.cells.ravel()[idx],
                result.ravel()[idx],
                delta,
            )
        ]
        self.pos += 1
        self.cells = result
        self.mask = mask.copy()
        return delta

    def seek(self, pos):
        if not 0 <= pos <= len(self.steps):
            raise ValueError("Invalid history position")
        while self.pos != pos:
            undo = pos < self.pos
            _, _, idx, before, after, _ = self.steps[self.pos - 1 if undo else self.pos]
            self.cells.ravel()[idx] = before if undo else after
            self.pos += -1 if undo else 1
        if self.steps:
            self.mask = self.steps[max(0, pos - 1)][1].copy()

    def save(self, path):
        steps = self.steps[: self.pos]
        meta = {"version": 1, "width": self.width, "steps": [s[0] for s in steps]}
        with tempfile.TemporaryDirectory(dir=Path(path).parent) as temp:
            tmp = Path(temp) / "job.npz"
            np.savez_compressed(
                tmp,
                stock=self.origin,
                active=self.mask,
                recipe=json.dumps(meta),
                masks=np.stack([s[1] for s in steps])
                if steps
                else np.empty((0, self.n, self.n), np.uint8),
            )
            os.replace(tmp, path)

    @classmethod
    def load(cls, exe, path):
        import zipfile

        with zipfile.ZipFile(path) as f:
            if sum(i.file_size for i in f.infolist()) > 32_000_000:
                raise ValueError("Oversized job")
        with np.load(path, allow_pickle=False) as f:
            meta = json.loads(str(f["recipe"]))
            p = cls(exe, f["stock"], meta["width"])
            masks = f["masks"]
            if (
                meta["version"] != 1
                or len(meta["steps"]) > 128
                or masks.shape != (len(meta["steps"]), p.n, p.n)
            ):
                raise ValueError("Invalid recipe")
            for step, mask in zip(meta["steps"], masks):
                p.apply(**step, mask=mask)
            active = f["active"]
            if active.shape != (p.n, p.n) or active.dtype != np.uint8:
                raise ValueError("Invalid active mask")
            p.mask = active
            return p

    def export(self, parent):
        if not self.cells.any():
            raise ValueError("Empty workpiece")
        with tempfile.TemporaryDirectory(dir=parent) as temp:
            d = Path(temp)
            out = d / "part"
            out.mkdir()
            (d / "geometry.txt").write_text(
                f"{self.n} {self.width} 1 1 0 0", encoding="ascii"
            )
            self.cells.tofile(d / "solid.raw")
            run(self.exe, d, ["--part"])
            for ext in ("dvox", "dmesh"):
                (d / f"design.{ext}").rename(out / f"part.{ext}")
            print_shell(out / "part.stl", self.cells != 0, self.pitch)
            self.save(out / "process.dvefab")
            preview(self.cells).save(out / "preview.png")
            Image.fromarray(self.mask).save(out / "mask.png")
            materials = (
                np.bincount(self.cells.ravel(), minlength=28)[1:]
                .reshape(3, 9)
                .sum(axis=0)
            )
            report = {
                "width_mm": self.width,
                "pitch_mm": self.pitch,
                "components": nd.label(self.cells != 0)[1],
                "material_mm3": {
                    k: int(v) * self.pitch**3
                    for k, v in zip(MATERIALS[1:], materials)
                    if v
                },
                "history": [
                    dict(**s[0], added=s[5][0], removed=s[5][1], refinished=s[5][2])
                    for s in self.steps[: self.pos]
                ],
            }
            (out / "report.json").write_text(
                json.dumps(report, indent=2), encoding="utf8"
            )
            for i in range(1, 10000):
                path = Path(parent) / f"Manufacturing-{i:03}"
                if not path.exists():
                    out.rename(path)
                    return path
            raise ValueError("No unused export folder")


def preset(exe, name, n=64, width=64):
    stockname, mat, steps = {
        "Circuit wafer": (
            "Wafer",
            7,
            [
                ("resist", "Circuit", 1, 8, 3),
                ("etch", "All", 2, 3, 3),
                ("strip", "All", 1, 3, 0),
            ],
        ),
        "Machined rotor": (
            "Disc",
            2,
            [("mill", "Rotor", n // 5, 2, 2), ("polish", "All", 1, 2, 2)],
        ),
        "Cast ring": (
            "Open mold",
            9,
            [
                ("cast", "All", n // 6, 1, 0),
                ("demold", "All", 1, 1, 0),
                ("polish", "All", 1, 1, 0),
            ],
        ),
        "Frosted glass": (
            "Glass blank",
            5,
            [
                ("grind", "All", 3, 5, 5),
                ("polish", "All", 1, 5, 5),
                ("blast", "Rosette", 2, 5, 5),
            ],
        ),
        "Printed badge": (
            "Empty bed",
            6,
            [
                ("deposit", "Dome", n // 6, 6, 0),
                ("deposit", "Rosette", 2, 3, 6),
                ("plate", "All", 1, 4, 3),
            ],
        ),
        "Weathered steel": (
            "Plate",
            2,
            [("wear", "Ring", 2, 2, 2), ("corrode", "All", 2, 2, 2)],
        ),
        "Engraved medallion": (
            "Disc",
            3,
            [
                ("laser", "Rosette", 3, 3, 3),
                ("plate", "All", 1, 4, 3),
                ("polish", "All", 1, 4, 4),
            ],
        ),
    }[name]
    p = Part(exe, stock(stockname, n, mat), width)
    for op, m, layers, feed, target in steps:
        p.apply(op, layers, feed, target, mask=pattern(m, n))
    return p


def colors(ids):
    base = np.where(ids, 1 + (ids.astype(int) - 1) % 9, 0)
    rgb = COLORS[base]
    return np.where(
        (ids > 18)[..., None],
        rgb * 0.8 + 51,
        np.where((ids > 9)[..., None], rgb * 0.76, rgb),
    )


def preview(cells, turn=0):
    """Painter's order for the three visible face directions of a cube grid."""
    from PIL import ImageDraw

    cells = np.rot90(cells, turn, axes=(1, 2))
    # Bound preview memory on large, porous imported workpieces.
    if len(cells) > 128:
        from skimage.measure import block_reduce

        cells = block_reduce(cells, (2, 2, 2), np.max)
    image = Image.new("RGB", (1040, 840), (12, 20, 31))
    draw = ImageDraw.Draw(image)
    # X right, Z towards the viewer, Y up.
    basis = np.array([[0, -0.82], [-0.48, 0.51], [0.88, 0.28]])
    chunks = []
    for axis, shade in enumerate([1.0, 0.77, 0.56]):
        front = np.roll(cells, -1, axis=axis)
        front.swapaxes(0, axis)[-1] = 0
        coords = np.argwhere((cells != 0) & (front == 0))
        if len(coords):
            col = colors(cells[tuple(coords.T)]) * shade
            center = coords + 0.5
            center[:, axis] += 0.5
            chunks.append((center, col, np.full(len(col), axis)))
    if not chunks:
        return image
    xyz, rgb, axes = [np.concatenate(x) for x in zip(*chunks)]
    xy = xyz @ basis
    extent = np.ptp(xy, axis=0) + 2
    scale = min(955 / extent[0], 760 / extent[1])
    anchors = (xy - (xy.max(axis=0) + xy.min(axis=0)) * 0.5) * scale + [520, 420]
    polygons = []
    for axis in range(3):
        a, b = np.delete(basis, axis, axis=0) * (0.5 * scale)
        polygons.append([-a - b, a - b, a + b, b - a])
    corners = (
        np.rint(anchors[:, None, :] + np.array(polygons)[axes])
        .astype(int)
        .reshape(-1, 8)
    )
    rgb = rgb.astype(np.uint8)
    for i in np.argsort(xyz @ np.cross(basis[:, 0], basis[:, 1]) * -1):
        draw.polygon(corners[i].tolist(), fill=tuple(rgb[i].tolist()))
    return image.resize((520, 420), Image.Resampling.LANCZOS)


def from_dvox(exe, path, material):
    import shutil

    if Path(path).stat().st_size > 128 * 1024 * 1024:
        raise ValueError("DVOX exceeds 128 MiB")
    with tempfile.TemporaryDirectory() as temp:
        d = Path(temp)
        shutil.copyfile(path, d / "stock.dvox")
        (d / "stock.txt").write_text(str(material), encoding="ascii")
        size, width = run(exe, d, ["--stock"]).split()
        n = int(size)
        return Part(
            exe, np.fromfile(d / "result.raw", np.uint8).reshape(n, n, n), float(width)
        )
