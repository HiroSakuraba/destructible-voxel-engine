"""DVE Forge optical bench. Standard Python Tk plus Pillow, with a DVE C++ worker."""
import argparse
import array
import concurrent.futures
import math
import os
from pathlib import Path
import shutil
import subprocess
import tempfile
import tkinter as tk
from tkinter import ttk, filedialog, messagebox
from PIL import Image, ImageTk, ImageGrab

BG, CARD, RAISED, INK, SOFT, AQUA, GOLD = (
    "#0b1016", "#141e28", "#223141", "#e9f3fc", "#99afc3", "#62e5c2", "#ffca82")
MATERIALS = ("N-BK7   /   crown", "N-SF11   /   flint", "Fused silica")
# Label, property labels and slider limits, initial values. Lengths in micrometres.
PARTS = {
    "beam": ("Gaussian beam", ("Radius", 1, 300), None, 55, 0),
    "aperture": ("Iris", ("Diameter", 1, 450), ("Central stop", 0, 200), 95, 0),
    "lens": ("Thin lens", ("Focal length", 25, 2000), ("Diameter", 1, 400), 260, 85),
    "wedge": ("Glass wedge", ("Slope · mrad", -200, 200), ("Angle · degrees", -180, 180), 90, 0),
    "relief": ("Ripple plate", ("Period", 2, 100), ("Relief amplitude", 0, 4), 28, 1.4),
    "grating": ("Grating", ("Period", .3, 32), ("Angle · degrees", -180, 180), 6, 0),
    "slits": ("Double slit", ("Separation", 1, 80), ("Slit width", .2, 18), 12, 3),
    "space": ("Travel", ("Distance", 0, 1500), None, 150, 0),
    "target": ("Resolution plate", ("Finest pitch", .5, 5), None, 1, 0),
    "objective": ("Objective", ("Defocus", -12, 12), ("Numerical aperture", .02, .95), 0, .42),
    "image": ("Image mask", None, None, 0, 0),
    "plate": ("DVE glass", None, None, 0, 0),
    "fresnel": ("Fresnel lens", ("Focal length",25,2000), ("Diameter",1,400),220,90),
    "zones": ("Zone plate", ("Focal length",25,2000), ("Diameter",1,400),220,90),
    "blaze": ("Blazed grating", ("Period",.3,32), ("Angle · degrees",-180,180),6,0),
    "phasegrating": ("Phase grating", ("Period",.3,32), ("Angle · degrees",-180,180),6,0)
}
PRESETS = {
    "Iris  /  DVE glass": "iris.bench",
    "Microscope": "microscope.bench",
    "Telescope": "telescope.bench",
    "Camera": "camera.bench",
    "Slide projector": "projector.bench",
    "Spectral pool": (.5, 0, 0, [("beam", 84), ("relief", 34, 1.65, 1), ("space", 88)]),
    "Chromatic focus": (.85, 0, -4, [("beam", 42), ("lens", 270, 90, 1), ("space", 261)]),
    "Twin slits": (.5, 532, 2, [("beam", 24), ("slits", 9, 2), ("space", 110)]),
    "Ninth Window": (.1, 450, 1, [("target", 1), ("objective", 0, .54)]),
    "Prism split": (1.4, 0, 2, [("beam", 10), ("wedge", 172, 0, 1), ("space", 720)]),
    "Annular focus": (.9, 532, -3, [("aperture", 92, 56), ("lens", 310, 100), ("space", 304)]),
    "Fresnel focus": (.5,532,-5,[("fresnel",220,90),("space",220)]),
    "Zone plate": (.5,532,-3,[("zones",220,90),("space",220)]),
    "Blazed spectrum": (.625,0,-3,[("beam",34),("blaze",5,0),("lens",290,98),("space",290)]),
    "Phase orders": (.625,532,-3,[("beam",34),("phasegrating",6,20),("lens",270,98),("space",270)]),
    "Self imaging": (.625, 532, 1, [("grating", 5), ("space", 93.98)])
}

def part(t, a=None, b=None, g=0, path=""):
    return [t, PARTS[t][3] if a is None else a, PARTS[t][4] if b is None else b, g, path]

def encode(config, elements):
    rows = ["DVE_WAVE_1 " + " ".join(map(str, config))]
    for t, a, b, g, path in elements:
        rows.append(f"{t} {a} {b} {g} {path}".rstrip())
    return "\n".join(rows) + "\n"

def preset_config(pitch,nm,ev,items):
    side=512 if any(e[0] in ("fresnel","zones","blaze","phasegrating") for e in items) else 256
    return side,pitch,nm,ev,"auto"


