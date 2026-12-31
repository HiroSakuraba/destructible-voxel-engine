"""Run with python -B tests/test_forge_optics.py /path/to/dve_optics."""
import math
from pathlib import Path
import sys
import tempfile

sys.path.insert(0,str(Path(__file__).resolve().parents[1]/"tools"))
from forge_optics import Engine, PRESETS, part, encode, decode

with tempfile.TemporaryDirectory() as folder:
    worker=Engine(Path(sys.argv[1]).resolve(),folder)
    try:
        for name,preset in PRESETS.items():
            if preset is None:
                config,parts=decode(Path(__file__).parent/"data/forge_optics/iris.bench")
            else:
                pitch,nm,ev,items=preset
                config=(256,pitch,nm,ev,"auto")
                parts=[part(*item) for item in items]
            path=Path(folder)/"saved.bench"
            path.write_text(encode(config,parts),encoding="utf8")
            assert decode(path)==(config,parts)
            images,raw,info=worker.render(encode(*decode(path)))
            assert len(images)==(3 if preset is None else 2)
            assert len(raw)==3*config[0]**2 and max(raw)>min(raw)>=0
            assert math.isfinite(float(info[2]))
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
