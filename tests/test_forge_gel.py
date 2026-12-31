"""Run with python tests/test_forge_gel.py [path/to/dve_inverse_export]."""

import sys
import tempfile
from pathlib import Path

import numpy as np
from scipy import ndimage as nd

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
from forge_gel import CORE, MODES, SHAPES, VIEWS, Flex, Job, Tank, player_project
from forge_gel_view import Camera, frame
from forge_manufacturing import Part, from_dvox


def check_jobs(folder):
    for shape in SHAPES:
        job = Job(
            shape=shape,
            stroke=[[0, 0.1, 0.5], [0.5, 0.2, 0.2], [0.5, 0.2, 0.2], [1, 0.7, 0.75]],
        )
        job.save(folder / "path.dvegel")
        saved = Job.load(folder / "path.dvegel")
        np.testing.assert_equal(Tank(job).path, Tank(saved).path)
    sim = Tank(Job(mode=MODES[4]))
    for tick, washed in ((67, False), (sim.end, True)):
        sim.seek(tick)
        sim.job.save(folder / "saved.dvegel", tick, washed)
        copy, wash = Tank.restore(folder / "saved.dvegel")
        assert wash == washed and copy.tick == tick
        np.testing.assert_equal(copy.volume(wash), sim.volume(washed))
    for kwargs in (
        {"shape": "other"},
        {"mode": 1},
        {"power": float("nan")},
        {"radius": -1},
        {"stroke": [[1, 0, -1]]},
        {"stroke": [[1, 0, 1]] * 257},
        {"shape": SHAPES[-1], "stroke": [[0.1, 0.5, 0.5]] * 2},
    ):
        try:
            Tank(Job(**kwargs))
        except ValueError:
            continue
        raise AssertionError(kwargs)


def check_tank():
    counts = []
    for mode in MODES:
        sim = Tank(Job(mode))
        mid = sim.count // 2
        sim.seek(mid)
        before = [x.copy() for x in (sim.cells, sim.heat, sim.bath, sim.dose)]
        sim.seek(sim.end)
        assert nd.label(sim.cells != 0)[1] == 1
        counts.append(np.count_nonzero(sim.cells))
        assert counts[-1] > np.count_nonzero(before[0]) > 0
        if mode == MODES[1]:
            assert sim.heat.max() < before[1].max()
        if mode == MODES[0]:
            assert np.linalg.norm(sim.bath - sim.seeds) < np.linalg.norm(
                before[2] - sim.seeds
            )
        if mode == MODES[4]:
            washed = sim.volume(True)
            assert (sim.cells == CORE).any() and not (washed == CORE).any()
            assert np.count_nonzero(washed) < counts[-1]
            outside = nd.label(washed == 0)[0]
            assert np.all(outside[sim.cells == CORE] == outside[0, 0, 0])
            sim.cells[27:34, 27:34, 27:34] = 6
            sim.cells[30, 30, 30] = CORE
            assert sim.volume(True)[30, 30, 30] == CORE
        sim.seek(mid)
        for old, new in zip(before, (sim.cells, sim.heat, sim.bath, sim.dose)):
            np.testing.assert_equal(old, new)
        print(mode, counts[-1])
    assert counts[3] < counts[2]
    weak = Tank(Job(mode=MODES[2], power=0.4))
    weak.seek(weak.end)
    assert np.count_nonzero(weak.cells) < counts[2]


def check_flex():
    sim = Tank(Job(shape=SHAPES[1]))
    sim.seek(sim.end)
    flex = Flex(sim.cells, 0.6)
    flex.step(0, 0, 1)
    assert flex.pos[:, 2].max() > flex.rest[:, 2].max()
    flex = Flex(sim.cells, 0.6)
    idx = np.argmax(flex.pos[:, 2])
    flex.grab(idx, np.array([0, 3, 8]))
    for _ in range(30):
        flex.step(0, 0)
    np.testing.assert_equal(flex.rest[flex.pinned], flex.pos[flex.pinned])
    shift = np.linalg.norm(flex.pos - flex.rest)
    assert shift > 2 and flex.strain.max() > 0
    flex.load = None
    for _ in range(70):
        flex.step(0, 0)
    assert np.linalg.norm(flex.pos - flex.rest) < shift * 0.6
    for _ in range(35):
        flex.step(0.8, 1)
    assert (
        np.isfinite(flex.pos).all() and flex.pos[:, 0].max() < flex.rest[:, 0].max() - 3
    )
    cam = Camera()
    assert cam.pick(flex.pos, cam.project(flex.pos)[idx, :2]) is not None
    images = [np.array(frame(sim, cam, view, cut=52, flex=flex)) for view in VIEWS]
    assert not np.array_equal(images[0], images[-1])
    assert not np.array_equal(images[0], np.asarray(frame(sim, cam, flex=flex)))


def check_native(exe, folder):
    from test_forge_inverse import check_stl

    for mode in MODES:
        sim = Tank(Job(mode, SHAPES[1]))
        sim.seek(sim.end)
        part = sim.part(exe, True)
        out = part.export(folder)
        player_project(out, part.width)
        for name in (
            "game.dvegame",
            "part.lua",
            "Polygon.dvoxscene.json",
            "Voxel.dvoxscene.json",
        ):
            assert (out / name).is_file()
        check_stl(out / "part.stl")
        np.testing.assert_equal(
            Part.load(exe, out / "process.dvefab").cells, part.cells
        )
        back = from_dvox(exe, out / "part.dvox", 6)
        assert np.count_nonzero(back.cells) == np.count_nonzero(part.cells)
        assert (out / "part.dmesh").stat().st_size > 100
        print("Export", mode)


if __name__ == "__main__":
    with tempfile.TemporaryDirectory() as temp:
        folder = Path(temp)
        check_jobs(folder)
        check_tank()
        check_flex()
        if len(sys.argv) > 1:
            check_native(Path(sys.argv[1]).resolve(), folder)
    print("Forge gel tests passed")
