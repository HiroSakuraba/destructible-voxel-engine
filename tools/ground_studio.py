"""Ground Studio. Author a Lua ground layer and preview it with the real DVE player."""
import argparse
import re
import math
import json
import os
from pathlib import Path
import shutil
import subprocess
import tempfile
import threading
import tkinter as tk
from tkinter import ttk, filedialog, messagebox
from datetime import datetime

ROOT = Path(__file__).resolve().parents[1]
SAMPLE = ROOT / "examples" / "ground_starter"
BEGIN, END = "-- DVE Ground Studio begin", "-- DVE Ground Studio end"
WEATHER = ("dry", "rain", "storm", "snow", "thaw")
PRESETS = {
    "Rain garden": ("rain", 75, 120, .21, .65, .6, False),
    "Frosted meadow": ("snow", 38, 185, .18, .48, .55, True),
    "Dry gravel": ("dry", 160, 15, .18, .72, .8, True),
    "Forest floor": ("dry", 56, 260, .16, .83, .7, False),
    "Storm trail": ("storm", 82, 85, .22, .8, .75, True),
}
COLLECTIONS = {"Original":list(PRESETS)}
PROFILES = {}
for line in Path(__file__).with_name("ground_environments.txt").read_text(encoding="utf8").splitlines():
    if line.startswith("#"):
        group=line[1:]
        COLLECTIONS[group]=[]
        continue
    name, recipe=line.split("|")
    weather, look, rgb, rough, first, second, a, b, spacing, scale=recipe.split()
    COLLECTIONS[group].append(name)
    PROFILES[name]=(look,rgb,int(rough)/100,first,second,int(scale)/100)
    PRESETS[name]=(weather,int(a),int(b),int(spacing)/100,
                   0.23 if group in ("Urban","Winter") else 0.63,
                   0.45 if group=="Urban" else 0.7,
                   group=="Industrial" or name in ("Mountain pass","Deep powder","Muddy riverbank","Wet pavement"))

LIBRARY = ROOT.parent / "GroundLibrary"
DEFAULTS = dict(fade=0, primary="", secondary="", mask="9"*1024, habitat="Any", cluster=0, traffic=100)
HABITATS = ("Any","Damp","Dry","Flat","Rocky")

def asset(name):
    if not re.fullmatch(r"[a-zA-Z0-9_-]{1,64}",name):
        raise ValueError("Mesh names require letters, numbers, dash or underscore.")
    path=SAMPLE/(name+".dmesh")
    if not path.exists():
        path=LIBRARY/path.name
    if not path.is_file() or path.is_symlink():
        raise ValueError(f"Import {name}.dmesh into the library first.")
    return path

def props(cfg):
    a,b=PROFILES[cfg["profile"]][3:5] if cfg["profile"] else ("Stone","Grass")
    return cfg.get("primary") or a,cfg.get("secondary") or b


KEYS = ("weather", "rocks", "grass", "spacing", "blend", "feather", "tracks")
RANGES = {
    "rocks": ("Rock count", 0, 512, 1), "grass": ("Grass count", 0, 512, 1),
    "spacing": ("Spacing / m", .05, 1, .01), "slope": ("Max slope / °", 0, 75, 1),
    "blend": ("Soil strength", 0, 1, .01), "feather": ("Edge fade / m", 0, 1.5, .05),
    "radius": ("Radius / m", .5, 6.3, .1),
}


def preset(name):
    idx=list(PRESETS).index(name)
    return dict(zip(KEYS, PRESETS[name]), **DEFAULTS, profile=name if name in PROFILES else "",
                path=True, seed=82 if idx<5 else 103*idx, slope=55 if name in COLLECTIONS["Mountain"] else 35,
                radius=2.3, x=0., y=0., z=0.)


