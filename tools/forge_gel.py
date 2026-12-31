"""DVE Forge gel sketch. All process values are dimensionless animation controls.

Coordinates use the manufacturing grid order Y (up), Z, X. Only the exported
part has a physical display width. No conversion to machine instructions.
"""

import json
from dataclasses import asdict, dataclass
from pathlib import Path

import numpy as np
from forge_manufacturing import Part
from scipy import ndimage as nd

MODES = (
    "Embedded nozzle",
    "Thermal laser",
    "Light cure",
    "Two-photon",
    "Sacrificial core",
)
SHAPES = ("Suspended coil", "Bridge", "Woven grid", "Orbit", "Custom stroke")
VIEWS = ("Material", "Temperature", "Solidification", "Bath motion", "Strain")
POLYMER, CORE = 6, 8  # Forge polymer and removable resist
N = 64


@dataclass(frozen=True)
class Job:
    mode: str = MODES[0]
    shape: str = SHAPES[0]
    radius: float = 3.2
    power: float = 1.0
    recovery: float = 0.45
    stiffness: float = 0.6
    width: float = 64
    stroke: tuple = ()

    def __post_init__(self):
        if self.mode not in MODES or self.shape not in SHAPES:
            raise ValueError("Unknown process or path")
        for name, low, high in (
            ("radius", 2, 5),
            ("power", 0.4, 2),
            ("recovery", 0, 1),
            ("stiffness", 0, 1),
            ("width", 10, 300),
        ):
            v = getattr(self, name)
            if type(v) not in (int, float) or not low <= v <= high:
                raise ValueError(f"{name} must be between {low} and {high}")
        if not isinstance(self.stroke, (list, tuple)) or len(self.stroke) > 256:
            raise ValueError("Expected up to 256 drawing points")
        if self.stroke:
            a = np.asarray(self.stroke)
            if (
                a.shape != (len(self.stroke), 3)
                or a.dtype.kind not in "iuf"
                or not np.all((a >= 0) & (a <= 1))
            ):
                raise ValueError("Drawing points must be normalized triples")
        if self.shape == SHAPES[-1] and len(self.stroke) < 2:
            raise ValueError("Draw a longer stroke")

    def save(self, path, tick=None, washed=False):
        data = {"version": 1, "job": asdict(self), "tick": tick, "washed": washed}
        Path(path).write_text(json.dumps(data, indent=2), encoding="utf8")

    @classmethod
    def load(cls, path):
        return cls.read(path)[0]

    @classmethod
    def read(cls, path):
        if Path(path).stat().st_size > 100000:
            raise ValueError("Oversized gel job")
        doc = json.loads(Path(path).read_text(encoding="utf8"))
        if (
            not isinstance(doc, dict)
            or doc.get("version") != 1
            or not isinstance(doc.get("job"), dict)
        ):
            raise ValueError("Expected a version 1 gel job")
        return cls(**doc["job"]), doc.get("tick"), doc.get("washed", False)


def path_points(job):
    """Sample by distance so drawing speed and duplicate knots do not alter exposure."""
    t = np.linspace(0, 1, 512)
    if job.shape == SHAPES[0]:
        a = 5 * np.pi * t
        p = np.column_stack((t, 0.5 + 0.42 * np.sin(a), 0.5 + 0.42 * np.cos(a)))
    elif job.shape == SHAPES[1]:
        p = np.column_stack(
            (0.24 + 0.48 * np.sin(t * np.pi), 0.5 + 0.15 * np.sin(t * 2 * np.pi), t)
        )
    elif job.shape == SHAPES[2]:
        rows = []
        for j in range(5):
            x = t if j % 2 == 0 else 1 - t
            rows.extend(
                np.column_stack(
                    (
                        0.5 + 0.049 * (-1) ** j * np.cos(4 * np.pi * x),
                        x * 0 + j * 0.25,
                        x,
                    )
                )
            )
        p = np.array(rows + [(1 - y, x, z) for y, z, x in rows[::-1]])
    elif job.shape == SHAPES[3]:
        a = t * 2 * np.pi
        p = np.column_stack(
            (0.5 + 0.32 * np.sin(3 * a), 0.5 + 0.47 * np.sin(a), 0.5 + 0.47 * np.cos(a))
        )
    else:
        p = np.asarray(job.stroke, float)
    p = 8 + p * (N - 17)
    dist = np.r_[0, np.linalg.norm(np.diff(p, axis=0), axis=1).cumsum()]
    if not 1 <= dist[-1] <= 1600:
        raise ValueError(
            "Stroke is too short or too long. Draw a single path inside the grid."
        )
    keep = np.r_[True, np.diff(dist) > 1e-7]
    s = np.linspace(0, dist[-1], int(np.ceil(dist[-1])) + 1)
    return np.column_stack([np.interp(s, dist[keep], line[keep]) for line in p.T])


