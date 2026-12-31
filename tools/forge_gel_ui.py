"""Launch from Forge Manufacturing or run with --engine path/to/dve_inverse_export."""

import argparse
import subprocess
import tkinter as tk
from pathlib import Path
from tkinter import filedialog, messagebox, ttk

import numpy as np
from forge_gel import CORE, MODES, SHAPES, VIEWS, Flex, Job, N, Tank, player_project
from forge_gel_view import HEIGHT, WIDTH, Camera, frame
from forge_inverse_ui import BG, CARD, DIM, GOLD, INK, TEAL, button, label
from PIL import Image, ImageTk

HELP = (
    "Draw a filament inside a supporting bath. Amber dots show displaced gel returning to rest.",
    "Heat spreads and cools. Regions that cross the gel threshold remain solid in this model.",
    "Overlapping light footprints add exposure. Change strength to compare solid edges.",
    "A squared light response localizes the virtual focus. Compare it with Light cure.",
    "Pink marks a removable core. Wash opens the ends and clears accessible material.",
)
LEGEND = (
    "Teal   Polymer      Pink   Temporary core      Gold   Clamp",
    "Blue   Cool      Orange   Hot      Heat is active in Thermal laser",
    "Blue   Partial exposure      Orange   Set",
    "Blue   Resting bath      Amber   Displaced bath",
    "Blue   Relaxed      Orange   Distorted      Gold   Clamp",
)


def row(parent):
    p = tk.Frame(parent, bg=parent["bg"])
    p.pack(fill="x", padx=10, pady=3)
    return p


def choice(parent, items, fn, width=21):
    box = ttk.Combobox(parent, values=items, width=width, state="readonly")
    box.current(0)
    box.bind("<<ComboboxSelected>>", lambda _: fn())
    box.pack(fill="x", padx=12, pady=5, ipady=3)
    return box


def slider(p, title, default, fn, low=0, high=1, step=0.05):
    line = row(p)
    label(line, title, 10, DIM).pack(side="left")
    readout = label(line, f"{default:g}", 10, TEAL)
    readout.pack(side="right")
    var = tk.DoubleVar(p, default)
    w = tk.Scale(
        p,
        from_=low,
        to=high,
        resolution=step,
        orient="horizontal",
        variable=var,
        bg=p["bg"],
        troughcolor="#31465a",
        activebackground=TEAL,
        fg=INK,
        highlightthickness=0,
        bd=0,
        showvalue=False,
        sliderlength=15,
    )
    w.pack(fill="x", padx=12, pady=(0, 4))

    def changed(*_):
        readout.configure(text=f"{var.get():g}")
        fn()

    var.trace_add("write", changed)
    return var


def heading(parent, title):
    label(parent, title, 11, TEAL).pack(anchor="w", padx=12, pady=(12, 4))