def validate(values):
    cfg = {**DEFAULTS,**values}
    if cfg["habitat"] not in HABITATS or not re.fullmatch("[0-9]{1024}",cfg["mask"]):
        raise ValueError("Invalid habitat or density map.")
    cfg["fade"]=int(cfg["fade"])
    if not 0<=cfg["fade"]<=300:
        raise ValueError("Weather fade must be 0 to 300 seconds.")
    for k in ("cluster","traffic"):
        cfg[k]=int(cfg[k])
        if not 0<=cfg[k]<=100:
            raise ValueError("Use a percentage between 0 and 100.")
    cfg.setdefault("profile","")
    if cfg["profile"] and cfg["profile"] not in PROFILES:
        raise ValueError("Unknown environment profile")
    if set(cfg) != set(preset("Rain garden")) or cfg["weather"] not in WEATHER or any(type(cfg[k]) is not bool for k in ("tracks","path")):
        raise ValueError("Choose a Ground Studio preset.")
    for key in ("x", "y", "z", "seed", *RANGES):
        lo, hi = RANGES[key][1:3] if key in RANGES else ((0, 16777215) if key == "seed" else (-100000,100000))
        n = float(cfg[key])
        if not lo <= n <= hi:
            raise ValueError(f"{key} must be between {lo} and {hi}.")
        cfg[key] = int(n) if key in ("rocks", "grass", "seed", "slope") else round(n,4)
    if cfg["rocks"]+cfg["grass"]>512:
        raise ValueError("Use at most 512 rock and grass candidates combined.")
    for name in props(cfg): asset(name)
    return cfg


def layer(values):
    c = validate(values)
    # All values have been converted to bounded numbers or enumerated constants.
    conditions = []
    if c["path"]:
        conditions.append("math.abs(side+0.20)>0.42")
    if c["tracks"]:
        conditions.append("math.abs(p.x-lane)>0.22")
    first, second=props(c)
    rules={"Any":"true","Damp":"hit.wet>0.18","Dry":"hit.wet<0.35",
           "Flat":"hit.normal.y>0.985","Rocky":"hit.normal.y<0.98 or hit.kind==0"}
    conditions.extend([rules[c["habitat"]],"hit.traffic<="+str(c["traffic"]/100),"chance<coverage"])
    style=[]
    scale=1
    if c["profile"]:
        look,rgb,rough,_,_,scale=PROFILES[c["profile"]]
        color=",".join(f"{(int(rgb[i:i+2],16)/255)**2.2:.5f}" for i in (0,2,4))
        style=[f'    assert(world.set_look("{look}"))', f"    world.ground_finish({color},{rough})"]
        if c["weather"]=="thaw":
            style.append('    world.ground_preset("snow",1800)')
    seconds={"Fresh snowfall":1260,"Deep powder":7200,"Frozen tundra":540}
    duration=seconds.get(c["profile"]) if c["weather"]=="snow" else None
    delay=f",{duration}" if duration else ""
    weather_call = ('    world.ground_transition("{weather}",{fade})'.format(**c) if c["fade"] else
                    '    world.ground_preset("{weather}"{delay})'.format(delay=delay,**c))
    lines = [BEGIN, "local groundStudioStrength={blend}".format(**c), "do",
             "    local x,y,z,r = {x},{y},{z},{radius}".format(**c),
             "    world.ground_area(x,y,z,r+0.05,{feather})".format(**c),
             *style,
             weather_call,
             "    local lane=x-math.min(1.35,r*0.65)\n    world.ground_blend(groundStudioStrength)".format(**c),
             "    world.ground_clear()",
             "    local sites = world.ground_scatter{{x=x,y=y,z=z,radius=r,probe=8,count=COUNT,seed={seed},spacing={spacing},slope={slope},water=0.005}}".format(**c).replace("COUNT",str(min(512,c['rocks']+c['grass']))),
             '    local density="'+c["mask"]+'"',
             "    local placed=0",
             "    for _,hit in ipairs(sites) do",
             "        local p=hit.position",
             "        local side=p.x-x-0.47*(p.z-z)",
             "        local function cell(d) return math.min(31,math.max(0,math.floor((d/r+1)*16))) end",
             "        local idx=1+cell(p.x-x)+32*cell(p.z-z)",
             "        local coverage=tonumber(string.sub(density,idx,idx))/9",
             f"        local patch=math.sin(4*p.x+{c['seed']})*math.cos(4*p.z-0.7*p.x)",
             f"        coverage=coverage*(1-{c['cluster']/100}*(0.5-0.5*patch))",
             f"        local chance=(hit.yaw/360*13.17+0.37)%1",
             "        if " + (" and ".join(conditions) or "true") + " then",
             "            placed=placed+1",
             f"            local rock = (placed*{c['rocks']}) % {max(1,c['rocks']+c['grass'])} < {c['rocks']}",
             f'            local file = rock and "{first}.dmesh" or "{second}.dmesh"',
             f"            assert(world.ground_instance(file,p.x,p.y,p.z,hit.yaw,hit.scale*{scale}))",
             "        end",
             "    end"]
    if c["tracks"]:
        lines += [
                  "    world.ground_tire(lane,y,z-r*0.85,lane,y,z+r*0.85,0.23,480)"]
    return "\n".join(lines + ["end", END])


