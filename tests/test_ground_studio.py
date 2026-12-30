"""Run with Python and Tk on a desktop with a built Vulkan player."""
from pathlib import Path
import sys
import json
import shutil
import tkinter as tk

sys.path.insert(0,str(Path(__file__).resolve().parents[1]/"tools"))
import ground_studio as g

def main(player):
    root=tk.Tk()
    root.withdraw()
    ui=g.Studio(root,player,g.ROOT,auto=False)
    assert len(g.PROFILES)==40 and len(g.PRESETS)==45
    for group,names in g.COLLECTIONS.items():
        ui.group.set(group)
        ui.switch()
        assert ui.name.get()==names[0] and tuple(ui.picker["values"])==tuple(names)
    for name in g.PRESETS:
        ui.name.set(name)
        ui.choose()
        cfg=ui.values()
        assert cfg==g.preset(name)
        ui.set_values(json.loads(json.dumps(cfg)))
        assert ui.values()==cfg
        folder=ui.prepare()
        first=(folder/"walk.lua").read_text()
        backup=g.install(folder,cfg)
        assert backup.read_text()==first
        assert (folder/"walk.lua").read_text()==first
        g.run_player(player,folder,True)
        ui.show(folder)
        assert ui.image.width()==640 and ui.image.height()==360
        if len(sys.argv)>2:
            gallery=Path(sys.argv[2])
            gallery.mkdir(exist_ok=True,parents=True)
            shutil.copyfile(folder/"preview.png",gallery/(name+".png"))
        print(name,"PASS",flush=True)
    folder=ui.work/"1"
    cfg=g.preset("Rain garden")
    (folder/"Stone.dmesh").write_bytes(b"existing asset")
    try:
        g.install(folder,cfg)
    except ValueError:
        pass
    else:
        raise AssertionError("asset collision was allowed")
    assert (folder/"Stone.dmesh").read_bytes()==b"existing asset"
    root.destroy()

if __name__=="__main__":
    main(Path(sys.argv[1]).resolve())