class Gel:
    def __init__(self, win, engine):
        self.win, self.engine = win, Path(engine).resolve()
        win.title("DVE Forge   /   Gel printing")
        win.configure(bg=BG)
        win.geometry("1240x802")
        win.minsize(1080, 715)
        win.protocol("WM_DELETE_WINDOW", self.close)
        self.timer = self.pending = self.paint_timer = None
        self.playing = self.loading = self.washed = False
        self.flex = self.drag = None
        self.yaw, self.pitch = 32, 19
        self.stroke = ()
        self.tank = Tank(Job())
        top = row(win)
        label(top, "DVE   /   FORGE", 12, TEAL).pack(side="left", padx=8, pady=12)
        label(top, "Gel printing", 15).pack(side="left", padx=12)
        for name, fn in [
            ("Export part", self.export),
            ("Manufacturing", self.transfer),
            ("Snapshot", self.snapshot),
            ("Save job", self.save),
            ("Open", self.open),
        ]:
            button(top, name, fn, name == "Export part").pack(side="right", padx=3)
        self.status = label(win, "", 10, GOLD, wraplength=1050)
        self.status.pack(side="bottom", fill="x", padx=20, pady=7)
        area = row(win)
        area.pack_configure(fill="both", expand=True)
        left, right, mid = [tk.Frame(area, bg=CARD) for _ in range(3)]
        for p, side in ((left, "left"), (right, "right")):
            p.configure(width=245)
            p.pack(side=side, fill="y", padx=4)
            p.pack_propagate(False)
        mid.pack(fill="both", expand=True, padx=4)
        heading(left, "01    PROCESS")
        self.mode = choice(left, MODES, self.change_mode)
        self.help = label(left, HELP[0], 10, DIM, wraplength=215)
        self.help.pack(padx=12, pady=6, anchor="w")
        heading(left, "02    PATH")
        self.shape = choice(left, SHAPES, self.change_shape)
        button(left, "Draw a stroke", self.sketch).pack(padx=12, fill="x", pady=4)
        self.radius = slider(left, "Brush radius", 3.2, self.rebuild, 2, 5, 0.1)
        self.power = slider(left, "Strength", 1, self.rebuild, 0.4, 2)
        self.recovery = slider(left, "Bath recovery", 0.45, self.rebuild)
        self.width = slider(left, "Export width (mm)", 64, self.retune, 10, 300, 1)
        self.wash_btn = button(left, "Wash out core", self.wash)
        self.wash_btn.pack(fill="x", padx=12, pady=8)
        self.wash_btn.configure(state="disabled")
        heading(right, "03    INSPECTION")
        self.view = choice(right, VIEWS, self.inspect)
        self.axis = choice(
            right,
            ("Cut depth   /   Z", "Cut height   /   Y", "Cut width   /   X"),
            self.repaint,
        )
        self.cut = slider(right, "Visible volume (%)", 100, self.repaint, 0, 100, 1)
        self.bath = tk.BooleanVar(win, True)
        tk.Checkbutton(
            right,
            text="Show support bath",
            variable=self.bath,
            command=self.repaint,
            bg=CARD,
            fg=INK,
            selectcolor=BG,
            activebackground=CARD,
            activeforeground=INK,
            font=("Segoe UI", 10),
        ).pack(anchor="w", padx=9)
        button(right, "Reset view", self.reset_camera).pack(fill="x", padx=12, pady=6)
        heading(right, "04    SOFT BODY")
        self.test_btn = button(right, "Test deformation", self.test, True)
        self.test_btn.pack(fill="x", padx=12, pady=5)
        self.stiffness = slider(right, "Stiffness", 0.6, self.retune)
        self.gravity = slider(right, "Gravity", 0.5, self.repaint)
        self.press = slider(right, "Compression", 0, self.repaint)
        self.stretch = slider(right, "Stretch", 0, self.repaint)
        label(
            right,
            "In test mode, pull the shape with the mouse. Release to see it rebound. Right-drag to orbit.",
            10,
            DIM,
            wraplength=209,
        ).pack(padx=12, pady=8, anchor="w")
        self.stats = label(mid, "", 10, TEAL)
        self.stats.pack(fill="x", padx=14, pady=10)
        timeline = row(mid)
        timeline.pack_configure(side="bottom", pady=10)
        self.play_btn = button(timeline, "Play", self.play, True)
        self.play_btn.pack(side="left")
        button(timeline, "Reset", lambda: self.jump(0)).pack(side="left", padx=4)
        button(timeline, "Finish", lambda: self.jump(1)).pack(side="right")
        self.speed = ttk.Combobox(
            timeline, values=("0.5x", "1x", "2x", "4x"), state="readonly", width=5
        )
        self.speed.current(1)
        self.speed.pack(side="right", padx=7)
        self.seek = ttk.Scale(timeline, from_=0, to=1, command=self.scrub)
        self.seek.pack(side="left", expand=True, fill="x", padx=8)
        self.legend = label(mid, LEGEND[0], 10, DIM)
        self.legend.pack(side="bottom", fill="x", padx=14, pady=6)
        self.canvas = tk.Canvas(mid, bg="#0c1724", highlightthickness=0)
        self.canvas.pack(fill="both", expand=True, padx=10)
        self.canvas.bind("<Configure>", lambda e: self.repaint())
        for key in (1, 3):
            self.canvas.bind(f"<Button-{key}>", self.start_drag)
            self.canvas.bind(f"<B{key}-Motion>", self.move)
            self.canvas.bind(f"<ButtonRelease-{key}>", self.release)
        self.jump(0.58)
        self.note(
            "Drag to orbit. Scrub the timeline or press Play. All process values are illustrative."
        )

    def note(self, text):
        self.status.configure(text=text)

    def close(self):
        for key in ("timer", "pending", "paint_timer"):
            self.cancel(key)
        self.win.destroy()

    def cancel(self, key):
        handle = getattr(self, key)
        if handle is not None:
            self.win.after_cancel(handle)
            setattr(self, key, None)

    def current(self):
        return Job(
            self.mode.get(),
            self.shape.get(),
            self.radius.get(),
            self.power.get(),
            self.recovery.get(),
            self.stiffness.get(),
            self.width.get(),
            self.stroke,
        )

    def change_mode(self):
        self.help.configure(text=HELP[self.mode.current()])
        self.view.current(1 if self.mode.current() == 1 else 0)
        self.wash_btn.configure(
            state="normal" if self.mode.current() == 4 else "disabled"
        )
        self.rebuild()

    def change_shape(self):
        if self.shape.get() == SHAPES[-1] and not self.stroke:
            self.shape.set(self.tank.job.shape)
            self.sketch()
        else:
            self.rebuild()

    def retune(self):
        if not self.loading and self.pending is None:
            self.tank.job = self.current()
            if self.flex is not None:
                self.flex.set_stiffness(self.stiffness.get())
            self.repaint()

    def rebuild(self):
        if self.loading:
            return
        self.stop()
        self.cancel("pending")
        self.pending = self.win.after(130, self.apply)

    def apply(self):
        self.cancel("pending")
        try:
            tank = Tank(self.current())
        except (TypeError, ValueError) as e:
            self.note(str(e))
            self.shape.set(self.tank.job.shape)
            self.stroke = self.tank.job.stroke
            return
        fraction = self.tank.tick / self.tank.end
        self.tank = tank
        self.jump(fraction)
        self.note("Updated job. The timeline shows the same fraction of the new path.")

    def flush(self):
        if self.pending is not None:
            self.apply()

    def inspect(self):
        if self.view.current() == 4 and self.flex is None:
            self.test()
        elif self.view.current() == 3:
            self.bath.set(True)
            if self.flex is not None:
                self.stop()
        self.repaint()

    def repaint(self):
        if self.paint_timer is None:
            self.paint_timer = self.win.after_idle(self.redraw)

    def redraw(self):
        self.cancel("paint_timer")
        self.cam = Camera(self.yaw, self.pitch)
        self.image = frame(
            self.tank,
            self.cam,
            self.view.get(),
            (1, 0, 2)[self.axis.current()],
            self.cut.get(),
            self.washed,
            self.flex,
            self.bath.get(),
        )
        w, h = self.canvas.winfo_width(), self.canvas.winfo_height()
        self.scale = min(w / WIDTH, h / HEIGHT)
        self.offset = np.array(
            [(w - WIDTH * self.scale) / 2, (h - HEIGHT * self.scale) / 2]
        )
        size = (max(1, round(WIDTH * self.scale)), max(1, round(HEIGHT * self.scale)))
        self.photo = ImageTk.PhotoImage(
            self.image.resize(size, Image.Resampling.BILINEAR), master=self.win
        )
        self.canvas.delete("all")
        self.canvas.create_image(w / 2, h / 2, image=self.photo)
        vol = self.output()
        n = np.count_nonzero(vol)
        state = "LOAD TEST" if self.flex else "WASHED" if self.washed else "PRINT"
        self.stats.configure(
            text=f"{state}     /     {self.tank.tick / self.tank.end:.0%}       {n:,} voxels       "
            f"{n * (self.tank.job.width / N) ** 3:,.1f} mm³"
        )
        self.legend.configure(text=LEGEND[self.view.current()])
        self.loading = True
        self.seek.set(self.tank.tick / self.tank.end)
        self.loading = False

    def start_drag(self, e):
        self.drag = (e.x, e.y, None)
        if self.flex is not None and e.num == 1:
            idx = self.cam.pick(self.flex.pos, ([e.x, e.y] - self.offset) / self.scale)
            self.drag = (e.x, e.y, idx)

    def move(self, e):
        if self.drag is None:
            return
        x, y, i = self.drag
        if i is not None and self.flex is not None:
            self.flex.grab(i, self.cam.delta(e.x - x, e.y - y) / self.scale)
        else:
            self.yaw += (e.x - x) * 0.5
            self.pitch = np.clip(self.pitch + (e.y - y) * 0.45, -85, 85)
            self.drag = (e.x, e.y, None)
        self.repaint()

    def release(self, e):
        self.drag = None
        if self.flex is not None:
            self.flex.load = None

    def reset_camera(self):
        self.yaw, self.pitch = 32, 19
        self.cut.set(100)

    def stop(self):
        self.cancel("timer")
        self.playing = False
        self.drag = self.flex = None
        self.play_btn.configure(text="Play")
        self.test_btn.configure(text="Test deformation")
        if self.view.get() == VIEWS[4]:
            self.view.current(0)
        self.repaint()

    def jump(self, fraction):
        self.stop()
        self.washed = False
        self.wash_btn.configure(text="Wash out core")
        self.tank.seek(round(fraction * self.tank.end))
        self.repaint()

    def scrub(self, value):
        if not self.loading:
            self.flush()
            self.jump(float(value))

    def play(self):
        self.flush()
        if self.playing:
            self.stop()
            return
        self.stop()
        if self.tank.tick == self.tank.end:
            self.jump(0)
        self.playing = True
        self.play_btn.configure(text="Pause")
        self.advance()

    def advance(self):
        self.timer = None
        if self.flex is not None:
            for _ in range(3):
                self.flex.step(self.gravity.get(), self.press.get(), self.stretch.get())
        elif self.playing:
            steps = max(1, round(self.tank.end / 90 * float(self.speed.get()[:-1])))
            self.tank.seek(min(self.tank.end, self.tank.tick + steps))
            if self.tank.tick == self.tank.end:
                self.stop()
                return
        else:
            return
        self.redraw()
        self.timer = self.win.after(24, self.advance)

    def wash(self):
        self.flush()
        self.stop()
        if self.tank.job.mode != MODES[4]:
            return
        self.tank.seek(self.tank.end)
        self.washed = not self.washed
        self.wash_btn.configure(text="Restore core" if self.washed else "Wash out core")
        self.view.current(0)
        remaining = np.count_nonzero(self.output() == CORE)
        self.note(
            f"{remaining:,} core voxels left. Use a cut plane to inspect the cavity."
        )
        self.repaint()

    def output(self):
        return self.tank.volume(True) if self.washed else self.tank.cells

    def test(self):
        self.flush()
        if self.flex is not None:
            self.stop()
            return
        self.stop()
        self.tank.seek(self.tank.end)
        try:
            self.flex = Flex(self.output(), self.stiffness.get())
        except ValueError as e:
            self.note(str(e))
            return
        self.view.current(4)
        self.test_btn.configure(text="End test")
        self.note(
            "Drag the part to bend it. Export and Manufacturing use the unloaded shape."
        )
        self.advance()

    def snapshot(self):
        self.flush()
        self.redraw()
        snapshot = self.image
        path = filedialog.asksaveasfilename(
            parent=self.win, defaultextension=".png", filetypes=[("PNG", "*.png")]
        )
        if path:
            self.file_action(lambda: snapshot.save(path))

    def file_action(self, fn):
        try:
            fn()
            return True
        except (OSError, ValueError) as exc:
            messagebox.showerror("Save failed", str(exc), parent=self.win)
            return False

    def save(self):
        self.flush()
        path = filedialog.asksaveasfilename(
            parent=self.win,
            defaultextension=".dvegel",
            filetypes=[("Gel job", "*.dvegel")],
        )
        if path and self.file_action(
            lambda: self.tank.job.save(path, self.tank.tick, self.washed)
        ):
            self.note(f"Saved process and path to {path}")

    def open(self):
        path = filedialog.askopenfilename(
            parent=self.win, filetypes=[("Gel job", "*.dvegel")]
        )
        if not path:
            return
        try:
            tank, washed = Tank.restore(path)
            j = tank.job
        except (ValueError, OSError, TypeError) as exc:
            messagebox.showerror("Cannot open gel job", str(exc), parent=self.win)
            return
        self.cancel("pending")
        self.loading = True
        self.stroke = j.stroke
        self.mode.set(j.mode)
        self.shape.set(j.shape)
        for field in ("power", "radius", "recovery", "width", "stiffness"):
            getattr(self, field).set(getattr(j, field))
        self.change_mode()
        self.loading = False
        self.tank = tank
        self.jump(tank.tick / tank.end)
        if washed:
            self.wash()
        self.note(f"Loaded {path}")

    def transfer(self):
        from forge_manufacturing_ui import Works

        self.flush()
        cells = self.output().copy()
        if not cells.any():
            self.note("Nothing solid yet. Advance the timeline or increase strength.")
            return
        self.factory = Works(
            tk.Toplevel(self.win),
            self.engine,
            source=cells,
            width=self.tank.job.width,
            mask=np.full((N, N), 255, dtype=np.uint8),
            source_title="Gel part",
        )

    def export(self):
        self.flush()
        if self.playing:
            self.stop()
        parent = filedialog.askdirectory(parent=self.win)
        if not parent:
            return
        try:
            part = self.tank.part(self.engine, self.washed)
            folder = part.export(Path(parent))
            self.tank.job.save(folder / "source.dvegel", self.tank.tick, self.washed)
            player_project(folder, self.tank.job.width)
            self.note(f"Saved unloaded part at step {self.tank.tick} to {folder}")
        except (ValueError, RuntimeError, OSError, subprocess.TimeoutExpired) as exc:
            messagebox.showerror("Export failed", str(exc), parent=self.win)

    def sketch(self):
        self.stop()
        w = tk.Toplevel(self.win)
        w.title("Draw the print path")
        w.configure(bg=CARD)
        w.transient(self.win)
        w.grab_set()
        label(w, "Drag to draw. Scroll while drawing to change depth.", 11, INK).pack(
            padx=14, pady=10
        )
        cv = tk.Canvas(w, width=420, height=420, bg=BG, highlightthickness=0)
        cv.pack(padx=16)
        depth = slider(w, "Depth", 0.5, lambda: None)
        pts = []

        def add(e):
            if len(pts) >= 256:
                return
            p = [1 - max(0, min(1, e.y / 420)), depth.get(), max(0, min(1, e.x / 420))]
            if pts:
                q = pts[-1]
                cv.create_line(
                    q[2] * 420,
                    (1 - q[0]) * 420,
                    p[2] * 420,
                    (1 - p[0]) * 420,
                    width=2 + 4 * p[1],
                    fill=TEAL,
                )
            pts.append(p)

        def begin(e):
            cv.delete("all")
            pts.clear()
            add(e)

        def accept():
            try:
                job = Job(shape=SHAPES[-1], stroke=pts)
                Tank(job)
            except ValueError as exc:
                messagebox.showerror("Invalid stroke", str(exc), parent=w)
                return
            self.stroke = pts
            self.shape.set(SHAPES[-1])
            w.destroy()
            self.apply()
            self.jump(1)

        cv.bind("<Button-1>", begin)
        cv.bind("<B1-Motion>", add)
        cv.bind(
            "<MouseWheel>",
            lambda e: depth.set(max(0, min(1, depth.get() + 0.05 * np.sign(e.delta)))),
        )
        button(w, "Use stroke", accept, True).pack(pady=10)


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("--engine", required=True, type=Path)
    args = parser.parse_args()
    root = tk.Tk()
    ttk.Style().theme_use("clam")
    bench = Gel(root, args.engine)
    root.mainloop()
