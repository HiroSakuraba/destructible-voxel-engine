"""CPU checks for the phase masks and DVE live slide format."""
from pathlib import Path
import json
import sys
import tempfile
import unittest

import numpy as np
from PIL import Image
from scipy.ndimage import center_of_mass

sys.path.insert(0, str(Path(__file__).resolve().parents[1]/"tools"))
from forge_hologram import demo, export, replay, solve, write_slide, zoom


class HologramTests(unittest.TestCase):
    def test_replay_export(self):
        target = demo(96)
        masks, recon, meta = solve(target, iterations=10)
        self.assertEqual(list(masks), [638, 532, 450])
        self.assertAlmostEqual(meta["field_mm"], 2.8125)
        with tempfile.TemporaryDirectory() as folder:
            root = Path(folder)
            slide = export(root, target, (masks, recon, meta))
            job = json.loads((root/"job.json").read_text())
            for i, ch in enumerate(job["channels"]):
                self.assertLess(ch["error"], ch["initial"]*.9)
                with Image.open(root/f"phase-{ch['nm']}.png") as im:
                    self.assertEqual(im.mode, "L")
                    intensity = replay(np.asarray(im))
                self.assertAlmostEqual(float(intensity.mean()), 1)
                registered = zoom(intensity*ch["power"], 450/ch["nm"])
                np.testing.assert_allclose(registered, recon[:, :, i])
            header = slide.read_text().splitlines()[0].split()
            self.assertEqual(header[0:2], ["DVE_PROJECTOR_1", "64"])
            self.assertEqual(len(header), 14)
            rgb = np.loadtxt(slide, skiprows=1)
            self.assertEqual(rgb.shape, (4096, 3))
            self.assertTrue(0 <= rgb.min() < rgb.max() <= 1)

    def test_registration(self):
        target = np.zeros((96, 96, 3))
        target[20:33, 66:78, :] = 1
        _, result, _ = solve(target, iterations=10)
        for plane in result.transpose(2, 0, 1):
            np.testing.assert_allclose(center_of_mass(plane**2), (26, 71.5), atol=.65)

    def test_black_channels_and_mono(self):
        target = demo(64)
        target[:, :, 1:] = 0
        masks, result, meta = solve(target, iterations=3)
        self.assertEqual(result[:, :, 1:].max(), 0)
        self.assertEqual(meta["channels"][1]["power"], 0)
        np.testing.assert_array_equal(masks[638], solve(target, iterations=3)[0][638])
        mono, result, _ = solve(target, False, 3, nm=610)
        self.assertEqual(list(mono), [610])
        np.testing.assert_array_equal(result[:, :, 0], result[:, :, 2])
        with self.assertRaises(ValueError):
            solve(target*0)
        with self.assertRaises(ValueError):
            solve(target, pitch_um=0)
        with self.assertRaises(ValueError):
            write_slide(None, target, pose=[0]*12)


if __name__ == "__main__":
    unittest.main()
