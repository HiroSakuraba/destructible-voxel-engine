"""Forge inverse design studio. Run through the bench or with --engine dve_inverse_export."""

import argparse
import math
import tkinter as tk
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path
from tkinter import filedialog, messagebox, ttk

import numpy as np
from forge_inverse import MODES, SHADOWS, Settings, project, solve, sun
from forge_inverse_export import OPTIONS, errors, export, picture
from forge_inverse_samples import examples
from PIL import Image, ImageOps, ImageTk
from scipy import ndimage as nd

BG = "#0b111a"
CARD = "#14202e"
INK = "#e8f0f6"
DIM = "#abc0d1"
GOLD = "#ffbc80"
TEAL = "#70e1cb"


def label(p, t, size=10, color=INK, **kw):
    return tk.Label(
        p,
        text=t,
        font=("Segoe UI", size),
        fg=color,
        bg=p["bg"],
        anchor="w",
        justify="left",
        **kw,
    )


def button(p, t, fn, on=False):
    return tk.Button(
        p,
        text=t,
        command=fn,
        bg=TEAL if on else "#243548",
        fg=BG if on else INK,
        relief="flat",
        cursor="hand2",
        font=("Segoe UI", 10, "bold"),
        padx=11,
        pady=5,
    )


def check(p, t, var):
    return tk.Checkbutton(
        p,
        text=t,
        variable=var,
        bg=CARD,
        fg=INK,
        selectcolor=BG,
        activebackground=CARD,
        activeforeground=TEAL,
        font=("Segoe UI", 10),
        anchor="w",
    )


def number(p, v, width=8):
    return tk.Entry(
        p,
        textvariable=v,
        bg=BG,
        fg=INK,
        insertbackground=INK,
        relief="flat",
        font=("Consolas", 11),
        width=width,
        justify="center",
    )


def display(parent, image, side):
    image = image.resize((side, side), Image.Resampling.NEAREST)
    if image.mode == "L":
        image = ImageOps.colorize(image, "#0a111b", "#fff1d5")
    photo = ImageTk.PhotoImage(image, master=parent)
    box = tk.Label(parent, image=photo, bg=BG, bd=0)
    box.photo = photo
    return box


def render_solid(result, angle):
    # Orthographic depth buffer in a tilted inspection view.
    vol = result["volume"]
    n = len(vol)
    y, z, x = np.nonzero(vol & ~nd.binary_erosion(vol))
    x, y, z = x - n / 2 + 0.5, y - n / 2 + 0.5, z - n / 2 + 0.5
    a = math.radians(angle)
    u = x * math.cos(a) - z * math.sin(a)
    w = x * math.sin(a) + z * math.cos(a)
    v = -0.85 * y + 0.527 * w
    dep = 0.527 * y + 0.85 * w
    zoom = 225 / n
    px = np.clip(np.rint(150 + zoom * u).astype(int), 0, 299)
    py = np.clip(np.rint(150 + zoom * v).astype(int), 0, 299)
    buf = np.full((300, 300), -1000.0)
    np.maximum.at(buf, (py, px), dep * zoom)
    buf = nd.maximum_filter(buf, max(2, int(zoom * 1.45)))
    dy, dx = np.gradient(nd.gaussian_filter(buf, 0.7))
    lum = 0.3 + 0.7 * np.maximum(
        0, (0.65 + 0.4 * dx + 0.6 * dy) / np.sqrt(1 + dx**2 + dy**2)
    )
    rgb = lum[:, :, None] * [249, 172, 97]
    rgb[buf < -900] = [10, 17, 27]
    return Image.fromarray(rgb.astype("uint8"))