def replace_layer(text, cfg):
    if BEGIN not in text and END not in text:
        return text.rstrip() + "\n\n" + layer(cfg) + "\n"
    if text.count(BEGIN) != 1 or text.count(END) != 1 or text.index(BEGIN) > text.index(END):
        raise ValueError("Check the Ground Studio markers in the Lua file.")
    return text.split(BEGIN)[0] + layer(cfg) + text.split(END)[1]


def install(folder, cfg):
    folder = folder.resolve()
    manifest = (folder/"game.dvegame").read_text(encoding="utf-8-sig")
    name = next((s.partition("=")[2].strip() for s in manifest.splitlines() if s.startswith("startupScript=")), "")
    lua = (folder/name).resolve()
    if not lua.is_relative_to(folder) or not lua.is_file() or lua.suffix.lower() != ".lua":
        raise ValueError("Select a game project with an existing startupScript Lua file.")
    old = lua.read_text(encoding="utf8")
    if BEGIN not in old and any(s.startswith("return") for s in old.splitlines()):
        raise ValueError("This script returns at top level. Use Export Lua and insert the layer before return.")
    updated = replace_layer(old,cfg)
    assets = [asset(n) for n in props(validate(cfg))]
    for src in assets:
        target = folder/src.name
        if target.is_symlink() or (target.exists() and target.read_bytes()!=src.read_bytes()):
            raise ValueError(f"{target.name} already exists with different content. Use Export Lua.")
    backup = lua.with_name(lua.name+"."+datetime.now().strftime("%Y%m%d-%H%M%S-%f")+".bak")
    shutil.copy2(lua,backup)
    for src in assets:
        if not (folder/src.name).exists():
            shutil.copyfile(src,folder/src.name)
    with tempfile.NamedTemporaryFile("w",dir=lua.parent,encoding="utf8",delete=False) as f:
        f.write(updated)
    os.replace(f.name,lua)
    return backup


def demo(folder, cfg):
    folder.mkdir(parents=True,exist_ok=True)
    for name in ("game.dvegame","terrain.dvox","terrain.dvoxscene.json","Soil.dmesh",*(n+".dmesh" for n in props(validate(cfg)))):
        shutil.copyfile(asset(Path(name).stem) if name.endswith(".dmesh") else SAMPLE/name, folder/name)
    if set(props(cfg)) & {"Pine","Oak","Maple"}:
        manifest=folder/"game.dvegame"
        lines=manifest.read_text(encoding="utf8").splitlines()
        manifest.write_text("\n".join("camera=0.35,3.5,4.3 -> 0,0.45,0" if s.startswith("camera=") else s for s in lines)+"\n",encoding="utf8")
    script = (SAMPLE/"walk.lua").read_text(encoding="utf8")
    (folder/"walk.lua").write_text(replace_layer(script,dict(cfg,x=0,y=0,z=0)),encoding="utf8")


