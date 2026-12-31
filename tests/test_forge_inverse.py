"""Run with python tests/test_forge_inverse.py [path to dve_inverse_export]."""

import json
import sys
import tempfile
from pathlib import Path

import numpy as np
from PIL import Image

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
from forge_inverse import Settings, project, sample_image, solve, sun
from forge_inverse_export import export
from forge_inverse_samples import examples


def check_stl(path):
    data = path.read_bytes()
    count = int.from_bytes(data[80:84], "little")
    assert len(data) == 84 + 50 * count and count > 0
    tri = np.frombuffer(data[84:], dtype=[("p", "<f4", (4, 3)), ("attr", "<u2")])["p"][
        :, 1:
    ]
    v, indices = np.unique(tri.reshape(-1, 3), axis=0, return_inverse=True)
    f = indices.reshape(-1, 3)
    edges = np.stack((f, np.roll(f, 1, axis=1)), axis=-1).reshape(-1, 2)
    _, counts = np.unique(np.sort(edges, axis=1), axis=0, return_counts=True)
    assert np.all(counts == 2)
    return np.ptp(v, axis=0)



def check_resolve_clears_stale_result():
    """A failed re-solve must not leave the old geometry exportable."""
    from dataclasses import fields

    from forge_inverse_ui import Studio

    class Stub:
        def __init__(self, value=None):
            self.value = value

        def get(self):
            return self.value

        def configure(self, **kw):
            pass

        def after(self, *args):
            pass

        def submit(self, *args):
            return Stub()

    studio = Studio.__new__(Studio)
    studio.autostart = studio.job = None
    studio.closed = studio.saving = False
    studio.revision = studio.current = 0
    studio.result = {"stale": True}
    studio.names = []
    studio.files = []
    studio.values = {f.name: Stub(getattr(Settings(), f.name)) for f in fields(Settings)}
    studio.angles = [[Stub(0.0), Stub(0.0)]]
    studio.go = studio.save = studio.status = studio.win = studio.work = Stub()
    studio.start()
    assert studio.result is None

def main(exe):
    check_resolve_clears_stale_result()
    pictures = examples()
    views = [sun(h, 40, 0) for h in (8, 12, 16)]
    s = Settings()
    result = solve(s, pictures, views)
    assert result["components"] == 1
    assert result["loss"] <= result["initial"]
    for angle, img, score in zip(views, result["outputs"], result["scores"]):
        assert score["iou"] > 0.8
        np.testing.assert_allclose(project(result["volume"], angle, s), img, atol=1e-6)
    assert not sample_image(Image.new("RGBA", (5, 5), (255, 255, 255, 0)), 16).any()
    for action in (lambda: sun(0, 40, 0), lambda: Settings(size=999).grid()):
        try:
            action()
        except ValueError:
            pass
        else:
            raise AssertionError("Invalid input accepted")
    conflict = solve(
        Settings(mode="Dual shadow", bridges=False), pictures, [(0, 0)] * 2
    )
    assert conflict["loss"] <= conflict["initial"]
    assert min(m["iou"] for m in conflict["scores"]) < 0.8
    np.testing.assert_array_equal(*conflict["outputs"])
    for mode in ("Single shadow", "Voxel sculpture", "Hidden message"):
        r = solve(Settings(mode=mode, size=24, hour=8), pictures, views)
        assert len(r["scores"]) == (1 if mode == "Single shadow" else 3)
        assert r["angles"][0] == views[0]
    for exp, lit in ((0.2, False), (1.0, True)):
        r = solve(Settings(mode="Corrected mask", exposure=exp), pictures, [])
        assert bool(r["outputs"][0].max()) == lit
    with tempfile.TemporaryDirectory() as tmp:
        parent = Path(tmp)
        for i in (1, 2):
            folder = export(parent, s, result, None, ["Simulation PNG"])
            assert (
                folder.name.endswith(f"{i:03}") and not (folder / "mask.png").exists()
            )
            assert (
                json.loads((folder / "settings.json").read_text())["scores"]
                == result["scores"]
            )
        for mode in (
            "Rotating sculpture",
            "Light pattern",
            "Architectural",
            "Engraved relief",
            "Corrected mask",
        ):
            params = Settings(mode=mode, lights="RGB", angle=10, radius=1500, source=4)
            r = result if mode == s.mode else solve(params, pictures, views)
            if mode == "Engraved relief":
                assert (
                    r["loss"] < r["initial"]
                    and np.ptp(r["height"]) <= params.depth + 1e-6
                )
            if mode == "Architectural":
                assert not r["mask"][:, 0].any()
            if mode == "Light pattern":
                assert not np.allclose(
                    r["outputs"][0][:, :, 0], r["outputs"][0][:, :, 2]
                )
            assert r["loss"] <= r["initial"]
            if exe:
                folder = export(parent, params, r, exe)
                for f in [
                    "design.dmesh",
                    "design.dvox",
                    "mask.png",
                    "height.png",
                    "contours.svg",
                    "review.html",
                    "simulation-1.png",
                ]:
                    assert (folder / f).stat().st_size > 0
                dims = check_stl(folder / "design.stl")
                if mode not in ("Rotating sculpture", "Engraved relief"):
                    assert abs(dims[2] - params.depth) < 1e-4
            print(mode, r["loss"])
    print(
        "Forge inverse checks passed",
        "including native exports" if exe else "(native exports skipped)",
    )


if __name__ == "__main__":
    main(Path(sys.argv[1]) if len(sys.argv) > 1 else None)
