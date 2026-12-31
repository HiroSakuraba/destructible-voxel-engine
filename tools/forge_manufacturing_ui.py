"""Interactive manufacturing bench for DVE Forge."""

import argparse
import tkinter as tk
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path
from tkinter import filedialog, ttk

import numpy as np
from forge_inverse_ui import BG, CARD, DIM, GOLD, INK, TEAL, button, label, number
from forge_manufacturing import (
    MATERIALS,
    OPS,
    PRESETS,
    STOCK,
    Part,
    artwork,
    colors,
    from_dvox,
    pattern,
    preset,
    preview,
    stock,
)
from PIL import Image, ImageTk

GUIDE = {
    "deposit": "Build upwards from the top of each column, or from the empty bed. Gray controls layer count.",
    "mill": "Cut a flat pocket from the highest selected point. The disk cutter must fit inside the mask.",
    "laser": "Ablate from each local surface. Brighter pixels cut deeper.",
    "blast": "Randomized removal leaves a matte finish. Use a different seed for a fresh pass.",
    "plate": "Coat exterior metal surfaces. Choose a metal feedstock. Sealed voids stay dry.",
    "etch": "Remove accessible surfaces. Set the substrate for selective etching. Resist protects covered surfaces.",
    "cast": "Pour metal through the white area at the rim of an open mold. Layers set fill height.",
    "demold": "Remove all mold material and keep the casting.",
    "grind": "Level the highest selected surfaces and leave a matte finish.",
    "polish": "Smooth the finish on selected upper faces without changing the shape.",
    "wear": "Wear down high points with seeded contact and polish the remaining surface.",
    "corrode": "Pit exposed metal surfaces and dull the remaining finish.",
    "resist": "Protect the bright portions of the mask with resist, then etch using All.",
    "strip": "Strip all resist from this part.",
}


def sensor_mask(rgb, n):
    # Use linear irradiance before display exposure and tone mapping.
    values = np.asarray(rgb, dtype=np.float32).reshape(n, n, 3).mean(axis=2)
    return np.rint(
        255 * np.clip(values / max(float(values.max()), 1e-10), 0, 1)
    ).astype(np.uint8)


def row(parent):
    f = tk.Frame(parent, bg=parent["bg"])
    f.pack(fill="x", pady=3, padx=10)
    return f


def combo(p, items, default, width=18):
    box = ttk.Combobox(p, values=items, state="readonly", width=width)
    box.set(default)
    box.pack(side="left", padx=3, ipady=3)
    return box


def picture(widget, img):
    widget.photo = ImageTk.PhotoImage(img, master=widget)
    widget.configure(image=widget.photo)