def live_scene(folder, cfg, snapshot):
    if (snapshot/"error.txt").exists():
        raise ValueError((snapshot/"error.txt").read_text())
    shutil.copytree(snapshot,folder)
    # The authoring preview freezes dynamic bodies at their edit-time poses.
    manifest=folder/"live.dvoxscene.json"
    scene=json.loads(manifest.read_text(encoding="utf8"))
    for obj in scene["objects"]:
        obj["anchored"]=True
    manifest.write_text(json.dumps(scene),encoding="utf8")
    for name in props(cfg):
        shutil.copyfile(asset(name),folder/(name+".dmesh"))
    pose=(snapshot/"camera.txt").read_text()
    (folder/"game.dvegame").write_text("DVE_GAME 1\nname=LiveGround\nversion=1\nentryScene=live.dvoxscene.json\ncamera="+pose+"\nstartupScript=live.lua\n")
    (folder/"live.lua").write_text(layer(cfg),encoding="utf8")


def run_player(binary, folder, render=False, stream="Unlimited"):
    args = [str(binary), "--project",str(folder),"--renderer","vulkan","--quality","fast","--ao","off",
            "--tile-contrast","--save-dir",str(folder/"saves")]
    if stream == "VR 60 m":
        args.append("--scatter-vr")
    elif stream in ("Near 25 m", "Wide 100 m"):
        args += ["--scatter-range",stream.split()[1]]
    if (folder/"walk.lua").exists() and "world.set_look(" not in (folder/"walk.lua").read_text(encoding="utf8"):
        args += ["--sun","190,32"]
    if render:
        args += ["--headless","--render-size","640x360","--frames","45","--fixed-dt","0.1","--screenshot",str(folder/"preview.png")]
        result = subprocess.run(args,cwd=binary.parent,capture_output=True,text=True,timeout=360,
                                creationflags=getattr(subprocess,"CREATE_NO_WINDOW",0))
        if result.returncode:
            raise RuntimeError((result.stderr or result.stdout)[-700:])
    else:
        subprocess.Popen(args+["--free-camera"],cwd=binary.parent)


