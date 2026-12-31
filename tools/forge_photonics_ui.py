"""Phase 6 tools shared by the optical bench and camera library."""
from pathlib import Path
import json
import subprocess
import tempfile
import tkinter as tk
from tkinter import filedialog, messagebox, ttk

import numpy as np
from PIL import Image, ImageTk

import forge_coatings as films
import forge_photonics as optics
from forge_hologram import preview
from forge_optics import BG, CARD, AQUA, INK, SOFT, GOLD, RAISED, button, combo, label, panel


def line(parent, pad=4):
    frame = panel(parent, parent["bg"])
    frame.pack(fill="x", pady=pad)
    return frame


def action(parent, title, fn, primary=False):
    b = button(parent, title, fn, primary)
    b.pack(side="left", padx=(0, 5))
    return b


def picture(widget, image):
    widget.photo = ImageTk.PhotoImage(image, master=widget)
    widget.configure(image=widget.photo)


def note(parent, text, wrap=310):
    item = label(parent, text, 10, SOFT, wraplength=wrap, justify="left")
    item.pack(fill="x", pady=6)
    return item


def control(parent, name, value, lo, hi, step, fn):
    r = line(parent, 2)
    label(r, name, 10, SOFT, width=17).pack(side="left")
    v = tk.DoubleVar(value=value)
    slider = tk.Scale(r, from_=lo, to=hi, resolution=step, orient="horizontal", variable=v,
                      command=lambda _: fn(), bg=CARD, fg=INK, highlightthickness=0, bd=0,
                      troughcolor=BG, activebackground=AQUA, length=188, sliderlength=13)
    slider.pack(side="right", fill="x", expand=True)
    return v


