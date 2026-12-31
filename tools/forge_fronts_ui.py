"""Explore and export a native DVE arrival-time field from Forge Make."""
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path
import json
import subprocess
import tempfile
import tkinter as tk
from tkinter import filedialog

import numpy as np
from PIL import Image, ImageOps
from scipy.ndimage import zoom

import forge_fronts as ff
from forge_optics import BG,CARD,INK,SOFT,AQUA,GOLD,label,panel,combo
from forge_photonics_ui import action, control, line, note, picture


class Fronts:
    def __init__(self, parent, exe, part=None):
        self.win = w = tk.Toplevel(parent)
        w.title("DVE Forge    /    Material fronts")
        w.configure(bg=BG)
        self.exe = Path(exe)
        self.player = self.exe.with_name("dve_player"+self.exe.suffix)
        self.pool = ThreadPoolExecutor(1)
        w.protocol("WM_DELETE_WINDOW",self.close)
        self.job = self.q = self.timer = None
        self.version = 0
        self.part = None
        if part is not None:
            scale = min(1.,96/part.n)
            self.part = (zoom(part.cells,scale,order=0),zoom(part.mask,scale,order=0),part.width)
        top = line(w,12)
        label(top,"    FORGE    /    Material fronts",15,AQUA,True).pack(side="left")
        self.status = label(w,"",10,GOLD,wraplength=902)
        self.status.pack(side="bottom",anchor="w",padx=18,pady=10)
        body = line(w)
        left = panel(body)
        left.pack(side="left",fill="y",padx=(15,7))
        a = panel(left)
        a.pack(fill="both",expand=True,padx=12,pady=10)
        right = panel(body)
        right.pack(side="right",padx=(0,15),fill="both",expand=True)
        b = panel(right)
        b.pack(fill="both",expand=True,padx=12,pady=10)
        label(a,"01    Process",12,AQUA,True).pack(anchor="w")
        self.mode = combo(a,ff.NAMES,lambda _: self.queue(),30)
        self.mode.pack(fill="x",pady=5)
        self.help = note(a,"",317)
        inputs = ["Example stock"]
        if self.part:
            inputs += ["Make stock + painted sources","Make stock + preset sources"]
        self.source = combo(a,inputs,lambda _: self.queue(),30)
        self.source.pack(fill="x",pady=5)
        self.side = combo(a,["48","64","80","96","32"],lambda _:self.queue(),8)
        self.side.pack(anchor="w",pady=3)
        note(a,"Grid side for examples. Make inputs above 96³ are resampled to 96³ for preview and snapshot.",310)
        self.seed = control(a,"Seed",7,0,99,1,self.queue)
        self.variation = control(a,"Variation",1,0,2,.05,self.queue)
        self.limit = control(a,"Time span ×",1,.2,2,.05,self.retime)
        self.seconds = control(a,"Playback sec",10,3,30,1,lambda:None)
        r = line(a,8)
        action(r,"Run DVE",lambda:self.safe(self.launch),True)
        action(r,"Save",lambda:self.safe(self.save))
        action(r,"Snapshot to Make",lambda:self.safe(self.snapshot))
        note(a,"Playback time controls the animation speed. Time span changes how far the front goes. Snapshot creates a separate workpiece.",310)
        label(b,"02    Cutaway    /    X–Y",12,AQUA,True).pack(anchor="w")
        self.slice = label(b,"")
        self.slice.pack(pady=6)
        r = line(b)
        label(r,"Resistance",10,SOFT,width=18).pack(side="left")
        label(r,"Arrival time",10,SOFT,width=18).pack(side="left")
        label(r,"Remaining depth",10,SOFT).pack(side="left")
        r = line(b)
        self.maps = [label(r,"") for _ in range(3)]
        for m in self.maps:
            m.pack(side="left",padx=(0,8))
        self.depth = control(b,"Section Z %",50,0,100,1,self.draw)
        self.progress = control(b,"Elapsed %",55,0,100,1,self.draw)
        self.stats = note(b,"",499)
        self.draw()
        self.queue()

    def queue(self):
        self.help.configure(text=ff.HELP[self.mode.current()])
        self.version += 1
        self.q = None
        self.draw()
        self.status.configure(text="Solving the arrival field…")
        if self.timer:
            self.win.after_cancel(self.timer)
        self.timer = self.win.after(140,self.start)

    def start(self):
        self.timer = None
        if self.job is not None:
            self.timer = self.win.after(80,self.start)
            return
        self.stock = self.mask = None
        self.width = 64
        side = int(self.side.get())
        if self.source.current():
            self.stock,mask,self.width = self.part
            if self.source.current()==1:
                self.mask = mask
            side = len(self.stock)
        self.kind = self.mode.current()
        self.current = self.version
        self.job = self.pool.submit(ff.bake,self.exe,self.kind,side,int(self.seed.get()),
                                    self.variation.get(),self.stock,self.mask)
        self.win.after(50,self.poll)

    def poll(self):
        if not self.job.done():
            self.win.after(50,self.poll)
            return
        job,self.job = self.job,None
        if self.current != self.version:
            return
        try:
            self.speed,self.sources,self.arrival,self.end = job.result()
            self.solved = self.version
            self.retime()
            self.status.configure(text=f"{len(self.q)}³     /     {self.sources.sum():,} source cells     /     "
                "Bright areas resist more. Arrival goes from blue to gold. Dark cells are empty or unreachable.")
        except Exception as error:
            self.q = None
            self.draw()
            self.status.configure(text=str(error))

    def retime(self):
        if self.job is None and getattr(self,"solved",None)==self.version:
            self.horizon = self.end*self.limit.get()
            self.q = ff.encode(self.speed,self.arrival,self.horizon)
            self.draw()

    def draw(self):
        def image(item, pixels, size):
            picture(item,ImageOps.pad(Image.fromarray(np.uint8(pixels)),size,method=Image.Resampling.NEAREST,color=BG))
        if self.q is None:
            picture(self.slice,Image.new("RGB",(500,234),BG))
            for m in self.maps:
                picture(m,Image.new("RGB",(160,110),BG))
            self.stats.configure(text="")
            return
        n = len(self.q)
        z = round(self.depth.get()*(n-1)/100)
        t = self.progress.get()/100
        state = ff.state(self.q,self.kind,t)
        palette = np.array([[11,16,22],[(193,119,62),(158,174,195),(203,177,136),
                          (151,96,56),(144,212,249)][self.kind],
                          [(90,242,193),(255,156,59),(110,81,50),(255,112,25),(48,143,198)][self.kind],
                          (151,58,26) if self.kind==1 else (43,35,35)])
        image(self.slice,palette[state[::-1,z]],(500,234))
        speed = self.speed[::-1,z]
        resistance = np.divide(1,speed,out=np.zeros_like(speed),where=speed>0)
        image(self.maps[0],resistance[...,None]*[171,198,249]/max(1.e-8,resistance.max()),(160,110))
        q = self.q[::-1,z]
        v = np.minimum(1,q/65533.)[...,None]
        col = (1-v)*[43,137,234]+v*[255,194,88]
        col[q>=65534] = [11,16,22]
        image(self.maps[1],col,(160,110))
        image(self.maps[2],np.count_nonzero(state,axis=0)[...,None]/n*[108,228,203],(160,110))
        self.stats.configure(text=f"Time    {t*self.horizon:.2f} / {self.horizon:.2f}      "
                             f"Active    {(state==2).sum():,}      Remaining    {np.count_nonzero(state):,}")

    def safe(self, fn):
        try:
            if self.q is None:
                raise ValueError("Wait for a valid solve")
            fn()
        except Exception as error:
            self.status.configure(text=str(error))

    def export(self,folder):
        path = folder/"front.dvefront"
        ff.write(path,self.kind,self.q,int(self.seconds.get()))
        return path

    def save(self):
        base = filedialog.askdirectory(parent=self.win)
        if base:
            folder = Path(tempfile.mkdtemp(prefix="Front-",dir=base))
            path = self.export(folder)
            np.savez_compressed(folder/"fields.npz",speed=self.speed,sources=self.sources,
                                arrival=self.arrival,horizon=self.horizon)
            settings = dict(process=ff.NAMES[self.kind],side=len(self.q),seed=self.seed.get(),
                            variation=self.variation.get(),span=self.limit.get(),duration=self.seconds.get())
            (folder/"settings.json").write_text(json.dumps(settings,indent=2),encoding="utf8")
            ff.player_args(self.player,path)
            self.status.configure(text=str(path))

    def launch(self):
        folder = Path(tempfile.mkdtemp(prefix="dve-front-"))
        path = self.export(folder)
        with (folder/"player.log").open("w") as log:
            subprocess.Popen(ff.player_args(self.player,path),stdout=log,stderr=subprocess.STDOUT,
                             creationflags=getattr(subprocess,"CREATE_NO_WINDOW",0))
        self.status.configure(text=str(path))

    def snapshot(self):
        from forge_manufacturing_ui import Works
        volume = ff.snapshot(self.q,self.kind,self.progress.get()/100,self.stock)
        mask = np.max(self.sources,axis=0).astype(np.uint8)*255
        self.snapshot_ui = Works(tk.Toplevel(self.win),self.exe,volume,mask,self.width,
                                 mask_title="Use front sources",source_title="Front snapshot")

    def close(self):
        self.pool.shutdown(wait=False,cancel_futures=True)
        self.win.destroy()