class Tank:
    """Replayable voxel painter. Seek backwards by rebuilding from the same seed."""

    def __init__(self, job):
        self.job = job
        self.path = path_points(job)
        self.count = len(self.path)
        self.end = self.count + 36
        self.seeds = np.random.default_rng(41).uniform(1, N - 2, (1600, 3)).astype("f")
        self.reset()

    @classmethod
    def restore(cls, path):
        job, tick, washed = Job.read(path)
        tank = cls(job)
        if tick is None:
            tick = tank.end
        if (
            type(tick) is not int
            or type(washed) is not bool
            or (washed and (job.mode != MODES[4] or tick != tank.end))
        ):
            raise ValueError("Invalid timeline or core state")
        tank.seek(tick)
        return tank, washed

    def reset(self):
        self.tick = 0
        self.cells = np.zeros((N,) * 3, np.uint8)
        self.heat = np.zeros_like(self.cells, "f")
        self.dose = np.zeros_like(self.cells, "f")
        self.bath = self.seeds.copy()

    def seek(self, target):
        if not 0 <= target <= self.end:
            raise ValueError("Time outside job")
        if target < self.tick:
            self.reset()
        while self.tick < target:
            self.step()

    def step(self):
        if self.tick >= self.end:
            return
        j = self.job
        self.bath += (0.01 + 0.21 * j.recovery) * (self.seeds - self.bath)
        if j.mode == MODES[1] and self.tick % 5 == 0:
            # One stable explicit heat step with insulated walls and ambient loss.
            self.heat += 0.13 * nd.laplace(self.heat) - 0.11 * self.heat
            np.maximum(self.dose, self.heat, out=self.dose)
            self.cells[self.dose >= 1] = POLYMER
        if self.tick < self.count:
            pos = self.path[self.tick]
            if j.mode in (MODES[0], MODES[4]):
                d = self.bath - pos
                length = np.linalg.norm(d, axis=1, keepdims=True)
                self.bath += (
                    0.55
                    * d
                    * np.maximum(0, (j.radius + 4) / np.maximum(length, 0.01) - 1)
                )
                np.clip(self.bath, 0, N - 1, out=self.bath)
            self.paint(pos)
        self.tick += 1

    def paint(self, pos):
        j = self.job
        reach = int(np.ceil(j.radius * 2.5))
        lo = np.maximum(0, pos.astype(int) - reach)
        hi = np.minimum(N, pos.astype(int) + reach + 1)
        region = tuple(slice(a, b) for a, b in zip(lo, hi))
        y, z, x = (np.arange(a, b, dtype="f") - v for a, b, v in zip(lo, hi, pos))
        vertical = y[:, None, None] ** 2
        radial = x[None, None, :] ** 2 + z[None, :, None] ** 2
        dist = vertical + radial
        dose = self.dose[region]
        mat = self.cells[region]
        if j.mode in (MODES[0], MODES[4]):
            radius = j.radius * np.sqrt(j.power)
            inside = dist <= radius**2
            mat[inside & (mat == 0)] = POLYMER
            dose[inside] = 1
            if j.mode == MODES[4]:
                mat[dist <= (0.49 * radius) ** 2] = CORE
            return
        if j.mode == MODES[1]:
            local = self.heat[region]
            local += j.power * np.exp(-dist / j.radius**2) / j.radius
            np.maximum(dose, local, out=dose)
        else:
            # The light-cure brush has a shallow linear footprint. Two-photon
            # uses a localized nonlinear focus. Both accumulate across revisits.
            if j.mode == MODES[2]:
                beam = np.exp(-(radial + 2 * vertical) / j.radius**2)
            else:
                beam = np.exp(-(radial + 0.8 * vertical) / j.radius**2)
                beam = j.power * beam * beam
            dose += j.power * beam * 1.65 / j.radius
        mat[dose >= 1] = POLYMER

    def volume(self, wash=False):
        if not wash or self.job.mode != MODES[4]:
            return self.cells.copy()
        out = self.cells.copy()
        # Open the two end caps along the path tangent. Keep enclosed cores.
        if self.tick < 2:
            return out
        radius = self.job.radius * np.sqrt(self.job.power)
        last = min(self.tick, self.count) - 1
        for a, b in ((0, 1), (last, last - 1)):
            p, q = self.path[a], self.path[b]
            core = np.argwhere(out == POLYMER)
            delta = core - p
            axis = (p - q) / max(1e-6, np.linalg.norm(p - q))
            along = delta @ axis
            bore = (
                (along >= 0)
                & (along <= radius + 0.5)
                & ((delta * delta).sum(1) - along**2 <= (0.49 * radius) ** 2)
            )
            out[tuple(core[bore].T)] = 0
        seed = np.zeros_like(out, bool)
        seed[[0, -1]] = True
        seed[:, [0, -1]] = True
        seed[:, :, [0, -1]] = True
        reached = nd.binary_propagation(seed & (out != POLYMER), mask=out != POLYMER)
        out[reached] = 0
        return out

    def part(self, engine, wash=False):
        return Part(engine, self.volume(wash), self.job.width)