class Studio:
    def __init__(self, root, binary, project, auto=True, live=None):
        self.live=live
        self.snapshot=None
        self.command=""
        self.timer=None
        self.busy=False
        self.pending=False
        self.source=tk.BooleanVar(value=bool(live))
        self.auto=tk.BooleanVar(value=auto)
        self.root,self.binary,self.project = root,binary,project
        self.temp = tempfile.TemporaryDirectory(prefix="dve-ground-",dir=binary.parent if os.access(binary.parent,os.W_OK) else None)
        self.work = Path(self.temp.name)
        self.seq = 0
        root.title("DVE   /   Ground Studio")
        root.configure(bg="#122329")
        root.resizable(False,False)
        style = ttk.Style()
        style.theme_use("clam")
        bg,fg,a = "#122329","#e3eeea","#8ee5bc"
        style.configure(".",background=bg,foreground=fg,font=("Segoe UI",10))
        style.configure("TButton",background="#29464b",padding=(10,6),borderwidth=0)
        style.map("TButton",background=[("active","#356067")])
        style.configure("Accent.TButton",background=a,foreground="#122329")
        style.map("Accent.TButton",background=[("active","#bcf6d8")])
        style.configure("TEntry",fieldbackground="#20383f",foreground=fg)
        style.configure("TCombobox",fieldbackground="#20383f",arrowcolor=a,background="#29464b")
        style.map("TCombobox",fieldbackground=[("readonly","#20383f")],foreground=[("readonly",fg)])
        style.map("TCheckbutton",background=[("active",bg)])
        style.configure("Title.TLabel",font=("Segoe UI",18,"bold"),foreground=a)
        w = ttk.Frame(root,padding=18)
        w.pack()
        ttk.Label(w,text="Ground Studio",style="Title.TLabel").grid(row=0,column=0,sticky="w")
        self.status = tk.StringVar(value="Choose a preset, then preview the sample terrain.")
        ttk.Label(w,textvariable=self.status,wraplength=630).grid(row=0,column=1,sticky="e")
        left = ttk.Frame(w,padding=(0,14,18,0))
        left.grid(row=1,column=0,sticky="nw")
        right = ttk.Frame(w,padding=(0,14,0,0))
        right.grid(row=1,column=1,sticky="ne")
        self.vars = {k: (tk.BooleanVar() if k in ("tracks","path") else tk.StringVar()) for k in preset("Rain garden")}
        self.name=tk.StringVar(value="Rain garden")
        self.group=tk.StringVar(value="Original")
        self.labels={}
        for i,(title,var,choices) in enumerate([("Collection",self.group,list(COLLECTIONS)),("Preset",self.name,COLLECTIONS["Original"]),("Weather",self.vars["weather"],WEATHER)]):
            ttk.Label(left,text=title).grid(row=i,column=0,sticky="w")
            box=ttk.Combobox(left,width=23,textvariable=var,values=choices,state="readonly")
            box.grid(row=i,column=1,pady=4)
            if i==0:
                box.bind("<<ComboboxSelected>>",lambda e:self.switch())
            elif i==1:
                self.picker=box
                box.bind("<<ComboboxSelected>>",lambda e:self.safe(self.choose))
        for i,(k,(title,lo,hi,step)) in enumerate(RANGES.items(),3):
            self.labels[k]=ttk.Label(left,text=title)
            self.labels[k].grid(row=i,column=0,sticky="w")
            tk.Scale(left,from_=lo,to=hi,resolution=step,orient="horizontal",variable=self.vars[k],length=155,
                     bg=bg,fg=a,troughcolor="#30464e",activebackground=a,highlightthickness=0,
                     sliderlength=14,bd=0,width=10).grid(row=i,column=1,pady=2)
        ttk.Label(left,text="Random seed").grid(row=10,column=0,sticky="w",pady=6)
        ttk.Entry(left,textvariable=self.vars["seed"],width=17).grid(row=10,column=1)
        ttk.Checkbutton(left,text="Add a tire track",variable=self.vars["tracks"]).grid(row=11,column=0,columnspan=2,sticky="w")
        ttk.Checkbutton(left,text="Leave a walking path",variable=self.vars["path"]).grid(row=12,column=0,columnspan=2,sticky="w")
        ttk.Label(left,text="Fade (seconds)").grid(row=13,column=0,sticky="w")
        ttk.Spinbox(left,from_=0,to=300,textvariable=self.vars["fade"],width=12).grid(row=13,column=1)
        self.preview=tk.Label(right,text="DVE  /  VULKAN",fg=a,bg="#0c1b20",width=640,height=360,compound="center")
        self.image=tk.PhotoImage(width=640,height=360)
        self.preview.configure(image=self.image,bd=0)
        self.preview.pack()
        bar=ttk.Frame(right)
        bar.pack(fill="x",pady=9)
        for label,call in [("Preview",self.render),("Play",self.play),("Save preset",self.save),("Load preset",self.load),("Export Lua",self.export)]:
            ttk.Button(bar,text=label,command=lambda f=call:self.safe(f),style="Accent.TButton" if label=="Preview" else "TButton").pack(side="left",padx=(0,6))
        pos=ttk.Frame(right)
        pos.pack(fill="x",pady=5)
        ttk.Label(pos,text="Project centre").pack(side="left")
        for k in "xyz":
            ttk.Label(pos,text=k.upper()).pack(side="left",padx=6)
            ttk.Entry(pos,textvariable=self.vars[k],width=7).pack(side="left")
        ttk.Button(pos,text="Apply to project...",command=lambda:self.safe(self.apply)).pack(side="right")
        ttk.Label(right,text="Paint in X/Z around the centre. Sample mode uses the origin.").pack(anchor="w",pady=4)
        row=ttk.Frame(right)
        row.pack(fill="x")
        ttk.Button(row,text="Paint & assets",command=self.paint).pack(side="left")
        ttk.Checkbutton(row,text="Auto preview",variable=self.auto).pack(side="left")
        if live:
            ttk.Checkbutton(row,text="Editor scene",variable=self.source,command=self.schedule).pack(side="left")
            (live/"alive").touch()
            root.protocol("WM_DELETE_WINDOW",self.close)
        residency=ttk.Frame(right)
        residency.pack(fill="x",pady=3)
        ttk.Label(residency,text="Scatter range").pack(side="left")
        self.stream=tk.StringVar(value="Unlimited")
        ttk.Combobox(residency,textvariable=self.stream,state="readonly",width=14,
                     values=("Unlimited","Near 25 m","Wide 100 m","VR 60 m")).pack(side="left",padx=6)
        self.stream.trace_add("write",self.schedule)
        self.choose()
        if live:
            self.poll()
        for var in self.vars.values():
            var.trace_add("write",self.schedule)
        if auto and not live:
            root.after(150,lambda:self.safe(self.render))

    def close(self):
        if self.live:
            (self.live/"closed").touch()
        self.root.destroy()

    def poll(self):
        revision=self.live/"revision.txt"
        self.root.after(350,self.poll)
        value=revision.read_text().strip() if revision.exists() else ""
        if value.isdigit() and self.snapshot!=self.live/value:
            first=self.snapshot is None
            self.snapshot=self.live/value
            camera=self.snapshot/"camera.txt"
            if first and camera.exists():
                target=camera.read_text().split("->")[-1].split(",")
                for key,v in zip("xyz",target):
                    self.vars[key].set(v.strip())
            if (self.snapshot/"error.txt").exists():
                self.source.set(False)
                self.status.set("Export unavailable. Showing sample.")
            self.schedule()
        command=self.live/"command.txt"
        if command.exists():
            action=command.read_text().split()
            if len(action)==2 and action!=self.command:
                self.command=action
                names=list(PRESETS)
                i=names.index(self.name.get()) if self.name.get() in names else 0
                name=names[(i+int(action[1]))%len(names)]
                self.group.set(next(k for k,n in COLLECTIONS.items() if name in n))
                self.picker.configure(values=COLLECTIONS[self.group.get()])
                self.name.set(name)
                self.safe(self.choose)

    def schedule(self,*_):
        if self.auto.get():
            if self.timer:
                self.root.after_cancel(self.timer)
            self.timer=self.root.after(550,self.refresh)

    def refresh(self):
        self.timer=None
        try:
            self.render()
        except Exception as exc:
            self.status.set(str(exc)[:110])

    def ready(self):
        self.busy=False
        if self.pending:
            self.pending=False
            self.schedule()

    def paint(self):
        panel=tk.Toplevel(self.root)
        panel.title("Scatter / density and mesh library")
        panel.configure(bg="#122329")
        ui=ttk.Frame(panel,padding=14)
        ui.pack()
        ttk.Label(ui,text="Density     +X right     +Z down     centre at cross").pack()
        canvas=tk.Canvas(ui,width=384,height=384,bg="#102329",highlightthickness=0)
        canvas.pack(pady=6)
        history=[]
        def draw():
            canvas.delete("all")
            for i,d in enumerate(self.vars["mask"].get()):
                x,y=i%32*12,i//32*12
                v=int(d)
                color=f"#{20+9*v:02x}{44+18*v:02x}{53+11*v:02x}"
                canvas.create_rectangle(x,y,x+12,y+12,fill=color,outline="#203939")
            canvas.create_oval(1,1,383,383,outline="white")
            canvas.create_line(184,192,200,192,fill="white")
            canvas.create_line(192,184,192,200,fill="white")
        def remember():
            history.append(self.vars["mask"].get())
            del history[:-32]
        def stamp(e):
            mask=list(self.vars["mask"].get())
            for i in range(1024):
                if math.hypot(i%32-e.x/12+.5,i//32-e.y/12+.5)<=size.get():
                    mask[i]=str(weight.get())
            self.vars["mask"].set("".join(mask))
        canvas.bind("<Button-1>",lambda e:(remember(),stamp(e)))
        canvas.bind("<B1-Motion>",stamp)
        weight=tk.IntVar(value=0)
        size=tk.IntVar(value=2)
        def slider(label,var,lo,hi):
            row=ttk.Frame(ui)
            row.pack(fill="x")
            ttk.Label(row,text=label).pack(side="left")
            tk.Scale(row,variable=var,from_=lo,to=hi,orient="horizontal",length=218,
                     bg="#122329",fg="#9aeac6",highlightthickness=0).pack(side="right")
        slider("Density  0 = erase",weight,0,9)
        slider("Brush radius",size,1,10)
        row=ttk.Frame(ui)
        row.pack(fill="x")
        ttk.Button(row,text="Fill",command=lambda:(remember(),self.vars["mask"].set(str(weight.get())*1024),draw())).pack(side="left")
        ttk.Button(row,text="Undo paint",command=lambda:history and (self.vars["mask"].set(history.pop()),draw())).pack(side="left")
        ttk.Button(row,text="Preview",command=lambda:self.safe(self.render)).pack(side="right")
        slider("Clustering %",self.vars["cluster"],0,100)
        slider("Max traffic %",self.vars["traffic"],0,100)
        def choices(label,var,items):
            row=ttk.Frame(ui)
            row.pack(fill="x",pady=2)
            ttk.Label(row,text=label).pack(side="left")
            box=ttk.Combobox(row,textvariable=var,values=items,state="readonly",width=25)
            box.pack(side="right")
            return box
        choices("Habitat",self.vars["habitat"],HABITATS)
        def meshes():
            return [""]+sorted({p.stem for folder in (SAMPLE,LIBRARY) for p in folder.glob("*.dmesh")})
        boxes=[choices(label,self.vars[key],meshes()) for label,key in (("Mesh A","primary"),("Mesh B","secondary"))]
        def add():
            raw=filedialog.askopenfilename(parent=panel,filetypes=[("DVE mesh","*.dmesh")])
            if not raw:
                return
            src=Path(raw)
            if not re.fullmatch(r"[a-zA-Z0-9_-]{1,64}",src.stem):
                raise ValueError("Use letters, numbers, dash and underscore for mesh names.")
            LIBRARY.mkdir(exist_ok=True)
            if src.stem in meshes():
                raise ValueError("That name is already in the library.")
            with (LIBRARY/src.name).open("xb") as out,src.open("rb") as data:
                shutil.copyfileobj(data,out)
            for box in boxes:
                box.configure(values=meshes())
            self.vars["primary"].set(src.stem)
        ttk.Button(ui,text="Import .dmesh into slot A",command=lambda:self.safe(add)).pack(pady=3)
        ttk.Label(ui,text="Empty slots use preset meshes. White circle = scatter area.").pack()
        trace=self.vars["mask"].trace_add("write",lambda *_:draw())
        panel.bind("<Destroy>",lambda event:self.vars["mask"].trace_remove("write",trace) if event.widget==panel else None)
        draw()

    def safe(self,func):
        try:
            func()
        except Exception as exc:
            messagebox.showerror("Ground Studio",str(exc),parent=self.root)

    def switch(self):
        names=COLLECTIONS[self.group.get()]
        self.picker.configure(values=names)
        self.name.set(names[0])
        self.safe(self.choose)

    def set_values(self,cfg):
        for key,v in validate(cfg).items():
            self.vars[key].set(v)
        first,second=props(validate(cfg))
        self.labels["rocks"].configure(text=first+" count")
        self.labels["grass"].configure(text=second+" count")
        self.status.set(f"{first} + {second}    /    Select Preview to update the sample.")

    def choose(self):
        cfg=preset(self.name.get())
        for k in "xyz":
            cfg[k]=self.vars[k].get() or 0
        self.set_values(cfg)

    def values(self):
        return validate({k:v.get() for k,v in self.vars.items()})

    def prepare(self):
        cfg=self.values()
        self.seq+=1
        folder=self.work/str(self.seq)
        if self.source.get() and self.snapshot:
            live_scene(folder,cfg,self.snapshot)
        else:
            demo(folder,cfg)
        return folder

    def render(self):
        if self.timer:
            self.root.after_cancel(self.timer)
            self.timer=None
        if self.busy:
            self.pending=True
            return
        folder=self.prepare()
        stream=self.stream.get()
        self.busy=True
        self.status.set("Rendering in Vulkan...")
        def task():
            try:
                run_player(self.binary,folder,True,stream)
                self.root.after(0,lambda:self.show(folder))
            except Exception as exc:
                self.root.after(0,self.status.set,str(exc)[-120:])
            finally:
                self.root.after(0,self.ready)
        threading.Thread(target=task,daemon=True).start()

    def show(self,folder):
        if folder.name!=str(self.seq):
            return
        self.image=tk.PhotoImage(file=str(folder/"preview.png"))
        if getattr(self,"previous_render",None):
            shutil.rmtree(self.previous_render,ignore_errors=True)
        self.previous_render=folder
        self.preview.configure(image=self.image,text="")
        self.status.set("Editor snapshot ready" if self.source.get() else "Sample ready")
        if self.live:
            self.image.subsample(2).write(str(self.live/"next.ppm"),format="ppm")
            os.replace(self.live/"next.ppm",self.live/"view.ppm")
            (self.live/"label.txt").write_text(self.name.get(),encoding="utf8")

    def play(self):
        run_player(self.binary,self.prepare(),stream=self.stream.get())

    def save(self):
        data=self.values()
        path=filedialog.asksaveasfilename(defaultextension=".json",filetypes=[("Preset","*.json")])
        if path:
            Path(path).write_text(json.dumps(data,indent=2),encoding="utf8")
            self.status.set("Preset saved.")

    def load(self):
        path=filedialog.askopenfilename(filetypes=[("Preset","*.json")])
        if path:
            self.set_values(json.loads(Path(path).read_text(encoding="utf8")))
            profile=self.vars["profile"].get()
            self.group.set(next((g for g,names in COLLECTIONS.items() if profile in names),"Original"))
            self.picker.configure(values=COLLECTIONS[self.group.get()])
            self.name.set(profile or Path(path).stem)
            self.render()

    def export(self):
        data=layer(self.values())
        path=filedialog.asksaveasfilename(defaultextension=".lua",filetypes=[("Lua","*.lua")])
        if path:
            Path(path).write_text(data+"\n",encoding="utf8")
            self.status.set("Copy "+" and ".join(n+".dmesh" for n in props(self.values()))+" beside game.dvegame.")

    def apply(self):
        cfg=self.values()
        path=filedialog.askdirectory(initialdir=self.project,title="Select a folder containing game.dvegame")
        if path and messagebox.askokcancel("Apply ground layer",f"Back up and update the startup Lua script in {path} and add the two selected meshes? This replaces the previous Ground Studio layer and clears earlier render-only scatter at startup."):
            backup=install(Path(path),cfg)
            self.status.set("Applied. Backup saved as "+backup.name)


if __name__=="__main__":
    parser=argparse.ArgumentParser()
    parser.add_argument("--live",type=Path)
    parser.add_argument("--bin",type=Path,required=True)
    parser.add_argument("--project",type=Path,default=ROOT)
    args=parser.parse_args()
    root=tk.Tk()
    studio=Studio(root,args.bin/("dve_player.exe" if os.name=="nt" else "dve_player"),args.project,live=args.live)
    root.mainloop()
