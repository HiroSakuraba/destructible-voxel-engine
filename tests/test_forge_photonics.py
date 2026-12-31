"""Numerical checks for Forge optical manufacturing and its file handoffs."""
from pathlib import Path
import json
import sys
import tempfile
import unittest

import numpy as np
from PIL import Image

sys.path.insert(0, str(Path(__file__).resolve().parents[1]/"tools"))
import forge_camera as camera
import forge_coatings as films
import forge_photonics as optics


class FilmTests(unittest.TestCase):
    def test_fresnel_and_brewster(self):
        np.testing.assert_allclose(films.reflectance([], 1.5), .04)
        s, p = films.reflectance([], 1.5, angle=np.rad2deg(np.arctan(1.5)))
        self.assertLess(p.max(), 1e-25)
        self.assertGreater(s.min(), .1)

    def test_design_wavelength(self):
        for name in films.PRESETS[:2]:
            ar = films.preset(name)
            self.assertLess(films.reflectance(ar, 1.52, 550.).max(), 1e-25)
        mirror = films.preset("Green mirror")
        self.assertGreater(films.reflectance(mirror, 1.52, 550.).min(), .95)
        self.assertFalse(np.allclose(films.reflectance(mirror, 1.52),
                                     films.reflectance(mirror[::-1], 1.52)))

    def test_tolerances(self):
        stack = films.preset("Broadband pair")
        exact = films.analyze(stack, 1.52, 23., 0., samples=10)
        np.testing.assert_allclose(exact["nominal"], exact["low"])
        varied = films.analyze(stack, 1.52, 23., 5., samples=10)
        self.assertGreater(np.ptp(varied["target_band"]), 0)
        np.testing.assert_allclose(varied["sweep"][40], exact["nominal"])
        thick = [[n, d*1.05] for n,d in stack]
        np.testing.assert_allclose(varied["sweep"][-1], films.reflectance(thick, 1.52, angle=23.).mean(0))
        with self.assertRaises(ValueError):
            films.validate([[1.3,float("nan")]])
        with self.assertRaises(ValueError):
            films.validate([[1.4,20]]*33)

    def test_camera_profile(self):
        data = dict(lenses={"test":{"catalog":{}, "elements":[{"id":1,"nd":1.52}],
                                   "surfaces":[{"medium":1,"d":2},{}]}}, glasses={})
        with tempfile.TemporaryDirectory() as root:
            path = Path(root)/"camera.dvecam"
            for name in films.PRESETS:
                layers = films.preset(name)
                job = camera.bake(data,"test",camera.AIR,camera.BARE,camera.CLEAR,
                                  films.CUSTOM,50,2.8,24,1,0,0,films=layers)
                r = films.reflectance(layers,1.52,list(camera.WAVES))[0]
                np.testing.assert_allclose(job["transmission"],(1-r)**2,atol=1e-12)
                camera.save_profile(path, job)
                header, settings = path.read_text().split("\n",1)
                self.assertTrue(header.startswith("DVE_CAMERA_1 "))
                loaded = camera.bake(data,**json.loads(settings))
                self.assertEqual(loaded["gains"], job["gains"])


class PatternTests(unittest.TestCase):
    def test_reveal_and_reverse(self):
        mask = optics.emblem(128)
        codes, front = optics.pattern(mask)
        _, back = optics.pattern(mask, azimuth=-30.)
        _, dark = optics.pattern(mask, tilt=0.)
        self.assertGreater(front[mask].mean(), .3)
        self.assertLess(front[~mask].max(), .01)
        self.assertGreater(back[~mask].mean(), .3)
        self.assertLess(back[mask].max(), .01)
        self.assertLess(dark.max(), .01)
        self.assertEqual(codes.dtype, np.uint8)
        with tempfile.TemporaryDirectory() as folder:
            path = Path(folder)/"mask.png"
            Image.fromarray(mask).save(path)
            np.testing.assert_array_equal(optics.artwork(path,128), mask)

    def test_beams(self):
        low, high = optics.headlights(), optics.headlights(True)
        self.assertGreater(high[120,128], low[120,128]+.1)
        self.assertTrue(np.all(high>=low))
        self.assertGreater(low[124,170], low[124,85])
        np.testing.assert_allclose(low[:,::-1], optics.headlights(hand="Left"))
        with tempfile.TemporaryDirectory() as folder:
            slide = Path(folder)/"low.dveproj"
            optics.beam_slide(slide,low)
            self.assertTrue(slide.read_text().startswith("DVE_PROJECTOR_1 256 "))
            rgb = np.loadtxt(slide,skiprows=1)
            np.testing.assert_allclose(rgb[:,2],low.ravel(),atol=1e-6)
        with self.assertRaises(ValueError):
            optics.headlights(softness=0)


if __name__ == "__main__":
    unittest.main()
