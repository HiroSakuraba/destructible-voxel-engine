"""Run with python -B tests/test_forge_optics.py /path/to/dve_optics."""
import math
from pathlib import Path
import sys
import tempfile

sys.path.insert(0,str(Path(__file__).resolve().parents[1]/"tools"))
from forge_optics import Engine, PRESETS, part, encode, decode, screen_focus

with tempfile.TemporaryDirectory() as folder:
    worker=Engine(Path(sys.argv[1]).resolve(),folder)
    try:
        for name,preset in PRESETS.items():
            if isinstance(preset,str):
                config,parts=decode(Path(__file__).parent/"data/forge_optics"/preset)
            else:
                pitch,nm,ev,items=preset
                config=(256,pitch,nm,ev,"auto")
                parts=[part(*item) for item in items]
            path=Path(folder)/"saved.bench"
            path.write_text(encode(config,parts),encoding="utf8")
            assert decode(path)==(config,parts)
            images,raw,info=worker.render(encode(*decode(path)))
            assert len(images)==(3 if preset=="iris.bench" else 2)
            assert len(raw)==3*config[0]**2 and max(raw)>min(raw)>=0
            assert math.isfinite(float(info[2]))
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
