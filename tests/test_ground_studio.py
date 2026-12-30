"""Run with Python and Tk on a desktop with a built Vulkan player."""
from pathlib import Path
import sys
import tkinter as tk

sys.path.insert(0,str(Path(__file__).resolve().parents[1]/"tools"))
import ground_studio as g

def main(player):
    root=tk.Tk()
    root.withdraw()
    ui=g.Studio(root,player,g.ROOT,auto=False)
    for name in g.PRESETS:
        ui.name.set(name)
        ui.choose()
        cfg=ui.values()
        assert cfg==g.preset(name)
        folder=ui.prepare()
        first=(folder/"walk.lua").read_text()
        backup=g.install(folder,cfg)
        assert backup.read_text()==first
        assert (folder/"walk.lua").read_text()==first
        g.run_player(player,folder,True)
        ui.show(folder)
        assert ui.image.width()==640 and ui.image.height()==360
        print(name,"PASS",flush=True)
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
