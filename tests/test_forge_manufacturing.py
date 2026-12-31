"""Roundtrip across Forge, native process steps and both DVE asset formats."""

import sys
import tempfile
from pathlib import Path

import numpy as np

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
from forge_manufacturing import PRESETS, Part, from_dvox, pattern, preset
from forge_manufacturing_ui import sensor_mask
from test_forge_inverse import check_stl


def cropped(a):
    pos = np.nonzero(a)
    return a[tuple(slice(i.min(), i.max() + 1) for i in pos)]


def check(exe):
    mask = sensor_mask([1.0, 1.0, 1.0, 0.0, 0.0, 0.0, 0.5, 0.5, 0.5, 1.0, 1.0, 1.0], 2)
    assert mask.tolist() == [[255, 0], [128, 255]]
    with tempfile.TemporaryDirectory() as tmp:
        for name in PRESETS:
            p = preset(exe, name)
            count = p.pos
            final = p.cells.copy()
            p.seek(0)
            np.testing.assert_array_equal(p.cells, p.origin)
            p.seek(count)
            np.testing.assert_array_equal(p.cells, final)
            export = p.export(Path(tmp))
            again = Part.load(exe, export / "process.dvefab")
            np.testing.assert_array_equal(again.cells, final)
            np.testing.assert_array_equal(again.mask, p.mask)
            imported = from_dvox(exe, export / "part.dvox", 2)
            np.testing.assert_array_equal(cropped(imported.cells), cropped(final))
            assert abs(imported.pitch - p.pitch) < 1.0e-5
            assert (export / "part.dmesh").stat().st_size > 100
            check_stl(export / "part.stl")
            print(name, "passed")
        p.seek(1)
        before = p.cells.copy()
        try:
            p.apply("deposit", layers=p.n)
        except ValueError:
            pass
        else:
            raise AssertionError("accepted overflow")
        np.testing.assert_array_equal(before, p.cells)
        assert p.pos == 1 and len(p.steps) == count
        p.apply("laser", 1, mask=pattern("All", p.n))
        assert len(p.steps) == 2


if __name__ == "__main__":
    check(Path(sys.argv[1]))
