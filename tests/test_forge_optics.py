"""Run with python -B tests/test_forge_optics.py /path/to/dve_optics."""
import math
from pathlib import Path
import sys
import tempfile

sys.path.insert(0,str(Path(__file__).resolve().parents[1]/"tools"))
from forge_optics import Engine, PRESETS, part, encode, decode, screen_focus, preset_config

with tempfile.TemporaryDirectory() as folder:
    worker=Engine(Path(sys.argv[1]).resolve(),folder)
    try:
        for name,preset in PRESETS.items():
            if isinstance(preset,str):
                config,parts=decode(Path(__file__).parent/"data/forge_optics"/preset)
            else:
                pitch,nm,ev,items=preset
                config=preset_config(pitch,nm,ev,items)
                parts=[part(*item) for item in items]
            path=Path(folder)/"saved.bench"
            path.write_text(encode(config,parts),encoding="utf8")
            assert decode(path)==(config,parts)
            images,raw,info=worker.render(encode(*decode(path)))
            assert len(images)==(3 if preset=="iris.bench" else 2)
            assert len(raw)==3*config[0]**2 and max(raw)>min(raw)>=0
            assert math.isfinite(float(info[2]))
            if preset=="camera.bench":
                assert screen_focus(parts)==(300,-.5)
                # The upper-left sun in the original lands below and right.
                def sun(data):
                    return sum(data[3*(j*512+i)] for j in range(280,289)
                               for i in range(280,289))/81
                parts[-1][1]=230
                blurred=worker.render(encode(config,parts))[1]
                assert sun(raw)>3*sun(blurred)>0
            if preset=="microscope.bench":
                def contrast(data):
                    ring=[data[3*(j*512+i)] for j in range(190,320)
                          for i in range(190,320)]
                    mean=sum(ring)/len(ring)
                    return math.sqrt(sum((v-mean)**2 for v in ring)/len(ring))
                parts[-1][2]=.12
                stopped=worker.render(encode(config,parts))[1]
                assert contrast(raw)>2*contrast(stopped)
            if preset=="telescope.bench":
                # First diffraction orders at f * lambda / period, in pixels.
                dx=round(parts[1][1]*config[2]*.001/parts[0][1]/config[1])
                def order(offset):
                    return max(raw[3*(j*512+i)] for j in range(254,258)
                               for i in range(254+offset,258+offset))
                assert order(0)>order(dx)>10*order(dx//2)
                assert math.isclose(order(dx),order(-dx),rel_tol=.01)
            if preset=="projector.bench":
                assert screen_focus(parts)==(300,-2)
                # Inverted dot at (-38,+34) um and a clear region below it.
                def peak(x,y):
                    return max(raw[3*(j*512+i)+c] for j in range(y-9,y+9)
                               for i in range(x-9,x+9) for c in range(3))
                assert peak(205,210)>.05 and peak(205,302)<.01
                parts[1][1]=100
                assert screen_focus(parts) is None
            print(name,info[0],info[1],"ms",info[4:])
        try:
            worker.render("DVE_WAVE_1 256 1 532 0 auto\nslits 2 3 0\n")
            raise AssertionError("Invalid slit spacing accepted")
        except RuntimeError as exc:
            assert "Slit" in str(exc)
        # An invalid edit must not poison the persistent worker.
        images,raw,info=worker.render("DVE_WAVE_1 64 1 532 0 cpu\n")
        assert min(raw)==max(raw)==1 and info[0]=="CPU FP64"
    finally:
        worker.close()