def decode(path):
    rows = path.read_text(encoding="utf8").splitlines()
    tag, n, pitch, nm, ev, mode = rows[0].split()
    config = int(n), float(pitch), float(nm), float(ev), mode
    if (tag != "DVE_WAVE_1" or int(n) not in (32,64,128,256,512,1024,2048)
            or not .01 <= float(pitch) <= 10000 or not -24 <= float(ev) <= 24
            or not (float(nm)==0 or 380 <= float(nm) <= 780) or mode not in ("cpu","vulkan","auto")):
        raise ValueError("Invalid bench header")
    parts = []
    for row in rows[1:]:
        if not row.strip() or row.startswith("#"):
            continue
        t,a,b,g,*p = row.split(maxsplit=4)
        if int(g) not in range(3) or not all(math.isfinite(float(v)) for v in [a,b]) or t not in PARTS:
            raise ValueError("Invalid component")
        parts.append(part(t,float(a),float(b),int(g),str((path.parent/p[0]).resolve()) if p else ""))
    if len(parts)>32:
        raise ValueError("Maximum of 32 components")
    return config,parts

def screen_focus(elements):
    """Paraxial focus at the nominal lens wavelength, in micrometres."""
    u,f=next(e[1] for e in elements if e[0]=="space"), next(e[1] for e in reversed(elements) if e[0]=="lens")
    if not u>f>0:
        return None
    v=f*u/(u-f)
    return v,-v/u

class Engine:
    def __init__(self, exe, folder):
        self.folder = Path(folder)
        self.process = subprocess.Popen([str(exe), "--serve", str(folder)], stdin=subprocess.PIPE,
            stdout=subprocess.PIPE, text=True, creationflags=getattr(subprocess,"CREATE_NO_WINDOW",0))

    def render(self, text):
        f=self.folder
        (f/"input.bench").write_text(text,encoding="utf8")
        self.process.stdin.write("render\n")
        self.process.stdin.flush()
        reply=self.process.stdout.readline().strip()
        if reply!="OK":
            raise RuntimeError(reply or "Worker stopped")
        raw=array.array("f")
        raw.frombytes((f/"sensor.f32").read_bytes())
        info=(f/"report.txt").read_text().splitlines()
        names=["sensor.png","phase.png"]
        if "Geometric comparison available." in info:
            names.append("rays.png")
            info.remove("Geometric comparison available.")
        images=[]
        for name in names:
            with Image.open(f/name) as im:
                images.append(im.convert("RGB"))
        return images,raw,info

    def close(self):
        try:
            if self.process.stdin:
                self.process.stdin.close()
        except OSError:
            pass
        try:
            self.process.wait(timeout=10)
        except subprocess.TimeoutExpired:
            self.process.terminate()
            try:
                self.process.wait(timeout=3)
            except subprocess.TimeoutExpired:
                self.process.kill()
                self.process.wait(timeout=3)
        finally:
            if self.process.stdout:
                self.process.stdout.close()

def panel(parent, bg=CARD):
    return tk.Frame(parent,bg=bg)

def label(parent, text, size=10, color=INK, bold=False, **kw):
    return tk.Label(parent, text=text, bg=parent["bg"], fg=color,
        font=("Segoe UI",size,"bold" if bold else "normal"),anchor="w",**kw)

def button(parent, text, action, primary=False):
    return tk.Button(parent, text=text, command=action, bg=AQUA if primary else RAISED,
        fg=BG if primary else INK, activebackground=GOLD,activeforeground=BG,
        font=("Segoe UI",10,"bold"),relief="flat",bd=0,padx=10,pady=6,cursor="hand2")

def combo(parent, choices, callback, width=16):
    box=ttk.Combobox(parent,values=choices,state="readonly",width=width,font=("Segoe UI",10))
    box.current(0)
    box.bind("<<ComboboxSelected>>",lambda _:callback(box.get()))
    return box