class Works:
    def __init__(self, win, exe, source=None, mask=None, width=64, mask_title=None, source_title=None):
        self.win, self.exe = win, Path(exe)
        self.busy = False
        self.pool = ThreadPoolExecutor(1)
        self.turn = 0
        self.part = None
        self.source = source
        self.source_mask = mask
        self.source_width = width
        win.configure(bg=BG)
        win.title("DVE Forge    /    Manufacturing")
        win.geometry("1210x818")
        win.minsize(1140, 770)
        win.protocol("WM_DELETE_WINDOW", self.close)
        top = row(win)
        label(top, "DVE   /   FORGE", 13, TEAL).pack(side="left", padx=8, pady=10)
        label(top, "Manufacturing    ", 13).pack(side="left")
        self.demo = combo(top, PRESETS, PRESETS[0], 20)
        button(top, "Load recipe", self.recipe).pack(side="left", padx=4)
        if source is not None:
            button(top, source_title or ("Artwork plate" if mask_title else "Inverse part"), self.reset_source).pack(side="left")
        for name, fn in [
            ("Export", self.export),
            ("Save job", self.save),
            ("Open", self.open),
        ]:
            button(top, name, fn, name == "Export").pack(side="right", padx=4)
        self.status = label(win, "", 10, GOLD, wraplength=1110)
        self.status.pack(side="bottom", anchor="w", padx=16, pady=8)
        body = tk.Frame(win, bg=BG)
        body.pack(expand=True, fill="both", padx=12)
        left = tk.Frame(body, bg=CARD, width=291)
        left.pack(side="left", fill="y")
        right = tk.Frame(body, bg=CARD, width=288)
        right.pack(side="right", fill="y")
        for side in (left, right):
            side.pack_propagate(False)
        mid = tk.Frame(body, bg=CARD)
        mid.pack(fill="both", expand=True, padx=10)

        def section(w, name):
            label(w, name, 10, TEAL).pack(fill="x", padx=14, pady=(11, 4))

        def value(w, name, init):
            r = row(w)
            v = tk.StringVar(win, value=str(init))
            label(r, name).pack(side="left")
            number(r, v, 8).pack(side="right")
            return v

        section(left, "01    STOCK")
        self.stock = combo(row(left), STOCK, "Disc", 28)
        self.side = value(left, "Cells per side", 64)
        self.width = value(left, "Width   mm", 64)
        r = row(left)
        button(r, "New stock", self.new).pack(side="left")
        button(r, "Open DVOX", self.import_vox).pack(side="right")
        section(left, "02    PROCESS")
        self.op = combo(row(left), list(OPS), "Laser engraving", 28)
        self.op.bind("<<ComboboxSelected>>", self.help)
        r = row(left)
        label(r, "Feed / stock    ").pack(side="left")
        self.feed = combo(r, MATERIALS[1:], "Copper", 13)
        r = row(left)
        label(r, "Affect only     ").pack(side="left")
        self.target = combo(r, ["Any", *MATERIALS[1:]], "Any", 13)
        self.layers = value(left, "Layers", 2)
        self.radius = value(left, "Mill radius   cells", 2)
        self.seed = value(left, "Random seed", 1)
        self.guide = label(left, "", 10, DIM, wraplength=253)
        self.guide.pack(padx=12, pady=5, anchor="w")
        self.help()
        self.go = button(left, "Apply process", self.apply, True)
        self.go.pack(fill="x", padx=12, pady=5)
        label(
            left,
            "Import uses the feed material for unknown DVOX finishes. New stock replaces the open part.",
            9,
            DIM,
            wraplength=252,
        ).pack(padx=12, anchor="w")
        r = row(mid)
        label(r, "WORKPIECE", 11, TEAL).pack(side="left")
        button(r, "Turn 90°", self.rotate).pack(side="right")
        button(r, "Gel printing", self.gel).pack(side="right")
        button(r, "Material fronts", self.fronts).pack(side="right", padx=6)
        self.view = label(mid, "")
        self.view.pack(pady=3)
        self.summary = label(mid, "", 10, INK)
        self.summary.pack(padx=15, fill="x", pady=3)
        self.slice = label(mid, "")
        self.slice.pack()
        self.z = tk.Scale(
            mid,
            orient="horizontal",
            bg=CARD,
            fg=INK,
            troughcolor=BG,
            highlightthickness=0,
            bd=0,
            command=self.section,
            label="Front section   /   Z     (height fitted)",
        )
        self.z.pack(fill="x", padx=22)
        self.mix = label(mid, "", 9, DIM, wraplength=500)
        self.mix.pack(padx=15, pady=3, fill="x")
        section(right, "03    MASK     /     WHITE IS ACTIVE")
        self.pattern = combo(
            row(right),
            ["All", "Circuit", "Rotor", "Rosette", "Dome", "Ring"],
            "All",
            28,
        )
        self.pattern.bind("<<ComboboxSelected>>", self.set_mask)
        self.image = label(right, "", bd=0)
        self.image.pack(pady=5)
        for event in ("<Button-1>", "<B1-Motion>", "<Button-3>", "<B3-Motion>"):
            self.image.bind(event, self.paint)
        label(right, "Left paints    /    Right erases", 9, DIM).pack()
        r = row(right)
        button(r, "Import image", self.import_mask).pack(side="left")
        button(r, "Invert", self.invert).pack(side="right")
        if mask is not None:
            button(
                right,
                mask_title or ("Use inverse mask" if source is not None else "Use sensor intensity"),
                self.original_mask,
            ).pack(fill="x", padx=10, pady=2)
        section(right, "04    PROCESS HISTORY")
        self.history = tk.Listbox(
            right,
            bg=BG,
            fg=INK,
            selectbackground=TEAL,
            selectforeground=BG,
            font=("Segoe UI", 10),
            height=7,
            highlightthickness=0,
            relief="flat",
            exportselection=False,
        )
        self.history.pack(fill="both", expand=True, padx=10, pady=5)
        self.history.bind("<Double-Button-1>", self.jump)
        r = row(right)
        button(r, "Undo", lambda: self.move(-1)).pack(side="left")
        button(r, "Redo", lambda: self.move(1)).pack(side="right")
        label(right, "Double-click a step to inspect it.", 9, DIM).pack(pady=5)
        if source is None:
            self.recipe()
        else:
            self.reset_source()

    def gel(self):
        from forge_gel_ui import Gel
        self.gel_ui = Gel(tk.Toplevel(self.win), self.exe)

    def fronts(self):
        if self.busy or self.part is None:
            return
        from forge_fronts_ui import Fronts
        self.front_ui = Fronts(self.win, self.exe, self.part)

    def close(self):
        self.pool.shutdown(wait=False, cancel_futures=True)
        self.win.destroy()

    def help(self, _=None):
        self.guide.configure(text=GUIDE[OPS[self.op.get()]])

    def message(self, text):
        self.status.configure(text=str(text))

    def work(self, fn):
        if self.busy:
            return
        self.busy = True
        self.go.configure(state="disabled")
        self.message("Processing workpiece…")
        future = self.pool.submit(fn)

        def done():
            if not future.done():
                self.win.after(40, done)
                return
            self.busy = False
            self.go.configure(state="normal")
            try:
                result = future.result()
                if isinstance(result, Part):
                    self.part = result
                    self.turn = 0
                    self.z.configure(to=result.n - 1)
                    self.z.set(result.n // 2)
                    self.side.set(result.n)
                    self.width.set(f"{result.width:g}")
                    self.message(
                        "Ready. Inspect earlier steps with Undo or double-click the history."
                    )
                elif isinstance(result, tuple):
                    self.message(
                        f"Added {result[0]:,}    /    Removed {result[1]:,}    /    Refinished {result[2]:,} cells"
                    )
                else:
                    self.message(result)
                    return
                self.refresh()
            except Exception as exc:  # noqa: BLE001 - present native and file errors
                self.message(exc)

        self.win.after(40, done)

    def recipe(self):
        name = self.demo.get()
        self.work(lambda: preset(self.exe, name))

    def reset_source(self):
        def source():
            p = Part(self.exe, self.source, self.source_width)
            p.mask = self.source_mask.copy()
            return p

        self.work(source)

    def new(self):
        kind, material = self.stock.get(), self.feed.current() + 1
        side, width = self.side.get(), self.width.get()

        def make():
            n = int(side)
            if not 16 <= n <= 128:
                raise ValueError("Choose 16 to 128 cells per side for new stock.")
            return Part(self.exe, stock(kind, n, material), float(width))

        self.work(make)

    def apply(self):
        if not self.part or self.busy:
            return
        op, feed, target = (
            OPS[self.op.get()],
            self.feed.current() + 1,
            self.target.current(),
        )
        layers, radius, seed = self.layers.get(), self.radius.get(), self.seed.get()
        self.work(lambda: self.part.apply(op, layers, feed, target, radius, seed))

    def save(self):
        if self.busy or not self.part:
            return
        path = filedialog.asksaveasfilename(
            parent=self.win,
            defaultextension=".dvefab",
            filetypes=[("Forge job", "*.dvefab")],
        )
        if path:
            self.work(lambda: self.part.save(path) or "Saved " + path)

    def open(self):
        if self.busy:
            return
        path = filedialog.askopenfilename(
            parent=self.win, filetypes=[("Forge job", "*.dvefab")]
        )
        if path:
            self.work(lambda: Part.load(self.exe, path))

    def import_vox(self):
        if self.busy:
            return
        path = filedialog.askopenfilename(
            parent=self.win, filetypes=[("DVE voxel part", "*.dvox")]
        )
        mat = self.feed.current() + 1
        if path:
            self.work(lambda: from_dvox(self.exe, path, mat))

    def export(self):
        if self.busy or not self.part:
            return
        path = filedialog.askdirectory(
            parent=self.win, title="Choose parent folder for DVOX, DMESH, STL and job"
        )
        if path:
            self.work(lambda: "Exported   /   " + str(self.part.export(path)))

    def refresh(self):
        p = self.part
        picture(self.view, preview(p.cells, self.turn))
        self.summary.configure(
            text=f"{p.n}³ grid    /    {p.pitch:.4g} mm per cell    /    {np.count_nonzero(p.cells):,} solid cells"
        )
        counts = (
            np.bincount(p.cells.ravel(), minlength=28)[1:].reshape(3, 9).sum(axis=0)
        )
        self.mix.configure(
            text="    ·    ".join(
                f"{name} {v * p.pitch**3:,.2f} mm³"
                for name, v in zip(MATERIALS[1:], counts)
                if v
            )
        )
        self.history.delete(0, "end")
        self.history.insert("end", "  00    Initial stock")
        for i, (step, *_) in enumerate(p.steps, 1):
            op = next(name for name, key in OPS.items() if key == step["op"])
            self.history.insert("end", f"  {i:02}    {op}    /    {step['layers']}")
        self.history.selection_set(p.pos)
        self.history.see(p.pos)
        self.section()
        self.mask()

    def rotate(self):
        if self.busy or not self.part:
            return
        self.turn = (self.turn + 1) % 4
        picture(self.view, preview(self.part.cells, self.turn))

    def section(self, _=None):
        if self.busy or not self.part:
            return
        cells = self.part.cells
        top = max(
            4, int(np.flatnonzero(cells.any(axis=(1, 2)))[-1]) + 3 if cells.any() else 4
        )
        img = Image.fromarray(
            colors(cells[:top, self.z.get(), :][::-1]).astype(np.uint8)
        )
        picture(self.slice, img.resize((510, 102), Image.Resampling.NEAREST))

    def jump(self, _=None):
        if self.history.curselection() and self.part and not self.busy:
            self.move(self.history.curselection()[0] - self.part.pos)

    def move(self, delta):
        if self.busy or not self.part:
            return
        pos = self.part.pos + delta
        if 0 <= pos <= len(self.part.steps):
            self.part.seek(pos)
            self.refresh()
            self.message(
                f"Step {pos} of {len(self.part.steps)}. Applying a new step replaces the later steps."
            )

    def mask(self):
        if self.pattern.get() and not np.array_equal(
            self.part.mask, pattern(self.pattern.get(), self.part.n)
        ):
            self.pattern.set("")
        im = Image.fromarray(self.part.mask).resize(
            (194, 194), Image.Resampling.NEAREST
        )
        picture(self.image, im)

    def set_mask(self, _=None):
        if self.busy or not self.part:
            return
        self.part.mask = pattern(self.pattern.get(), self.part.n)
        self.mask()

    def invert(self):
        if self.busy or not self.part:
            return
        self.part.mask = 255 - self.part.mask
        self.mask()

    def original_mask(self):
        if self.busy or not self.part:
            return
        method = (
            Image.Resampling.NEAREST
            if self.source is not None
            else Image.Resampling.BOX
        )
        self.part.mask = np.asarray(
            Image.fromarray(self.source_mask).resize((self.part.n,) * 2, method)
        ).copy()
        self.mask()

    def paint(self, e):
        if self.busy or not self.part:
            return
        n = self.part.n
        x, y = int(e.x * n / 194), int(e.y * n / 194)
        if not 0 <= x < n or not 0 <= y < n:
            return
        r = n // 72
        self.part.mask[max(0, y - r) : y + r + 1, max(0, x - r) : x + r + 1] = (
            0 if e.num == 3 or e.state & 1024 else 255
        )
        self.mask()

    def import_mask(self):
        if self.busy or not self.part:
            return
        path = filedialog.askopenfilename(
            parent=self.win,
            filetypes=[("Grayscale mask", "*.png *.jpg *.bmp *.tif *.pgm *.webp")],
        )
        if path:
            try:
                self.part.mask = artwork(path, self.part.n)
                self.mask()
            except (OSError, ValueError) as exc:
                self.message(exc)


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("--engine", required=True, type=Path)
    root = tk.Tk()
    ttk.Style().theme_use("clam")
    Works(root, parser.parse_args().engine)
    root.mainloop()