class Flex:
    """Damped vector springs between occupied neighbors with a pinned left edge."""

    def __init__(self, cells, stiffness):
        self.grid = np.asarray(cells)
        self.rest = np.argwhere(self.grid != 0).astype("f")
        if not len(self.rest):
            raise ValueError("Print a shape before testing it")
        self.pos = self.rest.copy()
        self.velocity = np.zeros_like(self.rest)
        self.load = None
        self.set_stiffness(stiffness)
        ids = np.full(self.grid.shape, len(self.rest), np.int32)
        ids[tuple(self.rest.astype(int).T)] = np.arange(len(self.rest))
        # Ghost neighbors contribute no displacement difference, including at boundaries.
        ids = np.pad(ids, 1, constant_values=len(self.rest))
        offsets = np.vstack((np.eye(3, dtype=int), -np.eye(3, dtype=int)))
        ijk = self.rest.astype(int) + 1
        self.near = np.stack([ids[tuple((ijk + d).T)] for d in offsets])
        self.pinned = self.rest[:, 2] < self.rest[:, 2].min() + 1.5
        self.strain = np.zeros(len(self.pos), "f")

    def set_stiffness(self, stiffness):
        self.k = 0.045 + 0.24 * stiffness

    def grab(self, index, delta):
        d = self.rest - self.rest[index]
        weight = np.exp(-np.sum(d * d, axis=1) / 65)
        self.load = (weight[:, None], np.clip(delta, -16, 16))

    def step(self, gravity, compression, stretch=0):
        u = self.pos - self.rest
        # Apply a graph Laplacian to displacement (vector springs resist shear).
        padded = np.vstack((u, np.zeros((1, 3), "f")))
        force = np.zeros_like(u)
        squared = np.zeros_like(self.strain)
        for neighbors in self.near:
            diff = padded[neighbors] - u
            diff[neighbors == len(u)] = 0
            force += diff
            squared += (diff * diff).sum(1)
        self.strain = np.sqrt(squared / 6)
        force *= self.k
        force -= (0.003 + self.k * 0.018) * u
        force[:, 0] -= 0.036 * gravity
        if stretch:
            pull = (self.rest[:, 2] - self.rest[:, 2].min()) / max(
                1, float(np.ptp(self.rest[:, 2]))
            )
            force[:, 2] += stretch * 0.094 * pull
        if compression:
            force[:, 0] -= (
                np.maximum(0, self.pos[:, 0] - (N - 1) * (1 - compression * 0.65))
                * 0.22
            )
        if self.load is not None:
            weight, target = self.load
            force += weight * (target - u) * 0.14
        self.velocity = 0.88 * self.velocity + 0.52 * force
        self.velocity[self.pinned] = 0
        self.pos += self.velocity
        np.clip(self.pos, 0, N - 1, out=self.pos)


def player_project(folder, width):
    """Give the two cooked objects separate levels since both use object ID 1."""
    meters = width / 1000
    for name, ext in (("Polygon", "dmesh"), ("Voxel", "dvox")):
        obj = {
            "index": 0,
            "id": 1,
            "name": name,
            "nodePath": "/" + name,
            "file": "part." + ext,
            "parent": None,
            "anchored": True,
            "structural": False,
            "generateCollision": False,
            "worldMatrix": np.eye(4).ravel().tolist(),
        }
        if ext == "dmesh":
            obj["extensions"] = {"version": 1, "geometry": "polygon"}
        scene = {"format": "DVOXSCENE", "version": 1, "name": name, "objects": [obj]}
        (folder / (name + ".dvoxscene.json")).write_text(
            json.dumps(scene), encoding="ascii"
        )
    (folder / "game.dvegame").write_text(
        "DVE_GAME 1\nname=Forge Gel\nversion=1.0.0\nentryScene=Polygon.dvoxscene.json\n"
        "startupScript=part.lua\nbind.polygon=key:p\nbind.voxel=key:v\n"
        f"camera={meters * 0.61},{meters * 0.91},{meters * 1.18} -> 0,{meters * 0.5},0\n",
        encoding="ascii",
    )
    (folder / "part.lua").write_text(
        """local voxel = world.level_data() == "voxel"
world.hud_text("view", {anchor="top-left",x=40,y=44,size=28,color="#15283b",
  text=(voxel and "VOXEL" or "POLYGON").."    /    P  POLYGON    V  VOXEL"})
world.on_tick(function()
  if not voxel and world.is_action_pressed("voxel") then
    world.load_level("Voxel.dvoxscene.json","voxel")
  elseif voxel and world.is_action_pressed("polygon") then
    world.load_level("Polygon.dvoxscene.json","polygon")
  end
end)
""",
        encoding="ascii",
    )
