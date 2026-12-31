"""Forge hologram view. Keep the FFT loop off the Tk thread."""
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path
import subprocess
import tempfile
import tkinter as tk
from tkinter import filedialog, messagebox, ttk

import numpy as np
from PIL import Image, ImageTk
from forge_hologram import POSE, demo, export, gallery_args, linear_image, preview, solve, write_slide
from forge_optics import BG, CARD, AQUA, GOLD, INK, SOFT, button, combo, label, panel


class Holograms:
    def __init__(self, parent, player, sensor=None):
        self.win = w = tk.Toplevel(parent)
        w.title("DVE Forge   /   Holography")
        w.configure(bg=BG)
        self.pool = ThreadPoolExecutor(1)
        w.protocol("WM_DELETE_WINDOW", self.close)
        self.player = player
        self.job = self.solution = None
        self.sensor = sensor
        self.inputs = []
        self.version = 0

        def row():
            r = panel(w, BG)
            r.pack(fill="x", padx=18, pady=7)
            return r

        top = row()
        label(top, "FORGE    /    Holography", 15, AQUA, True).pack(side="left")
        for title, fn in [("Import image", self.load), ("Three rings", lambda: self.set_target(demo())),
                          ("Bench sensor", self.use_sensor)]:
            b = button(top, title, fn)
            b.pack(side="right", padx=3)
            if title == "Bench sensor" and sensor is None:
                b.configure(state="disabled")
        strip = row()
        self.cards = []
        for i, title in enumerate(("01    Target", "02    Phase mask", "03    Replay")):
            card = panel(strip)
            card.pack(side="left", padx=4)
            head = panel(card)
            head.pack(fill="x", padx=10, pady=8)
            label(head, title, 11, INK, True).pack(side="left")
            if i == 1:
                self.channel = combo(head, ["—"], self.phase, 8)
                self.channel.pack(side="right")
            else:
                label(head, "Linear RGB" if not i else "Intensity", 10, SOFT).pack(side="right")
            image = tk.Label(card, bg=CARD, bd=0)
            image.pack(padx=10, pady=(0,10))
            self.cards.append(image)
        options = row()
        self.mode = combo(options, ["Sequential RGB", "Monochrome"], lambda _: self.invalidate(), 16)
        self.mode.pack(side="left", padx=4)
        for name, default in [("Mono nm", 532), ("Iterations", 24), ("Focus mm", 50), ("Pitch µm", 8)]:
            label(options, name, color=SOFT).pack(side="left", padx=(10, 4))
            var = tk.StringVar(value=str(default))
            ttk.Entry(options, textvariable=var, width=6).pack(side="left")
            var.trace_add("write", lambda *_: self.invalidate())
            self.inputs.append(var)
        self.run = button(options, "Solve", self.start, True)
        self.run.pack(side="right")
        self.status = label(row(), "", 10, GOLD, wraplength=830, justify="left")
        self.status.pack(fill="x")
        label(row(), "Live projector    /    World coordinates in metres", 11, AQUA, True).pack(side="left")
        self.pose = []
        for group in range(2):
            r = row()
            for i, name in enumerate(("Origin XYZ", "Aim vector", "Up vector", "FOV °", "Power", "Range m")[3*group:3*group+3]):
                idx = 3*group+i
                vals = POSE[3*idx:3*idx+3] if idx < 3 else [POSE[6+idx]]
                label(r, name, color=SOFT, width=11).pack(side="left", padx=4)
                entry = ttk.Entry(r, width=19)
                entry.insert(0, " ".join(map(str, vals)))
                entry.pack(side="left", padx=(0,25))
                self.pose.append(entry)
        actions = row()
        self.side = combo(actions, ["64", "32", "128", "256"], lambda _: None, 5)
        label(actions, "Slide size", color=SOFT).pack(side="left", padx=4)
        self.side.pack(side="left")
        self.source = combo(actions, ["Replay", "Target"], lambda _: None, 10)
        self.source.pack(side="left", padx=8)
        button(actions, "Open in Prism Gallery", self.launch, True).pack(side="right")
        button(actions, "Export folder", self.save).pack(side="right", padx=8)
        label(row(), "RGB uses separate 638, 532 and 450 nm exposures. The live player projects the selected intensity image.",
              9, SOFT).pack(side="left")
        self.set_target(demo())
        self.start()

    def show(self, i, image):
        item = self.cards[i]
        item.photo = ImageTk.PhotoImage(image.resize((256, 256)))
        item.configure(image=item.photo)

    def set_target(self, target):
        self.target = target
        self.show(0, preview(target))
        self.invalidate()

    def invalidate(self):
        self.version += 1
        self.solution = None
        self.channel.set("—")
        for i in (1, 2):
            self.show(i, Image.new("RGB", (256, 256), BG))
        self.status.configure(text="Solve to update the masks, or select Target to project the input directly.")

    def use_sensor(self):
        a = self.sensor
        rgb = np.stack([np.asarray(Image.fromarray(p.astype("f")).resize((256, 256), Image.Resampling.BOX))
                        for p in np.moveaxis(a, -1, 0)], axis=-1)
        self.set_target(np.clip(rgb/max(1e-12, rgb.max()), 0, 1))

    def load(self):
        name = filedialog.askopenfilename(parent=self.win)
        if name:
            try:
                with Image.open(name) as image:
                    self.set_target(linear_image(image))
            except Exception as error:
                messagebox.showerror("Image import", str(error), parent=self.win)

    def start(self):
        if self.job is not None:
            return
        try:
            nm, steps, f, pitch = [v.get() for v in self.inputs]
            self.job = self.pool.submit(solve, self.target, self.mode.current() == 0,
                                        int(steps), float(f), float(pitch), int(nm))
        except ValueError:
            self.status.configure(text="Enter numeric settings and whole numbers for iterations and wavelength.")
            return
        self.job_version = self.version
        self.run.configure(state="disabled")
        self.status.configure(text="Solving phase masks…")
        self.win.after(40, self.poll)

    def poll(self):
        if not self.job.done():
            self.win.after(40, self.poll)
            return
        job, self.job = self.job, None
        self.run.configure(state="normal")
        if self.job_version != self.version:
            self.status.configure(text="Input changed. Solve again to update.")
            return
        try:
            self.solution = job.result()
            masks, replay, meta = self.solution
            self.channel.configure(values=[str(k) for k in masks])
            self.channel.current(0)
            self.phase(self.channel.get())
            self.show(2, preview(replay))
            errors = "    /    ".join(f"{c['nm']} nm   {c['initial']:.3f} → {c['error']:.3f}"
                                     for c in meta["channels"])
            self.status.configure(text=f"Field {meta['field_mm']:.3f} mm     ·     Amplitude error     {errors}")
        except Exception as error:
            self.status.configure(text=str(error))

    def phase(self, wave):
        if self.solution:
            self.show(1, Image.fromarray(self.solution[0][int(wave)]))

    def write(self, folder):
        pose = []
        for i, entry in enumerate(self.pose):
            numbers = list(map(float, entry.get().split()))
            if len(numbers) != (3 if i < 3 else 1):
                raise ValueError("Enter three values per vector and one per light setting.")
            pose.extend(numbers)
        side = int(self.side.get())
        if self.source.current() == 0:
            if self.solution is None:
                raise ValueError("Solve first, or choose Target for a direct slide.")
            return export(folder, self.target, self.solution, pose, side)
        slide = folder/"target.dveproj"
        write_slide(slide, self.target, pose, side)
        return slide

    def save(self):
        name = filedialog.askdirectory(parent=self.win)
        if name:
            try:
                folder = Path(tempfile.mkdtemp(prefix="Forge-", dir=name))
                self.status.configure(text=str(self.write(folder)))
            except Exception as error:
                messagebox.showerror("Export", str(error), parent=self.win)

    def launch(self):
        try:
            if not self.player.is_file():
                raise ValueError(f"Build dve_player alongside the optical bench. Expected {self.player}")
            folder = Path(tempfile.mkdtemp(prefix="forge-slide-"))
            slide = self.write(folder)
            with (folder/"player.log").open("w") as log:
                process = subprocess.Popen(gallery_args(self.player, slide), stdout=log,
                    stderr=subprocess.STDOUT, creationflags=getattr(subprocess, "CREATE_NO_WINDOW", 0))
            self.status.configure(text=f"Launching {slide}")
            self.win.after(3500, lambda: self.check_player(process, folder))
        except Exception as error:
            messagebox.showerror("Prism Gallery", str(error), parent=self.win)

    def check_player(self, process, folder):
        if process.poll():
            self.status.configure(text=f"Player failed. See {folder/'player.log'}")

    def close(self):
        self.pool.shutdown(wait=False, cancel_futures=True)
        self.win.destroy()