class BenchUI:
    def __init__(self, win, engine, smoke=None):
        self.win,self.engine,self.smoke=win,engine,smoke
        self.pool=concurrent.futures.ThreadPoolExecutor(max_workers=1)
        self.future=self.timer=None
        self.version=0
        self.result=self.reference=None
        self.lock=tk.BooleanVar(value=False)
        self.phase=False
        self.rays=False
        win.configure(bg=BG)
        win.title("DVE Forge   /   Optical bench")
        win.geometry("1240x810")
        win.minsize(1070,735)
        style=ttk.Style()
        style.theme_use("clam")
        style.configure("TCombobox",padding=5,fieldbackground=RAISED,foreground=INK,
            arrowcolor=AQUA,background=RAISED,bordercolor=RAISED)
        style.map("TCombobox",fieldbackground=[("readonly",RAISED)],selectbackground=[("readonly",RAISED)],
                  selectforeground=[("readonly",INK)])
        top=panel(win,BG);top.pack(fill="x",padx=20,pady=14)
        label(top,"DVE   /   FORGE",14,AQUA,True).pack(side="left")
        label(top,"   Optical bench",14).pack(side="left")
        self.presets=combo(top,list(PRESETS),self.preset,19)
        self.presets.pack(side="left",padx=22)
        self.room=None
        self.room_job=None
        self.room_dirty=False
        for text,fn in (("Export",self.export),("Save bench",self.save),("Open",self.open),("Room",self.open_room),("Cameras",self.open_cameras),("Inverse",self.open_inverse),("Make",self.open_manufacturing)):
            button(top,text,fn,text=="Export").pack(side="right",padx=4)
        self.status=label(win,"Preparing field",10,GOLD,wraplength=1020,justify="left")
        self.status.pack(side="bottom",fill="x",padx=22,pady=9)
        main=panel(win,BG);main.pack(fill="both",expand=True,padx=18)
        left=panel(main);left.pack(side="left",fill="y")
        right=panel(main);right.pack(side="right",fill="y")
        mid=panel(main);mid.pack(fill="both",expand=True,padx=12)
        label(left,"01    Optical path",12,INK,True).pack(fill="x",padx=14,pady=11)
        label(left,"Plane wave    /    normal incidence",9,SOFT).pack(anchor="w",padx=14)
        self.stack=tk.Listbox(left,width=27,height=9,selectmode="browse",exportselection=False,
            bg=CARD,fg=INK,selectbackground=RAISED,selectforeground=AQUA,font=("Segoe UI",11),
            activestyle="none",highlightthickness=0,relief="flat")
        self.stack.pack(padx=10,pady=7,fill="both",expand=True)
        self.rail=tk.Canvas(left,bg=BG,highlightthickness=0,width=215,height=86)
        self.rail.pack(fill="x",padx=13,pady=(0,10))
        self.rail.bind("<Configure>",lambda _:self.diagram())
        self.rail.bind("<Button-1>",self.pick)
        self.stack.bind("<ButtonPress-1>",lambda e:setattr(self,"origin",self.stack.nearest(e.y)))
        self.stack.bind("<ButtonRelease-1>",self.drop)
        self.stack.bind("<<ListboxSelect>>",lambda _:self.select())
        row=panel(left);row.pack(padx=12,fill="x",pady=4)
        for title,op in (("Up",-1),("Down",1),("Remove",0)):
            button(row,title,lambda d=op:self.move(d)).pack(side="left",padx=2,expand=True,fill="x")
        row=panel(left);row.pack(padx=12,fill="x",pady=6)
        self.new=combo(row,[v[0] for v in PARTS.values()],lambda _:None,15)
        self.new.pack(side="left",fill="x",expand=True)
        button(row,"+ Add",self.add,True).pack(side="left",padx=4)
        self.props=panel(left);self.props.pack(fill="both",padx=14,pady=8)
        row=panel(mid);row.pack(fill="x",padx=14,pady=12)
        label(row,"02    Sensor",12,INK,True).pack(side="left")
        self.toggle=button(row,"Show phase",self.flip);self.toggle.pack(side="right")
        self.raybutton=button(row,"Ray split",self.split)
        self.raybutton.pack(side="right")
        self.pin=button(row,"Pin left half",self.compare);self.pin.pack(side="right",padx=6)
        self.read=label(mid,"Move over the image to probe intensity",9,SOFT)
        self.read.pack(side="bottom",pady=8)
        self.chart=tk.Canvas(mid,bg=BG,height=62,highlightthickness=0)
        self.chart.pack(side="bottom",fill="x",padx=16)
        self.view=tk.Canvas(mid,bg=BG,highlightthickness=0,width=400,height=380)
        self.view.pack(expand=True,fill="both",padx=14,pady=(0,10))
        self.view.bind("<Configure>",lambda _:self.draw())
        self.view.bind("<Motion>",self.probe)
        label(right,"03    Acquisition",12,INK,True).pack(fill="x",padx=15,pady=12)
        self.settings=panel(right);self.settings.pack(padx=15,fill="x")
        self.stats=label(right,"",10,AQUA,justify="left")
        self.stats.pack(padx=15,pady=12,anchor="w")
        self.focus=button(right,"",self.focus_screen)
        self.note=label(right,"Scalar wave model in air.\nLengths in micrometres.\nField edges repeat periodically.",9,SOFT,justify="left")
        self.note.pack(padx=15,pady=6,anchor="w")
        button(right,"Holograms + projection",self.open_holograms,True).pack(side="bottom",fill="x",padx=14,pady=10)
        button(right,"Optical manufacturing",self.open_photonics).pack(side="bottom",fill="x",padx=14)
        self.preset(next(iter(PRESETS)))
        win.after(30,self.poll)

    def preset(self,name):
        if isinstance(PRESETS[name],str):
            conf,self.elements=decode(Path(__file__).resolve().parents[1]/"tests/data/forge_optics"/PRESETS[name])
            self.reset(conf)
            return
        pitch,nm,ev,items=PRESETS[name]
        self.elements=[part(*entry) for entry in items]
        self.reset(preset_config(pitch,nm,ev,items))

    def reset(self,conf):
        self.config=list(conf)
        self.phase=self.rays=False
        self.toggle.configure(text="Show phase")
        self.raybutton.configure(text="Ray split")
        self.reference=None
        self.pin.configure(text="Pin left half")
        self.refresh(len(self.elements)-1)
        self.acquisition()
        self.request()

    def slider(self,parent,title,lo,hi,initial,change):
        row=panel(parent);row.pack(fill="x",pady=(7,0))
        label(row,title,9,SOFT).pack(side="left")
        entry=tk.Entry(row,bg=RAISED,fg=INK,insertbackground=INK,width=9,relief="flat",
                       justify="center",font=("Consolas",10))
        entry.pack(side="right",ipady=3)
        entry.insert(0,f"{initial:g}")
        scale=tk.Scale(parent,from_=lo,to=hi,orient="horizontal",showvalue=False,bd=0,
            resolution=.01 if hi-lo<150 else .1,length=215,sliderlength=15,width=10,
            highlightthickness=0,bg=AQUA,troughcolor=RAISED,activebackground=GOLD,relief="flat")
        scale.set(initial)
        def slide(s):
            entry.delete(0,"end");entry.insert(0,s);change(float(s))
        def commit(_):
            try:
                x=float(entry.get())
                if not math.isfinite(x):raise ValueError
                scale.configure(command="")
                scale.set(x)
                scale.update_idletasks()
                scale.configure(command=slide)
                change(x)
            except ValueError:
                self.status.configure(text="Enter a finite number and press Return.")
        scale.configure(command=slide)
        entry.bind("<Return>",commit)
        scale.pack(fill="x",pady=4)

    def acquisition(self):
        p=self.settings
        for w in p.winfo_children():w.destroy()
        n,dx,nm,ev,backend=self.config
        def setval(i,v):
            self.config[i]=v
            self.request()
        def source(name):
            setval(2,0 if name=="Three bands" else 532)
            self.acquisition()
        mode=combo(p,["Three bands","Monochrome"],source)
        mode.current(int(nm!=0));mode.pack(fill="x")
        if nm:
            self.slider(p,"Wavelength · nm",380,780,nm,lambda v:setval(2,v))
        else:
            label(p,"638  /  532  /  450 nm",10,AQUA).pack(anchor="w",pady=8)
        label(p,"Samples per side",9,SOFT).pack(anchor="w",pady=(9,3))
        def resize(s):
            new_n=int(s)
            if self.lock.get():
                new_dx=self.config[1]*self.config[0]/new_n
                if not .01<=new_dx<=10000:
                    grid.set(str(self.config[0]))
                    self.status.configure(text="Pitch outside range. Unlock field width first.")
                    return
                self.config[1]=new_dx
            setval(0,new_n)
            self.acquisition()
        grid=combo(p,[64,128,256,512,1024,2048],resize)
        grid.set(str(n));grid.pack(fill="x")
        tk.Checkbutton(p,text="Keep width when resizing",variable=self.lock,anchor="w",
                       bg=CARD,fg=SOFT,selectcolor=BG,activebackground=CARD,
                       activeforeground=AQUA,font=("Segoe UI",9)).pack(fill="x")
        self.slider(p,"Sample pitch",.05,4,dx,lambda v:setval(1,v))
        self.slider(p,"Exposure · EV",-12,8,ev,lambda v:setval(3,v))
        label(p,"Fourier backend",9,SOFT).pack(anchor="w",pady=(9,3))
        solver=combo(p,["auto","vulkan","cpu"],lambda s:setval(4,s))
        solver.set(backend);solver.pack(fill="x")
        label(p,"Type a value and press Enter\nto go beyond a slider.",9,SOFT,justify="left").pack(anchor="w",pady=10)

    def instrument(self):
        return {
            ("image","space","lens","space"): "projector",
            ("image","lens","space","lens","aperture","space"): "camera",
            ("image","objective"): "microscope",
            ("grating","lens","space"): "telescope",
        }.get(tuple(e[0] for e in self.elements))

    def station(self,i):
        names={
            "projector": ("Slide","Slide to lens","Projection lens","Lens to screen"),
            "camera": ("Subject","Condenser","Subject distance","Camera lens","Iris","Sensor distance"),
            "microscope": ("Specimen","Objective"),
            "telescope": ("Test grating","Objective lens","Focal plane"),
        }
        if self.instrument():
            return names[self.instrument()][i]
        return PARTS[self.elements[i][0]][0]

    def refresh(self,idx):
        self.stack.delete(0,"end")
        for i in range(len(self.elements)):
            self.stack.insert("end",f"  {i+1:02}    {self.station(i)}")
        if self.elements:
            self.stack.selection_set(idx)
            self.stack.see(idx)
        self.select()

    def diagram(self):
        rail=self.rail
        rail.delete("all")
        w=rail.winfo_width()
        rail.create_text(10,13,text="PATH   /   SELECT A STATION",anchor="w",fill=SOFT,font=("Segoe UI",8))
        rail.create_line(8,49,w-8,49,arrow="last",fill="#457982")
        for j,(kind,*_) in enumerate(self.elements):
            x=(j+1)*w/(len(self.elements)+1)
            color=AQUA if j in self.stack.curselection() else SOFT
            if kind=="space":
                rail.create_line(x-11,49,x+11,49,arrow="both",fill=color)
            elif kind in ("lens","objective"):
                rail.create_oval(x-6,31,x+6,67,fill=RAISED,outline=color,width=2)
            elif kind=="wedge":
                rail.create_polygon(x-6,64,x+7,64,x-3,31,outline=color,fill=RAISED)
            elif kind=="beam":
                rail.create_polygon(x-9,44,x+7,36,x+7,62,x-9,54,fill=color)
            elif kind in ("iris","aperture","slits"):
                for a,b in ((30,44),(54,68)):
                    rail.create_rectangle(x-2,a,x+2,b,fill=color)
            else:
                rail.create_rectangle(x-5,32,x+5,66,outline=color,fill=RAISED)
                for y in range(36,66,7):rail.create_line(x-4,y,x+4,y-3,fill=color)
            if len(self.elements)<=10:
                rail.create_text(x,76,text=str(j+1),fill=color,font=("Consolas",8))
    def pick(self,event):
        if self.elements:
            j=round(event.x*(len(self.elements)+1)/self.rail.winfo_width())-1
            self.refresh(min(max(0,j),len(self.elements)-1))
    def drop(self,event):
        if not self.elements or not hasattr(self,"origin"):return
        j=self.stack.nearest(event.y)
        i=self.origin
        del self.origin
        if i!=j and i<len(self.elements):
            self.elements.insert(j,self.elements.pop(i))
            self.refresh(j)
            self.request()

    def focus_screen(self):
        kind=self.instrument()
        if kind=="microscope":
            self.elements[-1][1]=0
        elif kind=="telescope":
            self.elements[-1][1]=self.elements[1][1]
        elif kind in ("camera","projector"):
            target=screen_focus(self.elements)
            if not target:return
            self.elements[-1][1]=target[0]
        else:return
        self.refresh(len(self.elements)-1)
        self.request()

    def replace_slide(self):
        path=filedialog.askopenfilename(filetypes=[("Slide","*.png *.ppm *.pgm")])
        if path:
            self.elements[0][4]=path
            self.refresh(0)
            self.request()

    def select(self):
        self.diagram()
        p=self.props
        for w in p.winfo_children():w.destroy()
        if not self.stack.curselection():return
        i=self.stack.curselection()[0]
        item=self.elements[i]
        t=item[0]
        label(p,self.station(i),11,AQUA,True).pack(anchor="w")
        if self.instrument() and i==0 and t=="image":
            button(p,"Replace "+self.station(0).lower(),self.replace_slide).pack(fill="x",pady=6)
        def update(k,v):
            item[k]=v
            self.request()
        for k,spec in enumerate(PARTS[t][1:3],1):
            if spec:
                name,lo,hi=spec
                if t=="space":hi=max(500 if self.instrument() else hi,item[k]*1.5)
                self.slider(p,name,lo,hi,item[k],lambda val,j=k:update(j,val))
        if t in ("lens","relief","wedge","plate","fresnel","blaze","phasegrating"):
            mat=combo(p,MATERIALS,lambda name:update(3,MATERIALS.index(name)))
            mat.current(item[3]);mat.pack(fill="x",pady=7)
        if item[4]:label(p,Path(item[4]).name,9,SOFT,wraplength=205).pack(anchor="w")

    def add(self):
        if len(self.elements)>=32:return
        t=list(PARTS)[self.new.current()]
        path=""
        if t in ("image","plate"):
            path=filedialog.askopenfilename(filetypes=[("Optical input","*.dveglass" if t=="plate" else "*.png *.ppm *.pgm")])
            if not path:return
        self.elements.append(part(t,path=path))
        self.refresh(len(self.elements)-1)
        self.request()

    def move(self,d):
        if not self.stack.curselection():return
        i=self.stack.curselection()[0]
        j=max(0,min(len(self.elements)-1,i+d))
        item=self.elements.pop(i)
        if d:self.elements.insert(j,item)
        self.refresh(min(j,len(self.elements)-1))
        self.request()

    def request(self):
        kind=self.instrument()
        if kind in ("camera","projector"):
            target=screen_focus(self.elements)
            if target:
                v,m=target
                self.focus.configure(text=f"Set focus {v:.4g} \u00b5m  ({m:.3g}\u00d7)",state="normal")
            else:
                self.focus.configure(text="Object must be beyond f",state="disabled")
        elif kind=="microscope":
            self.focus.configure(text="Reset defocus",state="normal")
        elif kind=="telescope":
            self.focus.configure(text="Set focal plane",state="normal" if self.elements[1][1]>0 else "disabled")
        if kind:
            self.focus.pack(before=self.note,padx=15,pady=4,fill="x")
        else:
            self.focus.pack_forget()
        wave=(self.config[2] or 532)*.001
        hint="Scalar wave model in air.\nLengths in micrometres.\nField edges repeat periodically."
        if kind=="microscope" and self.elements[-1][2]>0:
            limit=wave/self.elements[-1][2]
            hint=f"Coherent cutoff period\n{limit:.3g} um at {wave*1000:g} nm"
        if kind=="telescope" and self.elements[0][1]>0 and self.elements[1][2]>0:
            ratio=wave/self.elements[0][1]
            angle=f"{1000*math.asin(ratio):.3g} mrad" if ratio<=1 else "evanescent"
            hint=f"First order  {angle}\nRayleigh  {1220*wave/self.elements[1][2]:.3g} mrad"
        self.note.configure(text=hint)
        self.version+=1
        self.dirty=True
        self.valid=False
        self.status.configure(text="Calculating new field ...")

    def open_photonics(self):
        try:
            from forge_photonics_ui import Photonics
        except ImportError as exc:
            messagebox.showerror("Optical manufacturing",str(exc),parent=self.win)
            return
        exe=Path(self.engine.process.args[0])
        self.photonics=Photonics(self.win,exe.with_name("dve_player"+exe.suffix))

    def open_holograms(self):
        try:
            import numpy as np
            from forge_hologram_ui import Holograms
        except ImportError as error:
            messagebox.showerror("Holograms", str(error), parent=self.win)
            return
        player=Path(self.engine.process.args[0]).with_name("dve_player.exe" if os.name=="nt" else "dve_player")
        sensor=None
        if self.valid and self.result:
            side=self.result[0][0].width
            sensor=np.asarray(self.result[1]).reshape(side,side,3)
        self.holograms=Holograms(self.win,player,sensor)

    def open_manufacturing(self):
        try:
            from forge_manufacturing_ui import Works, sensor_mask
        except ImportError as exc:
            messagebox.showerror("Manufacturing",f"Requires NumPy, SciPy and scikit-image. {exc}")
            return
        exe=Path(self.engine.process.args[0])
        mask=sensor_mask(self.result[1],self.result[0][0].width) if self.valid and self.result else None
        self.factory=Works(tk.Toplevel(self.win),exe.with_name("dve_inverse_export"+exe.suffix),mask=mask)

    def open_inverse(self):
        try:
            from forge_inverse_ui import Studio
        except ImportError as exc:
            messagebox.showerror("Inverse designer",f"Requires NumPy, SciPy and scikit-image. {exc}")
            return
        exe=Path(self.engine.process.args[0])
        self.inverse=Studio(tk.Toplevel(self.win),exe.with_name("dve_inverse_export"+exe.suffix))

    def open_cameras(self):
        from forge_camera_ui import open_library
        self.library=open_library(self.win,self.engine.process.args[0])

    def open_room(self):
        if self.room:
            self.room.lift()
            return
        try:
            from forge_room import render
        except ImportError as exc:
            messagebox.showerror("Room preview",f"Install NumPy for the room preview. {exc}")
            return
        self.render_room=render
        self.room=tk.Toplevel(self.win,bg=BG)
        self.room.title("DVE Forge   /   Projection room")
        def close():
            self.room.destroy()
            self.room=None
        self.room.protocol("WM_DELETE_WINDOW",close)
        top=panel(self.room)
        top.pack(fill="x",padx=12,pady=10)
        label(top,"Projection room",13,AQUA,True).pack(side="left",padx=12)
        self.room_status=label(top,"Waiting for sensor",10,SOFT)
        self.room_status.pack(side="right",padx=12)
        self.room_view=tk.Label(self.room,bg=BG)
        self.room_view.pack(padx=12)
        controls=panel(self.room)
        controls.pack(fill="x",padx=12,pady=10)
        self.room_params=[0,24,False,True]
        def set_param(i,value):
            self.room_params[i]=max(-3,min(3,value)) if i==0 else max(-65,min(65,value)) if i==1 else value
            self.room_dirty=True
        for i,(title,lo,hi) in enumerate((("Aim (m)",-3,3),("Panel (degrees)",-65,65))):
            col=panel(controls)
            col.pack(side="left",padx=10,fill="x",expand=True)
            self.slider(col,title,lo,hi,self.room_params[i],lambda v,k=i:set_param(k,v))
        mode=combo(controls,["Slide","Reveal"],lambda v:set_param(2,v=="Reveal"),9)
        mode.pack(side="left",padx=6)
        block=combo(controls,["Blocks on","Blocks off"],lambda v:set_param(3,v=="Blocks on"),11)
        block.pack(side="left",padx=6)
        self.room_dirty=True

    def poll_room(self):
        if self.room_job and self.room_job.done():
            job,self.room_job=self.room_job,None
            if self.room and not self.room_dirty:
                try:
                    self.room_image=ImageTk.PhotoImage(job.result())
                    self.room_view.configure(image=self.room_image)
                    self.room_status.configure(text="Sensor crop   /   CPU preview")
                    if self.smoke:self.win.after(250,self.capture)
                except Exception as exc:
                    self.room_status.configure(text=str(exc))
                    if self.smoke:
                        self.failed=str(exc)
                        self.win.destroy()
        if self.room and self.valid and self.room_dirty and not self.room_job:
            self.room_status.configure(text="Updating ...")
            self.room_dirty=False
            self.room_job=self.pool.submit(self.render_room,self.result[0][0],*self.room_params)

    def poll(self):
        self.poll_room()
        if self.future and self.future.done():
            f,self.future=self.future,None
            if self.active==self.version:
                try:
                    self.result=f.result()
                    self.valid=True
                    self.room_dirty=True
                    available=len(self.result[0])==3
                    self.rays=self.rays and available
                    self.raybutton.configure(state="normal" if available else "disabled",
                                             text="Wave only" if self.rays else "Ray split")
                    engine,ms,peak,mean,*warnings=self.result[2]
                    self.stats.configure(text=f"{engine}    /    {float(ms):.1f} ms\nField width    {self.config[0]*self.config[1]:g} µm\nPeak    {float(peak):.4g}    Mean    {float(mean):.4g}")
                    self.status.configure(text="   ".join(warnings) or "Ready    /    Relative intensity, unit incident plane wave. Pin a view to compare changes.")
                    self.draw()
                    if self.smoke and not self.room:self.win.after(300,self.capture)
                except Exception as e:
                    self.status.configure(text=f"Previous image retained. {e}")
                    if self.smoke:
                        self.failed=str(e)
                        self.win.destroy()
                        return
        if self.future is None and self.dirty:
            self.dirty=False
            self.active=self.version
            self.future=self.pool.submit(self.engine.render,encode(self.config,self.elements))
        self.win.after(35,self.poll)

    def capture(self):
        if len(self.result[0])==3:
            self.split()
            self.win.update_idletasks()
        w=self.room or self.win
        try:
            ImageGrab.grab(window=w.winfo_id()).save(self.smoke)
        except Exception as exc:
            self.failed=str(exc)
        self.win.destroy()

    def draw(self):
        if not self.result:return
        image=self.result[0][int(self.phase)]
        side=min(self.view.winfo_width(),self.view.winfo_height())
        if side<2:return
        self.side=side
        self.ox=(self.view.winfo_width()-side)//2
        self.oy=(self.view.winfo_height()-side)//2
        screen=image.resize((side,side),Image.Resampling.BILINEAR)
        if self.rays or self.reference:
            prev=(self.result[0][2] if self.rays else self.reference[int(self.phase)]).resize((side,side))
            screen.paste(prev.crop((0,0,side//2,side)),(0,0))
        self.photo=ImageTk.PhotoImage(screen)
        self.view.delete("all")
        self.view.create_image(self.ox,self.oy,image=self.photo,anchor="nw")
        if self.rays or self.reference:
            self.view.create_line(self.ox+side//2,self.oy,self.ox+side//2,self.oy+side,fill=AQUA)
            for x,name in [(self.ox+14,"RAYS" if self.rays else "PINNED"),(self.ox+side//2+14,"WAVE" if self.rays else "LIVE")]:
                self.view.create_rectangle(x-5,self.oy+9,x+60,self.oy+33,fill=BG,outline="")
                self.view.create_text(x,self.oy+21,anchor="w",text=name,fill=AQUA,font=("Segoe UI",9,"bold"))
        self.profile(image.width//2)
        self.read.configure(text=("Phase hue at 532 nm" if self.config[2]==0 else "Phase hue at source wavelength")+
                            "    /    Chart shows intensity" if self.phase else
                            "Intensity across centre row    /    Move to inspect a row")

    def profile(self,y):
        c=self.chart
        c.delete("all")
        width=c.winfo_width()
        n=self.result[0][0].width
        data=self.result[1][y*3*n:(y+1)*3*n]
        peak=max(max(data),1.e-10)
        for k,color in enumerate(["#ff8978","#7aefac","#68b7ff"]):
            pts=[(i*(width-1)/(n-1),57-52*data[i*3+k]/peak) for i in range(n)]
            c.create_line(pts,fill=color,width=1.4)

    def probe(self,e):
        if not self.result or not hasattr(self,"side"):return
        n=self.result[0][0].width
        x,y=(e.x-self.ox)*n//self.side,(e.y-self.oy)*n//self.side
        if not (0<=x<n and 0<=y<n):return
        if (self.reference or self.rays) and x<n//2:
            self.read.configure(text="Reference    /    Probe the live half on the right")
            return
        self.profile(y)
        k=3*(y*n+x)
        rgb=self.result[1][k:k+3]
        self.read.configure(text=f"Pixel {x}, {y}     /     Linear RGB   "+"   ".join(f"{v:.3g}" for v in rgb))

    def split(self):
        if not self.result or len(self.result[0])!=3:return
        self.reference=None
        self.pin.configure(text="Pin left half")
        self.rays=not self.rays
        self.raybutton.configure(text="Wave only" if self.rays else "Ray split")
        self.phase=False
        self.toggle.configure(text="Show phase")
        self.draw()

    def flip(self):
        self.rays=False
        self.raybutton.configure(text="Ray split")
        self.phase=not self.phase
        self.toggle.configure(text="Show intensity" if self.phase else "Show phase")
        self.draw()

    def compare(self):
        if not self.result:return
        self.rays=False
        self.raybutton.configure(text="Ray split")
        self.reference=None if self.reference else self.result[0]
        self.pin.configure(text="Unpin" if self.reference else "Pin left half")
        self.draw()

    def save(self):
        name=filedialog.asksaveasfilename(defaultextension=".bench",filetypes=[("Forge bench","*.bench")])
        if name:Path(name).write_text(encode(self.config,self.elements),encoding="utf8")

    def open(self):
        name=filedialog.askopenfilename(filetypes=[("Forge bench","*.bench")])
        if not name:return
        try:
            conf,items=decode(Path(name))
            self.elements=items
            self.presets.set(Path(name).stem)
            self.reset(conf)
        except Exception as e:messagebox.showerror("Could not open bench",str(e))

    def export(self):
        if not self.valid:
            self.status.configure(text="Wait for a valid field before exporting.")
            return
        dest=filedialog.askdirectory(title="Create a new optics folder here")
        if not dest:return
        try:
            folder=Path(tempfile.mkdtemp(prefix="DVE-Optics-",dir=dest))
            names=["input.bench","sensor.png","sensor.f32","phase.png","report.txt"]
            if len(self.result[0])==3:names.append("rays.png")
            for name in names:
                shutil.copyfile(self.engine.folder/name,folder/name)
            self.status.configure(text=f"Saved {folder}")
        except OSError as e:messagebox.showerror("Could not export",str(e))

def main():
    parser=argparse.ArgumentParser()
    parser.add_argument("--engine",required=True,type=Path)
    parser.add_argument("--smoke",type=Path)
    parser.add_argument("--cameras",action="store_true")
    parser.add_argument("--room",action="store_true")
    parser.add_argument("--projector",action="store_true")
    parser.add_argument("--holograms",action="store_true")
    parser.add_argument("--photonics",action="store_true")
    parser.add_argument("--fronts",action="store_true")
    parser.add_argument("--gel",action="store_true")
    args=parser.parse_args()
    with tempfile.TemporaryDirectory(prefix="DVE-Forge-") as folder:
        worker=Engine(args.engine.resolve(),folder)
        try:
            win=tk.Tk()
            app=BenchUI(win,worker,args.smoke)
            if args.projector:
                app.presets.set("Slide projector")
                app.preset("Slide projector")
            if args.photonics:app.open_photonics()
            if args.gel:
                from forge_gel_ui import Gel
                app.gel_ui=Gel(tk.Toplevel(win),args.engine.resolve().with_name("dve_inverse_export"+args.engine.suffix))
            if args.fronts:
                from forge_fronts_ui import Fronts
                app.front_ui=Fronts(win,args.engine.resolve().with_name("dve_inverse_export"+args.engine.suffix))
            if args.holograms:
                def open_when_ready():
                    if app.valid:
                        app.open_holograms()
                    elif not getattr(app,"failed",None):
                        win.after(100,open_when_ready)
                win.after(100,open_when_ready)
            if args.room:app.open_room()
            if args.cameras:app.open_cameras()
            win.mainloop()
            app.pool.shutdown()
            if getattr(app,"failed",None):raise RuntimeError(app.failed)
        finally:
            worker.close()

if __name__=="__main__":
    main()
