"""Tk interface shared by the Forge camera launcher and optical bench."""
import tkinter as tk
from tkinter import ttk, filedialog, messagebox
import subprocess
import os
from pathlib import Path
import json
import math
import re
from PIL import Image,ImageTk
from forge_camera import AIR, BARE, CLEAR, COATS, GENERIC, REAR, bake, defaults, load, save_profile, resolution

BG,CARD,INK,MINT,MUTED="#0b1016","#162330","#eef6ff","#67ead1","#acc1d5"

def label(parent,text,size=10,color=INK):
    return tk.Label(parent,text=text,bg=parent["bg"],fg=color,justify="left",anchor="w",font=("Segoe UI",size))

def button(p,title,fn):
    return tk.Button(p,text=title,command=fn,bg=MINT,fg=BG,relief="flat",padx=11,pady=5,font=("Segoe UI",10,"bold"))

class Library:
    def __init__(self,win,root,player):
        self.win,self.root,self.player=win,root,player
        self.data=d=load(root)
        self.vars={}
        self.films=[]
        win.title("DVE Forge   /   Virtual camera library")
        win.configure(bg=BG)
        top=tk.Frame(win,bg=BG)
        top.pack(fill="x",padx=20,pady=14)
        label(top,"DVE   /   FORGE",14,MINT).pack(side="left")
        label(top,"    Virtual camera library",14).pack(side="left")
        button(top,"Save camera",self.save).pack(side="right")
        button(top,"Open",self.open).pack(side="right",padx=8)
        self.tabs=ttk.Notebook(win)
        self.tabs.pack(fill="both",expand=True,padx=18,pady=(0,16))
        def tab(name):
            t=tk.Frame(self.tabs,bg=CARD,padx=16,pady=12)
            self.tabs.add(t,text="  "+name+"  ")
            return t
        cam=tab("Camera")
        self.left=tk.Frame(cam,bg=CARD)
        self.left.pack(side="left",anchor="n")
        right=tk.Frame(cam,bg=CARD)
        right.pack(side="right",padx=(22,0),anchor="n")
        self.boxes={}
        self.choices={}
        self.lensnames={k:x["name"]+"   /   "+k for k,x in d["lenses"].items()}
        self.search=tk.StringVar()
        self.find=ttk.Combobox(self.left,state="readonly",width=14,
            values=["Find lens","Find glass","Find filter","Find sensor","Find stack"])
        self.find.current(0)
        self.find.grid(row=0,column=0,sticky="w")
        self.find.bind("<<ComboboxSelected>>",self.reset_search)
        entry=tk.Entry(self.left,textvariable=self.search,bg=BG,insertbackground=INK,fg=INK,font=("Segoe UI",11))
        entry.grid(row=0,column=1,sticky="ew",pady=4)
        entry.bind("<KeyRelease>",self.filter)
        def field(key,title,initial,items=None):
            row=len(self.vars)+1
            label(self.left,title).grid(row=row,column=0,sticky="w",padx=(0,12))
            v=self.vars[key]=tk.StringVar(value=str(initial))
            if items:
                self.choices[key]=items
                w=ttk.Combobox(self.left,width=42,values=list(items.values()),state="readonly")
                w.set(items[initial])
                self.boxes[key]=w
                def change(_):
                    if w.current()<0:return
                    v.set(list(self.choices[key])[w.current()])
                    if key=="lens":self.set_lens()
                    self.draw()
                w.bind("<<ComboboxSelected>>",change)
            else:
                w=tk.Entry(self.left,textvariable=v,bg=BG,fg=INK,insertbackground=INK,font=("Segoe UI",11))
                w.bind("<KeyRelease>",lambda _:self.draw())
            w.grid(row=row,column=1,sticky="ew",pady=5)
        lens_dict=dict(self.lensnames)
        default_lens="nikon-z-58f095-noct" if "nikon-z-58f095-noct" in lens_dict else next(iter(lens_dict),"")
        if not lens_dict:lens_dict={"":"No lenses in catalog"}
        stack_dict={AIR:AIR,REAR:REAR,**{k:s["name"]+" / "+s["kind"] for k,s in d["stacks"].items()}}
        default_stack="nikon-z6-teardown-v1" if "nikon-z6-teardown-v1" in stack_dict else AIR
        field("lens","Lens",default_lens,lens_dict)
        field("stack","Sensor stack",default_stack,stack_dict)
        field("response","RGB sensitivity",GENERIC,{x:x for x in [GENERIC,*d["responses"]]})
        photo=sorted(d["spectra"],key=lambda k:(not d["spectra"][k]["photo"],k))
        field("external","External filter",CLEAR,{CLEAR:CLEAR,**{x:x for x in photo}})
        field("glass","Extra plate",BARE,{x:x for x in [BARE,*sorted(d["glasses"])]})
        field("coat","Coating model",COATS[2],{x:x for x in COATS})
        for k,name,value in (("focal","Focal length (mm)",58),("height","Sensor height (mm)",24),
                             ("aperture","Aperture (f/)",2.8),("mm","Plate depth (mm)",1),
                             ("ev","Exposure (EV)",0),("diffusion","Diffusion (0 to 1)",0)):
            field(k,name,value)
        self.all_choices=self.choices.copy()
        self.info=label(self.left,"",10,MUTED)
        self.info.configure(wraplength=435)
        self.info.grid(row=13,columnspan=2,sticky="w",pady=10)
        label(right,"Transmission   /   visible spectrum",13,MINT).pack(anchor="w")
        self.graph=tk.Canvas(right,width=465,height=216,bg=BG,highlightthickness=0)
        self.graph.pack(pady=10)
        self.summary=label(right,"",11)
        self.summary.pack(anchor="w")
        self.note=label(right,"",10,MUTED)
        self.note.configure(wraplength=450)
        self.note.pack(anchor="w",pady=10)
        controls=tk.Frame(right,bg=CARD)
        controls.pack(anchor="w",pady=(0,8))
        label(controls,"Game caustics").pack(side="left")
        self.caustics=ttk.Combobox(controls,state="readonly",width=13,
                                   values=["Project","Off","Realtime","VR","Quality"])
        self.caustics.current(0)
        self.caustics.pack(side="left",padx=8)
        hint=label(controls,"Project keeps game keys",9,MUTED)
        hint.pack(side="left")
        self.caustics.bind("<<ComboboxSelected>>",lambda _:hint.configure(
            text="Project keeps game keys" if self.caustics.current()==0 else "F8 toggle   /   F7 quality"))
        bar=tk.Frame(right,bg=CARD)
        bar.pack(anchor="w")
        button(bar,"Run DVE project",self.launch).pack(side="left")
        if (root/"PrismGallery").is_dir():
            button(bar,"Prism Gallery",lambda:self.launch(root/"PrismGallery")).pack(side="left",padx=8)
        button(top,"Design coating",self.design_coating).pack(side="right",padx=4)
        self.lab(tab("Microscopy & EUV"))
        self.draw()

    def design_coating(self):
        try:
            from forge_photonics_ui import Photonics
        except ImportError as exc:
            messagebox.showerror("Optical manufacturing",str(exc),parent=self.win)
            return
        self.designer=Photonics(self.win,self.player,library=self)

    def apply_films(self,layers):
        self.films=[pair[:] for pair in layers]
        self.vars["coat"].set(COATS[3])
        self.boxes["coat"].set(COATS[3])
        self.draw()
        self.win.lift()

    def reset_search(self,event=None):
        self.search.set("")
        for key,items in self.all_choices.items():
            self.choices[key]=items
            self.boxes[key].configure(values=list(items.values()))
            self.boxes[key].set(items[self.vars[key].get()])
        self.draw()

    def filter(self,event=None):
        key=("lens","glass","external","response","stack")[self.find.current()]
        terms=self.search.get().lower().split()
        if not terms:
            self.reset_search()
            return
        items={k:v for k,v in self.all_choices[key].items()
               if all(t in (v+" "+k).lower() for t in terms)}
        self.choices[key]=items
        box=self.boxes[key]
        box.configure(values=list(items.values()))
        if items:
            box.current(0)
            self.vars[key].set(next(iter(items)))
            if key=="lens":self.set_lens()
            self.draw()
        else:
            box.set("No matches - previous choice retained")
            self.note.configure(text="No matches. Clear search to restore previous choice.")

    def set_lens(self):
        f,n=defaults(self.data["lenses"][self.vars["lens"].get()])
        self.vars["focal"].set(str(f))
        self.vars["aperture"].set(str(n))

    def draw(self):
        g=self.graph
        g.delete("all")
        self.result=None
        try:
            kwargs={k:v.get() if k in self.boxes else float(v.get()) for k,v in self.vars.items()}
            if kwargs["coat"]==COATS[3]:
                kwargs["films"]=self.films
            r=self.result=bake(self.data,**kwargs)
        except (ValueError,KeyError,ArithmeticError,ImportError) as exc:
            self.note.configure(text=f"Check selection or values. {exc}")
            self.info.configure(text="")
            self.summary.configure(text="")
            return
        for j in range(5):
            y=185-41*j
            g.create_line(45,y,450,y,fill="#253541")
            g.create_text(25,y,text=f"{j*25}%",fill=MUTED)
        for i in range(7):
            g.create_text(45+i*67,202,text=str(400+i*50),fill=MUTED)
        g.create_line([(45+i*6.7,185-v*164) for i,v in enumerate(r["transmission"])],fill=MINT,width=2)
        gains="    ".join(f"{c} {v:.4f}" for c,v in zip("RGB",r["gains"]))
        self.summary.configure(text=f"Vertical field of view    {math.degrees(r['verticalRadians']):.2f} degrees\nLinear gain    {gains}")
        lens=self.data["lenses"][kwargs["lens"]]
        cat=lens["catalog"]
        stack=self.data["stacks"].get(kwargs["stack"])
        self.info.configure(text=f"{lens['name']}\n{cat['elementCount']} elements   /   {cat['groupCount']} groups   /   {cat.get('imageFormat','format unknown')}\n"+
            ("Stack   "+stack["kind"]+"   /   "+str(len(stack["layers"]))+" layers" if stack else kwargs["stack"]))
        self.note.configure(text="400 to 700 nm, relative to f/2.8. Axial lens approximation. Unmatched glass absorption omitted. Diffusion uses bloom.\n"+" ".join(r["warnings"]))

    def save(self):
        self.draw()
        if not self.result:return
        path=filedialog.asksaveasfilename(parent=self.win,defaultextension=".dvecam",filetypes=[("DVE Camera","*.dvecam")])
        if path:save_profile(Path(path),self.result)

    def open(self):
        path=filedialog.askopenfilename(parent=self.win,filetypes=[("DVE Camera","*.dvecam")])
        if not path:return
        try:
            settings=json.loads(Path(path).read_text("utf8").split("\n",1)[1])
            films=settings.pop("films",None)
            if settings.get("coat")==COATS[3]:
                from forge_coatings import validate
                films=validate(films)
            self.reset_search()
            if set(settings)!=set(self.vars):raise ValueError("Unexpected fields")
            for k in self.boxes:self.choices[k][settings[k]]
            self.films=films or []
            for k,v in settings.items():
                self.vars[k].set(str(v))
                if k in self.boxes:self.boxes[k].set(self.choices[k][v])
            self.draw()
        except Exception as exc:messagebox.showerror("Camera file",str(exc),parent=self.win)

    def launch(self,project=None):
        self.draw()
        if not self.result:return
        folder=project or filedialog.askdirectory(parent=self.win,title="Select a DVE project")
        if not folder:return
        import tempfile
        temp_dir=Path(tempfile.gettempdir())/"dve_forge_camera"
        temp_dir.mkdir(parents=True,exist_ok=True)
        path=temp_dir/"active_profile.dvecam"
        save_profile(path,self.result)
        args=[str(self.player),"--renderer","vulkan","--project",str(folder),"--camera-profile",str(path)]
        mode=self.caustics.get().lower()
        if mode!="project":args+=["--caustics",mode]
        if project:args+=["--prism-gallery","--quality","fast","--ao","off","--exposure","0.24"]
        try:subprocess.Popen(args,creationflags=getattr(subprocess,"CREATE_NO_WINDOW",0))
        except OSError as exc:messagebox.showerror("DVE player",str(exc),parent=self.win)

    def lab(self,frame):
        try:
            import numpy as np
        except ImportError:
            label(frame,"Install NumPy for diffraction previews.").pack()
            return
        left=tk.Frame(frame,bg=CARD)
        left.pack(side="left",anchor="n")
        right=tk.Frame(frame,bg=CARD)
        right.pack(side="right",anchor="n")
        self.lab_image=label(right,"")
        self.lab_image.pack()
        self.lab_text=label(right,"",10,MUTED)
        self.lab_text.pack()
        fields=[]
        for name,values in [
                ("Instrument",["Microscope","EUV mirror study / NA 0.33","EUV mirror study / NA 0.55"]),
                ("Objective",[x["manufacturer"]+" / "+x["name"] for x in self.data.get("objectives",[])] or ["None"]),
                ("Filter reference",[x["manufacturer"]+" / "+x["name"] for x in self.data.get("microscopyFilters",[])] or ["None"]),
                ("Microscope wavelength (nm)",["532","405","450","488","561","638"]),
                ("EUV reflections",[str(x) for x in range(1,13)])]:
            label(left,name).pack(anchor="w")
            box=ttk.Combobox(left,state="readonly",width=52,values=values)
            box.pack(pady=(2,8))
            box.current(0)
            fields.append(box)
        fields[-1].current(5)
        info=label(left,"",10,MUTED)
        info.configure(wraplength=435)
        info.pack(anchor="w",pady=6)
        def update(_=None):
            mode,obj,fil,wave,count=fields
            euv=mode.current()
            for field in fields[1:4]:field.configure(state="disabled" if euv else "readonly")
            count.configure(state="readonly" if euv else "disabled")
            if euv:
                nm,na,span=13.5,(.33,.55)[euv-1],600
                info.configure(text=f"13.5 nm   /   reflective optics in vacuum\nAssumed 70% reflectance per mirror.\n{int(count.get())} reflections transmit up to {100*.7**int(count.get()):.2f}% in this model.\n\nIllustrative circular pupil. No production scanner prescription or mask process model.")
            else:
                objectives=self.data.get("objectives",[])
                filters=self.data.get("microscopyFilters",[])
                spec=objectives[obj.current()]["specs"] if 0<=obj.current()<len(objectives) else {}
                filt=filters[fil.current()]["specs"] if 0<=fil.current()<len(filters) else {}
                info.configure(text="  /  ".join(str(spec.get(k,"unknown")) for k in ("Magnification","NA","Immersion","Working distance"))+"\n\n"+"\n".join(f"{k}   {v}" for k,v in list(filt.items())[:4])+"\nFilter specifications are for reference only.")
                match=re.search(r"[0-9]+(?:[.][0-9]+)?",str(spec.get("NA") or ""))
                if not match or float(match.group(0))<=0:
                    self.lab_image.configure(image="",text="NA unavailable for this objective")
                    self.lab_text.configure(text="")
                    return
                nm,na,span=float(wave.get()),float(match[0]),12000
            n=400
            y,x=np.indices((n,n))-n/2
            target=(np.cos(24*np.arctan2(y,x))>0)&(np.hypot(x,y)<.45*n)
            pupil=np.fft.ifftshift(np.hypot(x,y)<=na*span/nm)
            power=abs(np.fft.ifft2(np.fft.fft2(target)*pupil))**2
            photo=ImageTk.PhotoImage(Image.fromarray(np.uint8(255*np.sqrt(np.clip(power,0,1)))))
            self.lab_image.photo=photo
            self.lab_image.configure(image=photo,text="")
            self.lab_text.configure(text=f"Coherent test target   /   width {span} nm\nRayleigh estimate for independent points   {resolution(nm,na):.2f} nm")
        for box in fields:box.bind("<<ComboboxSelected>>",update)
        self.lab_fields=fields
        update()

def open_library(win,engine):
    root=Path(os.environ.get("DVE_CAMERA_DATA",str(Path(__file__).resolve().parents[1])+"-QA"))
    if not (root/"CameraData/optics.json").is_file():
        chosen=filedialog.askdirectory(parent=win,title="Select folder containing CameraData and SurfaceStop")
        if not chosen:return
        root=Path(chosen)
    window=tk.Toplevel(win)
    try:
        return Library(window,root,Path(engine).with_name("dve_player"+Path(engine).suffix))
    except Exception as exc:
        window.destroy()
        messagebox.showerror("Virtual cameras",str(exc),parent=win)