class Studio:
    def __init__(self, win, exe):
        self.win, self.exe = win, exe
        win.title("DVE Forge   /   Lithography and shadows")
        win.configure(bg=BG)
        win.geometry("1300x850")
        win.minsize(1090, 710)
        self.work = ThreadPoolExecutor(1)
        self.job = self.result = self.timer = None
        self.revision = 0
        self.closed = False
        self.files = examples()
        self.names = ["Unicorn", "Dragon", "Giant"]
        self.values = {
            k: tk.StringVar(value=str(v)) for k, v in vars(Settings()).items()
        }
        self.values["invert"] = tk.BooleanVar(value=False)
        self.values["bridges"] = tk.BooleanVar(value=True)
        self.out = [tk.BooleanVar(value=True) for _ in OPTIONS]
        top = tk.Frame(win, bg=BG)
        top.pack(fill="x", padx=18, pady=12)
        label(top, "DVE   /   FORGE", 14, TEAL).pack(side="left")
        label(top, "    Inverse designer", 14).pack(side="left")
        self.mode = ttk.Combobox(
            top,
            state="readonly",
            values=MODES,
            textvariable=self.values["mode"],
            width=23,
        )
        self.mode.pack(side="left", padx=18)
        self.mode.bind("<<ComboboxSelected>>", self.change_mode)
        self.save = button(top, "Export...", self.save_design)
        self.save.pack(side="right")
        button(top, "Manufacture", self.manufacture).pack(side="right",padx=4)
        self.go = button(top, "Solve design", self.start, True)
        self.go.pack(side="right", padx=8)
        self.status = label(win, "", 10, GOLD, wraplength=1050)
        self.status.pack(side="bottom", anchor="w", padx=18, pady=8)
        self.progress = ttk.Progressbar(win, maximum=1)
        self.progress.pack(side="bottom", fill="x", padx=18)
        body = tk.Frame(win, bg=BG)
        body.pack(fill="both", expand=True, padx=14, pady=(0, 10))
        tabs = ttk.Notebook(body)
        tabs.pack(side="left", fill="y")
        self.inputs, self.controls, self.outputs = [
            tk.Frame(tabs, bg=CARD, width=312) for _ in range(3)
        ]
        for tab, name in zip(
            (self.inputs, self.controls, self.outputs),
            ("Targets", "Optics & solve", "Outputs"),
        ):
            tabs.add(tab, text=" " + name + " ")
            tab.pack_propagate(False)
        # Keep emitter and receiver fields accessible on small displays.
        panel = self.controls
        bar = ttk.Scrollbar(panel)
        bar.pack(side="right", fill="y")
        canvas = tk.Canvas(
            panel, bg=CARD, highlightthickness=0, yscrollcommand=bar.set, width=290
        )
        canvas.pack(fill="both", expand=True)
        bar.configure(command=canvas.yview)
        self.controls = tk.Frame(canvas, bg=CARD)
        window = canvas.create_window(0, 0, window=self.controls, anchor="nw")
        canvas.bind(
            "<Configure>", lambda e: canvas.itemconfigure(window, width=e.width)
        )
        self.controls.bind(
            "<Configure>", lambda _: canvas.configure(scrollregion=canvas.bbox("all"))
        )
        self.tabs = tabs
        self.right = tk.Frame(body, bg=CARD, width=272)
        self.right.pack(side="right", fill="y")
        self.right.pack_propagate(False)
        self.center = tk.Frame(body, bg=CARD)
        self.center.pack(fill="both", expand=True, padx=10)
        label(self.center, "  PROJECTION REVIEW", 11, TEAL).pack(fill="x", pady=10)
        label(
            self.center, "   Target      /      Simulation      /      Error", 10
        ).pack(fill="x")
        label(self.center, "   Orange = missing     Blue = extra", 9, DIM).pack(
            fill="x", pady=(0, 6)
        )
        scroll = ttk.Scrollbar(self.center)
        scroll.pack(side="right", fill="y")
        self.chart = tk.Canvas(
            self.center, bg=CARD, highlightthickness=0, yscrollcommand=scroll.set
        )
        self.chart.pack(fill="both", expand=True)
        scroll.configure(command=self.chart.yview)
        self.page = tk.Frame(self.chart, bg=CARD)
        self.chart.create_window((0, 0), window=self.page, anchor="nw")
        self.page.bind(
            "<Configure>",
            lambda _: self.chart.configure(scrollregion=self.chart.bbox("all")),
        )
        self.page.bind(
            "<MouseWheel>",
            lambda e: self.chart.yview_scroll(-int(e.delta / 120), "units"),
        )
        label(self.outputs, "Export formats", 13, TEAL).pack(padx=14, pady=12, fill="x")
        for text, var in zip(OPTIONS, self.out):
            check(self.outputs, text, var).pack(padx=14, pady=4, fill="x")
        label(
            self.outputs,
            "Every run gets a new folder with settings and an HTML report. STL uses millimetres. Native assets use metres. Check unsupported areas and print limits in a slicer.",
            10,
            DIM,
            wraplength=274,
        ).pack(padx=14, pady=15)
        button(self.outputs, "Choose destination...", self.save_design).pack(
            anchor="w", padx=14
        )
        self.angles = []
        self.make_controls()
        self.solar()
        for var in self.values.values():
            var.trace_add("write", self.changed)
        win.protocol("WM_DELETE_WINDOW", self.close)
        self.autostart = win.after(100, self.start)

    def close(self):
        self.closed = True
        self.revision += 1
        self.work.shutdown(wait=False, cancel_futures=True)
        if self.timer:
            self.win.after_cancel(self.timer)
        if self.autostart:
            self.win.after_cancel(self.autostart)
        self.win.destroy()

    def changed(self, *args):
        self.revision += 1
        self.save.configure(state="disabled")
        self.status.configure(
            text="Settings changed. Solve again to update the preview and exports."
        )

    def change_mode(self, event=None):
        self.make_controls()
        self.targets()
        self.tabs.select(0)

    def make_controls(self):
        for c in self.controls.winfo_children():
            c.destroy()
        mode = self.values["mode"].get()

        def field(key, title):
            row = tk.Frame(self.controls, bg=CARD)
            row.pack(fill="x", padx=11, pady=2)
            label(row, title).pack(side="left")
            number(row, self.values[key]).pack(side="right", ipady=2)

        for key, title in (
            ("size", "Grid resolution"),
            ("width", "Object width  mm"),
            ("wavelength", "Light  nm"),
            ("na", "Lens resolution  NA"),
            ("focus", "Focus distance  mm"),
            ("distance", "Receiver distance  mm"),
            ("blur", "Blur radius  mm"),
            ("exposure", "Exposure multiplier"),
            ("threshold", "Threshold"),
            ("feature", "Minimum feature  mm"),
            ("iterations", "Solver iterations"),
            ("edge", "Edge accuracy weight"),
            ("tolerance", "Tolerance  ± mm"),
        ):
            field(key, title)
        if mode not in SHADOWS:
            field("depth", "Depth  mm")
        if mode in ("Light pattern", "Architectural"):
            for key, title in (
                ("lamp", "Source distance  mm"),
                ("source", "Emitter diameter  mm"),
                ("angle", "Wall tilt  deg"),
                ("radius", "Curve radius  mm (0 flat)"),
            ):
                field(key, title)
            ttk.Combobox(
                self.controls,
                textvariable=self.values["lights"],
                values=["White", "RGB", "Amber + blue"],
                state="readonly",
            ).pack(pady=4)
        if mode == "Engraved relief":
            field("azimuth", "Light azimuth  deg")
            field("elevation", "Light elevation  deg")
        if mode == "Hidden message":
            field("hour", "Local solar hour")
            field("latitude", "Latitude  deg")
            field("declination", "Solar declination  deg")
        label(
            self.controls,
            "Grid limit 96 for sculptures, 256 for plates. Match focus to receiver distance for a sharp image.",
            9,
            DIM,
            wraplength=272,
        ).pack(pady=7)

    def solar(self):
        lat = float(self.values["latitude"].get())
        dec = float(self.values["declination"].get())
        times = np.linspace(8, 16, len(self.files)) if len(self.files) > 1 else [12]
        self.set_angles([sun(h, lat, dec) for h in times])

    def set_angles(self, angles):
        self.angles = []
        for pair in angles:
            vs = [tk.StringVar(value=f"{v:.4f}") for v in pair]
            for v in vs:
                v.trace_add("write", self.changed)
            self.angles.append(vs)
        self.targets()
        self.changed()

    def choose(self, idx=None):
        paths = filedialog.askopenfilenames(
            parent=self.win,
            title="Choose one to eight pictures",
            filetypes=[
                ("Pictures", "*.png *.jpg *.jpeg *.bmp *.pgm *.ppm *.webp *.tif *.tiff")
            ],
        )
        if not paths:
            return
        try:
            if len(paths) > 8:
                raise ValueError("Choose up to eight pictures.")
            imgs = []
            for path in paths:
                with Image.open(path) as im:
                    imgs.append(ImageOps.exif_transpose(im).convert("RGBA"))
            if idx is None:
                self.files = imgs
                self.names = [Path(p).stem for p in paths]
                self.set_angles([(i * 180 / len(imgs), 0) for i in range(len(imgs))])
            else:
                self.files[idx] = imgs[0]
                self.names[idx] = Path(paths[0]).stem
                self.targets()
                self.changed()
        except (ValueError, OSError, Image.DecompressionBombError) as exc:
            messagebox.showerror("Image", str(exc), parent=self.win)

    def demo(self):
        self.files = examples()
        self.names = ["Unicorn", "Dragon", "Giant"]
        for key, value in vars(Settings()).items():
            self.values[key].set(value)
        self.make_controls()
        self.solar()
        if not self.job:
            self.start()

    def targets(self):
        p = self.inputs
        for c in p.winfo_children():
            c.destroy()
        row = tk.Frame(p, bg=CARD)
        row.pack(padx=10, pady=12, fill="x")
        button(row, "Import pictures", self.choose).pack(side="left")
        button(row, "Day demo", self.demo).pack(side="right")
        mode = self.values["mode"].get()
        multi = mode in SHADOWS
        count = len(self.files) if multi and mode != "Single shadow" else 1
        if mode == "Dual shadow":
            count = min(2, count)
        label(
            p,
            "Picture                       Azimuth     Elevation"
            if multi
            else "Picture",
            10,
            TEAL,
        ).pack(padx=12, fill="x")
        for i in range(count):
            row = tk.Frame(p, bg=CARD)
            row.pack(fill="x", padx=10, pady=3)
            button(row, self.names[i][:14], lambda k=i: self.choose(k)).pack(
                side="left"
            )
            if multi and not (mode == "Hidden message" and i == 0):
                for v in reversed(self.angles[i]):
                    number(row, v, 7).pack(side="right", padx=3, ipady=3)
            elif multi:
                label(row, "Solar hour", 10, GOLD).pack(side="right")
        if multi:
            row = tk.Frame(p, bg=CARD)
            row.pack(padx=10, pady=8, fill="x")

            def solar():
                try:
                    self.solar()
                except ValueError as exc:
                    self.status.configure(text=str(exc))

            button(row, "08–16 solar", solar).pack(side="left")
            button(
                row,
                "Even turns",
                lambda: self.set_angles(
                    [(180 * i / len(self.files), 0) for i in range(len(self.files))]
                ),
            ).pack(side="right")
        check(p, "Invert picture", self.values["invert"]).pack(fill="x", padx=10)
        if mode != "Engraved relief":
            check(p, "Join separate pieces", self.values["bridges"]).pack(
                fill="x", padx=10
            )
        helptext = {
            "Hidden message": "First shadow uses the solar hour, latitude and declination in Optics. Other images set competing directions. Inspect other hours to check visibility.",
            "Engraved relief": "Bright pixels target stronger diffuse shading. Choose the raking light and depth in Optics.",
            "Light pattern": "White areas transmit light. Set source size, lamp distance, wall curvature, tilt and lamp colors in Optics.",
            "Architectural": "A rigid rim, columns and crossbars stay solid while the openings are solved.",
            "Corrected mask": "White pixels transmit light. The optimizer adjusts the binary openings for the selected blur and exposure.",
        }.get(
            mode,
            "Bright pixels mark the desired shadow. Use individual picture buttons to replace targets. Each screen faces its light. Even turns models rotation about the vertical axis.",
        )
        label(p, helptext, 10, DIM, wraplength=276).pack(anchor="w", padx=12, pady=10)

    def start(self):
        if self.autostart:
            self.win.after_cancel(self.autostart)
            self.autostart = None
        if self.job:
            if not self.saving:
                self.changed()
                self.status.configure(text="Cancelling...")
            return
        try:
            kw = {k: v.get() for k, v in self.values.items()}
            for k, v in kw.items():
                if k in ("size", "iterations"):
                    kw[k] = int(v)
                elif k not in ("mode", "invert", "lights", "bridges"):
                    kw[k] = float(v)
            s = Settings(**kw)
            s.grid()
            angles = [tuple(float(v.get()) for v in pair) for pair in self.angles]
        except ValueError as exc:
            self.status.configure(text=str(exc))
            return
        self.params = s
        self.current = self.revision
        self.result = None  # a failed re-solve must not export the previous geometry
        self.labels = self.names.copy()
        self.fraction = 0

        def tick(f):
            if self.closed or self.current != self.revision:
                raise ValueError("Cancelled after edit.")
            self.fraction = f

        self.go.configure(text="Cancel")
        self.save.configure(state="disabled")
        self.status.configure(text="Solving the shared geometry...")
        self.saving = False
        self.job = self.work.submit(solve, s, self.files.copy(), angles, tick)
        self.win.after(40, self.poll)

    def poll(self):
        if self.closed:
            return
        self.progress.configure(value=self.fraction)
        if not self.job.done():
            self.win.after(50, self.poll)
            return
        job, self.job = self.job, None
        self.go.configure(text="Solve design", state="normal")
        try:
            result = job.result()
            if self.saving:
                self.status.configure(text="Saved   /   " + str(result))
            elif self.current == self.revision:
                self.result = result
                self.show()
            if self.current == self.revision:
                self.save.configure(state="normal")
        except Exception as exc:  # noqa: BLE001 - report worker failures in the editor
            if self.saving and self.current == self.revision:
                self.save.configure(state="normal")
            self.status.configure(text="Could not finish   /   " + str(exc))

    def manufacture(self):
        if self.job or not self.result or self.revision != self.current:
            self.status.configure(text="Solve the current design before handing it to Manufacturing.")
            return
        from forge_manufacturing_ui import Works
        self.manufacturing=Works(tk.Toplevel(self.win), self.exe,
            self.result["volume"].astype(np.uint8),self.result["mask"].astype(np.uint8)*255,self.params.width)

    def save_design(self):
        if self.job or not self.result or self.revision != self.current:
            self.status.configure(text="Solve the current design before exporting.")
            return
        folder = filedialog.askdirectory(parent=self.win, title="Choose parent folder")
        if not folder:
            return
        choices = [k for k, v in zip(OPTIONS, self.out) if v.get()]
        self.saving = True
        self.status.configure(text="Building and verifying assets...")
        self.go.configure(state="disabled")
        self.save.configure(state="disabled")
        self.job = self.work.submit(
            export, Path(folder), self.params, self.result, self.exe, choices
        )
        self.win.after(50, self.poll)

    def show(self):
        if self.timer:
            self.win.after_cancel(self.timer)
            self.timer = None
        r = self.result
        s = self.params
        for c in (*self.page.winfo_children(), *self.right.winfo_children()):
            c.destroy()
        self.chart.yview_moveto(0)
        side = max(
            104,
            min(
                (self.chart.winfo_width() - 42) // 3,
                (self.chart.winfo_height() // min(3, len(r["scores"]))) - 39,
            ),
        )
        for i, (t, p, m) in enumerate(zip(r["targets"], r["outputs"], r["scores"])):
            title = f"{i + 1:02}   {self.labels[i][:18]}     {m['iou']:.1%} overlap   /   {m['missing']} missing   /   {m['extra']} extra   /   RMSE {m['rmse']:.3f}"
            row = tk.Frame(self.page, bg=CARD)
            row.pack(anchor="w", pady=(0, 4))
            line = label(row, title, 9, TEAL)
            line.grid(row=0, column=0, columnspan=3, sticky="w", padx=8, pady=2)
            for j, image in enumerate(
                [picture(t), picture(p), errors(t, p, s.threshold)]
            ):
                cell = display(row, image, side)
                cell.grid(row=1, column=j, padx=5)
                cell.bind(
                    "<MouseWheel>",
                    lambda e: self.chart.yview_scroll(-int(e.delta / 120), "units"),
                )
        right = self.right
        label(right, "SOLVED GEOMETRY", 11, TEAL).pack(padx=14, pady=10, fill="x")
        label(
            right,
            f"{r['n']} cells across   /   {s.width / r['n']:.3g} mm pitch\n{r['volume'].sum():,} voxels   /   {r['components']} piece{'s' if r['components'] != 1 else ''}",
            10,
        ).pack(padx=14, fill="x")
        if s.mode in SHADOWS:
            display(right, render_solid(r, 32), 205).pack(pady=6)
            screen = label(right, "")
            screen.pack()
            title = label(right, "", 10, DIM)
            title.pack()

            def update(_=None):
                if self.timer:
                    self.win.after_cancel(self.timer)
                self.timer = self.win.after(70, draw)

            def draw():
                self.timer = None
                try:
                    pose = (
                        sun(hour.get(), s.latitude, s.declination)
                        if solar.get()
                        else (az.get(), el.get())
                    )
                    image = ImageOps.colorize(
                        picture(project(r["volume"], pose, s)), "#ffeed1", "#1a2030"
                    )
                    screen.photo = ImageTk.PhotoImage(
                        image.resize((168, 168), Image.Resampling.BILINEAR),
                        master=right,
                    )
                    screen.configure(image=screen.photo)
                    title.configure(text=f"Az {pose[0]:.1f}   /   El {pose[1]:.1f} deg")
                except ValueError:
                    screen.configure(image="")
                    title.configure(text="Sun below horizon")

            solar = tk.BooleanVar(value=s.mode == "Hidden message")

            def slider(name, lo, hi, start):
                v = tk.DoubleVar(value=start)
                line = tk.Frame(right, bg=CARD)
                line.pack(fill="x", padx=8)
                label(line, name, 9).pack(side="left")
                tk.Scale(
                    line,
                    from_=lo,
                    to=hi,
                    variable=v,
                    resolution=0.1,
                    command=update,
                    orient="horizontal",
                    length=157,
                    width=8,
                    bg=CARD,
                    fg=INK,
                    troughcolor=BG,
                    bd=0,
                    highlightthickness=0,
                ).pack(side="right")
                return v

            az = slider("Azimuth", -180, 360, r["angles"][0][0])
            el = slider("Elevation", -90, 90, r["angles"][0][1])
            opt = check(right, "Follow solar time", solar)
            opt.configure(command=update)
            opt.pack()
            hour = slider("Hour", 0, 24, s.hour)
            draw()
        else:
            data = (
                r["height"] / max(r["height"].max(), 0.001)
                if s.mode == "Engraved relief"
                else r["mask"]
            )
            display(right, picture(data), 240).pack(pady=14)
            label(
                right,
                "Height map"
                if s.mode == "Engraved relief"
                else "Corrected transmission",
                11,
                TEAL,
            ).pack()
            label(
                right,
                f"Weighted loss\nOriginal    {r['initial']:.5f}\nFinal          {r['loss']:.5f}",
                11,
            ).pack(anchor="w", padx=16, pady=12)
        self.status.configure(
            text=f"{s.mode}    /    Scores include any joining bridges. Overlap is intersection divided by union. Inspect each result before printing."
        )


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--engine", type=Path, required=True)
    args = parser.parse_args()
    win = tk.Tk()
    ttk.Style().theme_use("clam")
    Studio(win, args.engine)
    win.mainloop()


if __name__ == "__main__":
    main()