class Photonics:
    def __init__(self, win, player, library=None):
        self.win = w = tk.Toplevel(win)
        self.player, self.library = Path(player), library
        self.pending = None
        w.title("DVE Forge    /    Optical manufacturing")
        w.configure(bg=BG)
        top = line(w, 12)
        label(top, "    FORGE    /    Optical manufacturing", 15, AQUA, True).pack(side="left")
        style = ttk.Style(w)
        style.configure("Forge.TNotebook", background=BG, borderwidth=0)
        style.configure("Forge.TNotebook.Tab", background=RAISED, foreground=SOFT,
                        font=("Segoe UI",10,"bold"), padding=(8,7))
        style.map("Forge.TNotebook.Tab",background=[("selected",CARD)],foreground=[("selected",AQUA)])
        self.tabs = ttk.Notebook(w,style="Forge.TNotebook")
        self.tabs.pack(padx=16, fill="both", expand=True)
        self.status = label(w, "Ready", 10, GOLD, wraplength=955, justify="left")
        self.status.pack(anchor="w", padx=18, pady=10)
        self.coatings(*self.tab("Films & tolerance"))
        self.security(*self.tab("Security pattern"))
        self.headlights(*self.tab("Headlights"))
        self.tabs.bind("<<NotebookTabChanged>>", lambda _: self.status.configure(text=""))
        self.draw_films()
        self.draw_pattern()
        self.draw_beams()

    def tab(self, title):
        t = panel(self.tabs, BG)
        self.tabs.add(t, text="    "+title+"    ")
        left, right = panel(t), panel(t)
        left.pack(side="left", fill="y", padx=(0, 6), pady=6, ipadx=12, ipady=8)
        right.pack(side="left", fill="both", expand=True, pady=6, ipadx=10, ipady=8)
        a, b = panel(left), panel(right)
        for f in (a, b):
            f.pack(fill="both", expand=True, padx=3, pady=4)
        return a, b

    def report(self, fn):
        try:
            return fn()
        except Exception as exc:
            messagebox.showerror("Forge", str(exc), parent=self.win)

    def coatings(self, left, right):
        label(left, "01    Film stack", 12, AQUA, True).pack(anchor="w")
        r = line(left)
        self.preset = combo(r, films.PRESETS, lambda _: self.reset(), 21)
        self.preset.pack(side="left", padx=(0, 6))
        action(r, "Reset", self.reset)
        label(left, "Air    →    substrate     /     n and thickness in nm", 9, SOFT).pack(anchor="w")
        table = line(left, 1)
        self.list = tk.Listbox(table, bg=BG, fg=INK, selectbackground=RAISED, selectforeground=AQUA,
                               relief="flat", exportselection=False, font=("Consolas", 10), height=7)
        scroll = ttk.Scrollbar(table, orient="vertical", command=self.list.yview)
        scroll.pack(side="right", fill="y")
        self.list.configure(yscrollcommand=scroll.set)
        self.list.pack(side="left",fill="x", expand=True, pady=4)
        self.list.bind("<<ListboxSelect>>", lambda _: self.select())
        r = line(left)
        self.n = tk.StringVar(value="1.38")
        self.d = tk.StringVar(value="100")
        for name, var in [("n", self.n), ("nm", self.d)]:
            label(r, name).pack(side="left")
            e = ttk.Entry(r, textvariable=var, width=9)
            e.pack(side="left", padx=5)
            e.bind("<Return>", lambda _: self.change("Set"))
        action(r, "λ / 4", self.quarter)
        r = line(left)
        for name in ("Add", "Set", "Up", "Down", "Delete"):
            action(r, name, lambda op=name: self.change(op), name=="Set")
        self.ns = control(left, "Substrate n", 1.52, 1, 2.5, .01, self.defer)
        self.angle = control(left, "Incidence °", 0, 0, 85, .5, self.defer)
        self.target = control(left, "Target nm", 550, 400, 700, 1, self.defer)
        self.error = control(left, "Thickness ± %", 4, 0, 30, .5, self.defer)
        r = line(left)
        action(r, "Open", lambda: self.report(self.open_stack))
        action(r, "Save + LUT", lambda: self.report(self.save_stack))
        action(r, "Use on camera", lambda: self.report(self.camera), True)
        note(left, "Use Set to commit an edit. Reset uses the target wavelength except for the 460 nm blue mirror. Camera profiles use normal incidence and each glass surface’s own index.", 328)
        label(right, "02    Reflectance    /    400–700 nm", 12, AQUA, True).pack(anchor="w")
        self.plot = tk.Canvas(right, width=576, height=218, bg=BG, highlightthickness=0)
        self.plot.pack(pady=6)
        legend = line(right)
        for name, color in [("Mean", AQUA), ("s", "#f4ae65"), ("p", "#ac9aff"), ("5–95% range", "#76aacc")]:
            label(legend, "━  "+name, 10, color).pack(side="left", padx=7)
        self.stats = note(right, "", 560)
        label(right, "03    Systematic thickness shift", 12, AQUA, True).pack(anchor="w", pady=(7, 2))
        self.map = tk.Canvas(right, width=576, height=152, bg=BG, highlightthickness=0)
        self.map.pack(pady=5)
        note(right, "Shaded band above    /    128 stacks with independent layer errors.\nHeat map    /    All layers shift together. Brighter pixels reflect more light.", 555)
        r = line(right)
        action(r,"Run DVE sphere",lambda:self.report(self.film_preview),True)
        self.strip = label(r,"")
        self.strip.pack(side="left",padx=7)
        label(r,"0° → 90°",9,SOFT).pack(side="left")
        self.table_key = None
        self.layers = films.preset(films.PRESETS[0])
        if self.library and self.library.vars["coat"].get()==films.CUSTOM:
            self.layers = films.validate(self.library.films)
            self.preset.set("Camera stack")
        self.refresh()

    def reset(self):
        if self.preset.current() < 0:
            self.preset.current(0)
        self.layers = films.preset(self.preset.get(), self.target.get(), self.ns.get())
        self.refresh()

    def refresh(self, index=0):
        self.list.delete(0, "end")
        for i, (n,d) in enumerate(self.layers, 1):
            self.list.insert("end", f" {i:02d}     {n:7.4f}      {d:9.3f} nm")
        if self.layers:
            index = max(0, min(index, len(self.layers)-1))
            self.list.selection_set(index)
            self.list.see(index)
            self.select()
        self.defer()

    def select(self):
        if self.list.curselection():
            n, d = self.layers[self.list.curselection()[0]]
            self.n.set(f"{n:.8g}")
            self.d.set(f"{d:.8g}")

    def quarter(self):
        def fill():
            n = float(self.n.get())
            if not 1 <= n <= 5:
                raise ValueError("Enter an index between 1 and 5")
            self.d.set(f"{self.target.get()/(4*n):.8g}")
        self.report(fill)

    def change(self, op):
        def apply():
            i = self.list.curselection()
            if op != "Add" and not i:
                return
            i = i[0] if i else -1
            new = self.layers[:]
            if op == "Delete":
                new.pop(i)
            elif op in ("Up","Down"):
                j = max(0,min(len(new)-1,i+(1 if op=="Down" else -1)))
                new[i],new[j] = new[j],new[i]
                i = j
            else:
                pair = [float(self.n.get()),float(self.d.get())]
                if op == "Add":
                    i += 1
                    new.insert(i, pair)
                else:
                    new[i] = pair
            self.layers = films.validate(new)
            self.preset.set("Custom stack")
            self.refresh(i)
        self.report(apply)

    def defer(self):
        if self.pending:
            self.win.after_cancel(self.pending)
        self.pending = self.win.after(90, self.draw_films)

    def draw_films(self):
        if self.pending:
            self.win.after_cancel(self.pending)
            self.pending = None
        out = self.analysis = films.analyze(self.layers, self.ns.get(), self.angle.get(),
                                           self.error.get(), self.target.get())
        key = (self.ns.get(),tuple(map(tuple,self.layers)))
        if self.table_key != key:
            self.table = films.bake_table(self.layers,self.ns.get())
            self.table_key = key
            picture(self.strip,films.swatch(self.table,330,24))
        g = self.plot
        g.delete("all")
        top = min(1, max(.01, np.ceil(max(out[k].max() for k in ("s","p","high"))*100)/100))
        xs = np.linspace(52,552,len(films.WAVES))
        for i in range(5):
            y = 191-i*44
            g.create_line(52,y,552,y,fill=RAISED)
            g.create_text(26,y,text=f"{top*25*i:g}%", fill=SOFT)
        for i in range(7):
            g.create_text(52+500*i/6,206,text=str(400+i*50),fill=SOFT)
        def pts(k):
            return list(zip(xs,191-176*out[k]/top))
        g.create_polygon(pts("low")+pts("high")[::-1], fill="#315273")
        for k, color in [("s","#f4ae65"),("p","#ac9aff"),("nominal",AQUA)]:
            g.create_line(pts(k), fill=color, width=2 if k=="nominal" else 1)
        x = 52+500*(self.target.get()-400)/300
        g.create_line(x,15,x,191,dash=(3,4),fill=INK)
        low, high = out["target_band"]
        self.stats.configure(text=f"{len(self.layers)} films    /    {sum(d for _,d in self.layers):.1f} nm total    /    {self.target.get():g} nm target\n"
            f"R   {out['target']:.3%}      T   {1-out['target']:.3%}      R band   {low:.3%} – {high:.3%}")
        g = self.map
        g.delete("all")
        heat = out["sweep"][::-1]
        scale = max(.01, heat.max())
        lut = np.array([[11,16,25],[40,78,134],[40,188,182],[255,234,158]])
        rgb = np.stack([np.interp(heat/scale, np.linspace(0,1,4), col) for col in lut.T], -1)
        self.heat = ImageTk.PhotoImage(Image.fromarray(np.uint8(rgb)).resize((500,116)))
        g.create_image(52,9,image=self.heat,anchor="nw")
        for y, v in [(12,self.error.get()), (67,0), (122,-self.error.get())]:
            g.create_text(26,y,text=f"{v:g}%",fill=SOFT)
        g.create_line(x,9,x,125,fill="white",dash=(3,4))
        g.create_text(52,139,text="400 nm",anchor="w",fill=SOFT)
        g.create_text(300,139,text=f"Reflectance    0 – {scale:.2%}",fill=SOFT)
        g.create_text(552,139,text="700 nm",anchor="e",fill=SOFT)

    def film_preview(self):
        self.draw_films()
        folder = Path(tempfile.mkdtemp(prefix="forge-film-"))
        args = optics.film_project(folder,self.player,self.table)
        with (folder/"player.log").open("w") as log:
            subprocess.Popen(args,stdout=log,stderr=subprocess.STDOUT,
                             creationflags=getattr(subprocess,"CREATE_NO_WINDOW",0))
        self.status.configure(text=f"Vulkan material preview    /    {folder}")

    def camera(self):
        if not self.library or not self.library.win.winfo_exists():
            from forge_camera_ui import open_library
            self.library = open_library(self.win.master, self.player)
        if self.library:
            self.library.apply_films(self.layers)

    def save_stack(self):
        folder = self.folder("Coatings")
        if folder is None:
            return
        self.draw_films()
        films.save_table(folder/"surface.dvefilm",self.table)
        films.swatch(self.table).save(folder/"angles.png")
        obj = dict(layers=self.layers, substrate=self.ns.get(), angle=self.angle.get(),
                   target=self.target.get(), tolerance=self.error.get())
        (folder/"stack.json").write_text(json.dumps(obj,indent=2),encoding="utf8")
        a = self.analysis
        np.savetxt(folder/"spectrum.csv", np.column_stack([films.WAVES,a["s"],a["p"],
                   a["nominal"],1-a["nominal"],a["low"],a["high"]]), delimiter=",",
                   header="nm,R_s,R_p,R_mean,T_mean,R_p05,R_p95", comments="")
        np.savetxt(folder/"bias.csv", np.column_stack([a["bias"],a["sweep"]]),delimiter=",",
                   header="percent,"+",".join(map(str,films.WAVES)),comments="")
        self.status.configure(text=str(folder))

    def open_stack(self):
        path = filedialog.askopenfilename(parent=self.win,filetypes=[("Film stack","*.json")])
        if path:
            obj = json.loads(Path(path).read_text(encoding="utf8"))
            layers = films.validate(obj["layers"])
            values = [float(obj[k]) for k in ("substrate","angle","target","tolerance")]
            if not 1 <= values[0] <= 2.5:
                raise ValueError("Substrate outside designer range")
            films.analyze(layers,*values[:2],values[3],values[2],samples=2)
            for var,value in zip((self.ns,self.angle,self.target,self.error),values):
                var.set(value)
            self.layers = layers
            self.preset.set("Imported stack")
            self.refresh()

    def folder(self, name):
        base = filedialog.askdirectory(parent=self.win)
        if base:
            return Path(tempfile.mkdtemp(prefix=name+"-",dir=base))

    def security(self, left, right):
        label(left, "01    Angle-selective artwork", 12, AQUA, True).pack(anchor="w")
        self.mask = optics.emblem()
        r = line(left)
        action(r, "Import mask", lambda: self.report(self.import_mask))
        action(r, "Compass", lambda: self.set_mask(optics.emblem()))
        action(r, "Invert", lambda: self.set_mask(~self.mask))
        self.pitch = control(left, "Pitch µm", 1.6, .8, 4, .05, self.draw_pattern)
        self.separation = control(left, "Groove axes ±°", 30, 5, 80, 1, self.draw_pattern)
        self.azimuth = control(left, "View azimuth °", 30, -90, 90, 1, self.draw_pattern)
        self.tilt = control(left, "Tilt °", 20, 0, 60, .5, self.draw_pattern)
        r = line(left)
        for text, sign in [("Reveal",1),("Reverse",-1),("Face on",0)]:
            action(r, text, lambda side=sign: self.orient(side))
        note(left, "The two regions have opposite grating orientations. Reveal and Reverse aim for the first green order. Move the tilt slider to change color.", 321)
        r = line(left)
        action(line(left), "Open pattern", lambda: self.report(self.open_pattern))
        action(r, "Export pattern", lambda: self.report(self.save_pattern), True)
        action(r, "Send mask to Make", lambda: self.report(self.make))
        note(left, "Make receives the binary artwork. The exported phase ramp retains the finer groove detail. This is a visual design study.", 320)
        label(right, "02    Reflected first order    /    normal illumination", 12, AQUA, True).pack(anchor="w")
        self.pattern_image = label(right, "")
        self.pattern_image.pack(pady=10)
        self.pattern_info = note(right, "", 555)

    def import_mask(self):
        path = filedialog.askopenfilename(parent=self.win)
        if path:
            self.set_mask(optics.artwork(path))

    def set_mask(self, mask):
        self.mask = mask
        self.draw_pattern()

    def orient(self, sign):
        self.azimuth.set(sign*self.separation.get())
        tilt = np.rad2deg(np.arcsin(.532/self.pitch.get()))
        self.tilt.set(tilt if sign else 0)
        self.draw_pattern()

    def draw_pattern(self):
        self.pattern_settings = dict(pitch=self.pitch.get(), tilt=self.tilt.get(),
                                     azimuth=self.azimuth.get(), separation=self.separation.get(), pixel=.1)
        self.codes, self.rgb = optics.pattern(self.mask, **self.pattern_settings)
        picture(self.pattern_image, preview(.005+self.rgb).resize((448,448)))
        self.pattern_info.configure(text=f"Pitch   {self.pitch.get():g} µm     /     {1000/self.pitch.get():.1f} lines per mm"
                                    "     /     Field   51.2 µm\nPreview uses a finite angular spread and approximate RGB bands.")

    def open_pattern(self):
        name = filedialog.askopenfilename(parent=self.win,filetypes=[("Pattern","pattern.json")])
        if name:
            path = Path(name)
            settings = json.loads(path.read_text(encoding="utf8"))
            mask = optics.artwork(path.with_name("artwork.png"))
            if settings.get("pixel") != .1:
                raise ValueError("Expected 0.1 µm pattern samples")
            optics.pattern(mask, **settings)
            for k in ("pitch","tilt","azimuth","separation"):
                getattr(self,k).set(settings[k])
            self.set_mask(mask)

    def save_pattern(self):
        folder = self.folder("Pattern")
        if not folder:
            return
        Image.fromarray(self.codes).save(folder/"phase.png")
        Image.fromarray(self.mask).save(folder/"artwork.png")
        preview(self.rgb).save(folder/"first-order.png")
        (folder/"pattern.json").write_text(json.dumps(self.pattern_settings, indent=2),encoding="utf8")
        self.status.configure(text=str(folder))

    def make(self):
        from forge_manufacturing_ui import Works
        exe = self.player.with_name("dve_inverse_export"+self.player.suffix)
        from forge_manufacturing import stock
        # The voxel workpiece is an enlarged stencil, separate from the phase file.
        stencil = Image.fromarray(np.uint8(self.mask)*255).resize((128,128),Image.Resampling.BOX)
        self.works = Works(tk.Toplevel(self.win),exe,source=stock("Plate",128,2),
                           mask=np.array(stencil),mask_title="Use artwork mask")
        self.works.op.set("Laser engraving")
        self.works.help()

    def headlights(self, left, right):
        label(left, "01    Game headlamp", 12, AQUA, True).pack(anchor="w")
        r = line(left)
        label(r, "Raised shoulder").pack(side="left")
        self.hand = combo(r, ["Right","Left"],lambda _:self.draw_beams(), 9)
        self.hand.pack(side="left", padx=8)
        self.beam_fields = {}
        for key, name, default, lo, hi, step in [
            ("aim","Vertical aim °",-1,-8,5,.1), ("yaw","Horizontal aim °",0,-10,10,.1),
            ("spread","Beam width σ °",13,3,25,.5), ("lift","Shoulder rise °",2,0,6,.1),
            ("softness","Cutoff softness °",.35,.1,3,.05),
            ("height","Lamp height m",.75,.3,2,.05), ("distance","Wall distance m",25,5,60,1),
            ("power","Game intensity",2500,100,10000,100)]:
            self.beam_fields[key] = control(left, name, default, lo, hi, step, self.draw_beams)
        r = line(left)
        action(r, "Open", lambda:self.report(self.open_beams))
        action(r, "Export", lambda:self.report(self.save_beams), True)
        action(r, "Run low", lambda:self.report(lambda:self.launch(False)))
        action(r, "Run high", lambda:self.report(lambda:self.launch(True)))
        note(left, "Run opens an interactive Vulkan test range. Light levels are artistic controls for DVE. Road use requires independent photometric testing.", 330)
        label(right, "02    Vertical wall    /    fixed preview exposure", 12, AQUA, True).pack(anchor="w")
        self.beam_images = []
        for title in ("Low beam", "High beam"):
            label(right,title,10,SOFT).pack(anchor="w",pady=5)
            item = label(right,"")
            item.pack()
            self.beam_images.append(item)
        self.beam_info = note(right,"",556)

    def draw_beams(self):
        settings = {k:v.get() for k,v in self.beam_fields.items()}
        self.pose = {k:settings.pop(k) for k in ("height","power","distance")}
        self.optics = dict(settings, hand=self.hand.get())
        self.beams = [optics.headlights(high,**self.optics) for high in (False,True)]
        y,x = np.indices((256,256))+.5
        cos = (1+((x-128)**2+(y-128)**2)/(3*128**2))**-.5
        distance = self.pose["distance"]
        for item, a in zip(self.beam_images,self.beams):
            wall = self.pose["power"]*a*cos**3/(np.pi*distance**2)
            rgb = wall[...,None]*[.88,.94,1.]
            im = preview(.003+.98*rgb/(1+rgb)).crop((0,80,256,176)).resize((560,210))
            picture(item, im)
        height = self.pose["height"]+distance*np.tan(np.deg2rad(settings["aim"]))
        self.beam_info.configure(text=f"Wall   {distance:g} m     /     Lamp   {self.pose['height']:g} m     /     "
            f"Cutoff at beam axis   {height:.2f} m above ground\nBoth plots show the same angular crop, including the region below the road.")

    def write_beams(self, folder):
        self.draw_beams()
        for name, intensity in zip(("low","high"),self.beams):
            optics.beam_slide(folder/(name+".dveproj"),intensity,**self.pose)
        (folder/"headlamp.json").write_text(json.dumps({**self.pose,**self.optics},indent=2),encoding="utf8")

    def open_beams(self):
        name = filedialog.askopenfilename(parent=self.win,filetypes=[("Headlamp","headlamp.json")])
        if name:
            job = json.loads(Path(name).read_text(encoding="utf8"))
            if set(job) != set(self.beam_fields) | {"hand"}:
                raise ValueError("Unexpected headlamp settings")
            values = {k:float(job[k]) for k in self.beam_fields}
            if not (.3 <= values["height"] <= 2 and 5 <= values["distance"] <= 60
                    and 100 <= values["power"] <= 10000):
                raise ValueError("Check height, distance and intensity")
            optics.headlights(hand=job["hand"], **{k:values[k] for k in self.optics if k!="hand"})
            self.hand.set(job["hand"])
            for key, var in self.beam_fields.items():
                var.set(values[key])
            self.draw_beams()

    def save_beams(self):
        folder = self.folder("Headlights")
        if folder:
            self.write_beams(folder)
            self.status.configure(text=str(folder))

    def launch(self, high):
        folder = Path(tempfile.mkdtemp(prefix="forge-headlights-"))
        self.write_beams(folder)
        optics.range_project(folder, self.player, self.pose["distance"])
        with (folder/"player.log").open("w") as log:
            process = subprocess.Popen(optics.range_args(self.player, folder, high), stdout=log,
                stderr=subprocess.STDOUT, creationflags=getattr(subprocess, "CREATE_NO_WINDOW", 0))
        self.status.configure(text=f"Beam range     /     {folder}")
        def check():
            if process.poll():
                self.status.configure(text=f"Player failed. See {folder/'player.log'}")
        self.win.after(4000,check)
