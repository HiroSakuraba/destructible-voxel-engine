"""CPU orthographic gel viewer. Depth-tested splats keep the Tk bench GPU-independent."""

from itertools import product

import numpy as np
from forge_gel import CORE, MODES, VIEWS, N
from PIL import Image, ImageDraw
from scipy import ndimage as nd

WIDTH, HEIGHT = 684, 496
SCALE = 5.05
CENTER = np.array([WIDTH / 2, HEIGHT / 2 + 10, 0])
CORNERS = np.array(list(product((0, N - 1), repeat=3)))
COLD, HOT = np.array([38, 82, 159]), np.array([255, 109, 39])


class Camera:
    def __init__(self, yaw=32, pitch=19):
        a, b = np.deg2rad([yaw, pitch])
        s, c = np.sin(a), np.cos(a)
        v, w = np.sin(b), np.cos(b)
        self.basis = np.array([[0, -s, c], [-w, v * c, v * s], [v, w * c, w * s]], "f")

    def project(self, p):
        return ((np.asarray(p) - (N - 1) / 2) @ self.basis.T) * SCALE + CENTER

    def pick(self, points, xy):
        uvz = self.project(points)
        distance = np.sum((uvz[:, :2] - xy) ** 2, axis=1)
        idx = np.argmin(distance - 0.04 * uvz[:, 2])
        return idx if distance[idx] < 22**2 else None

    def delta(self, dx, dy):
        return (dx * self.basis[0] + dy * self.basis[1]) / SCALE


def solids(image, uvz, colors):
    if not len(uvz):
        return
    # Pack a stable tie breaker into the low bits so depth dilation carries material too.
    height, width = image.shape[:2]
    q = np.rint(uvz[:, :2]).astype(int)
    inside = (q[:, 0] >= 0) & (q[:, 1] >= 0) & (q[:, 0] < width) & (q[:, 1] < height)
    n = len(q) + 1
    levels = np.rint((uvz[:, 2] + 400) * 4).astype(np.int64)
    buffer = np.zeros((height, width), np.int64)
    x, y = q[inside].T
    if len(x) == 0:
        return
    x0, y0 = max(0, x.min() - 6), max(0, y.min() - 6)
    rect = np.s_[y0 : y.max() + 7, x0 : x.max() + 7]
    image = image[rect]
    buffer = buffer[rect]
    x, y = x - x0, y - y0
    np.maximum.at(buffer, (y, x), (levels * n + np.arange(1, n))[inside])
    z = nd.maximum_filter(buffer, size=7)
    mask = z > 0
    depth = (z // n).astype("f") * 0.25
    # Neighbor slopes give a softly lit skin. Limit sharp discontinuities at silhouettes.
    blurred = nd.gaussian_filter(depth, 1.65)
    dy, dx = np.gradient(blurred)
    dx, dy = dx[mask], dy[mask]
    norm = np.sqrt(1 + dx * dx + dy * dy)
    dot = np.clip((0.48 * dx + 0.63 * dy + 0.61) / norm, 0, 1)
    spec = np.clip((0.27 * dx + 0.35 * dy + 0.89) / norm, 0, 1) ** 16
    rgb = colors[z[mask] % n - 1]
    light = 0.52 + 0.52 * dot + 0.10 * (1 - 1 / norm)
    image[mask] = np.clip(rgb * light[:, None] + spec[:, None] * 66, 0, 255)


def frame(tank, cam, view=VIEWS[0], axis=1, cut=100, wash=False, flex=None, bath=True):
    background = np.empty((HEIGHT, WIDTH, 3), np.uint8)
    background[:] = np.linspace([12, 23, 36], [19, 41, 58], HEIGHT)[:, None, :]
    picture = Image.fromarray(background)
    draw = ImageDraw.Draw(picture, "RGBA")

    def pt(p):
        return tuple(cam.project(p)[:2])

    def line(p, q, color, size=1):
        draw.line((pt(p), pt(q)), fill=color, width=size)

    for p in CORNERS:
        for i in range(3):
            if p[i] == 0:
                q = p.copy()
                q[i] = N - 1
                line(p, q, (110, 194, 226, 106))
    for k in range(0, N, 7):
        line([0, k, 0], [0, k, N - 1], (114, 200, 233, 47))
        line([0, 0, k], [0, N - 1, k], (114, 200, 233, 47))
    limit = (N - 1) * cut / 100
    if cut < 100:
        face = CORNERS[CORNERS[:, axis] == 0].astype(float)[[0, 1, 3, 2]]
        face[:, axis] = limit
        draw.polygon(
            [pt(p) for p in face], fill=(78, 196, 216, 27), outline=(96, 215, 225, 145)
        )
    if bath and flex is None:
        for p in (CORNERS[[0, 1, 3, 2]], CORNERS[[4, 5, 7, 6]]):
            draw.polygon([pt(v) for v in p], (94, 202, 239, 12))
        keep = tank.bath[:, axis] <= limit
        xy = cam.project(tank.bath[keep])[:, :2].astype(int)
        speed = np.linalg.norm((tank.bath - tank.seeds)[keep], axis=1)
        draw.point([tuple(p) for p in xy], fill=(91, 187, 229, 115))
        for x, y in xy[speed > 0.16]:
            draw.ellipse((x - 2, y - 2, x + 2, y + 2), fill=(252, 181, 91, 235))
    if flex is None and tank.tick < tank.count:
        trace = [pt(p) for p in tank.path[tank.tick :: 3]]
        if len(trace) > 1:
            draw.line(trace, fill=(173, 206, 233, 65), width=1)
    image = np.asarray(picture).copy()
    cells = tank.volume(wash) if flex is None else flex.grid
    if flex is not None:
        keep = flex.pos[:, axis] <= limit
        pos = flex.pos[keep]
        ids = tuple(flex.rest[keep].astype(int).T)
    else:
        show = cells != 0
        if view == VIEWS[1]:
            show |= tank.heat > 0.14
        if view == VIEWS[2] and not wash:
            show |= tank.dose > 0.16
        show &= (
            np.arange(N).reshape(tuple(N if i == axis else 1 for i in range(3)))
            <= limit
        )
        pos = np.argwhere(show)
        ids = tuple(pos.T)
    colors = np.tile([61, 201, 185], (len(pos), 1))
    colors[cells[ids] == CORE] = [255, 108, 166]
    if view in (VIEWS[1], VIEWS[2], VIEWS[4]):
        if view == VIEWS[1]:
            value = tank.heat[ids] / 2
        elif view == VIEWS[2]:
            value = np.minimum(tank.dose[ids], 1)
        else:
            value = flex.strain[keep] * 3 if flex is not None else np.zeros(len(pos))
        v = np.clip(value[:, None], 0, 1)
        colors = COLD * (1 - v) + HOT * v + np.sin(v * np.pi) * [65, 90, 0]
    if view == VIEWS[3]:
        colors = colors * 0.32
    if flex is not None:
        colors[flex.pinned[keep]] = [242, 195, 113]
    solids(image, cam.project(pos), colors)
    picture = Image.fromarray(image)
    draw = ImageDraw.Draw(picture, "RGBA")
    if flex is None and tank.tick < tank.count:
        tip = tank.path[max(0, tank.tick - 1)]
        start = tip.copy()
        start[0] = N + 6
        x, y = pt(tip)
        if tank.job.mode in (MODES[0], MODES[4]):
            line(start, tip, (74, 94, 119), 10)
            line(start, tip, (183, 218, 240), 5)
            line(start, start - [8, 0, 0], (111, 159, 192), 18)
        else:
            color = (255, 149, 74) if tank.job.mode == MODES[1] else (174, 144, 255)
            line(start, tip, (*color, 85), 9)
            line(start, tip, (*color, 235), 3)
            if tank.job.mode == MODES[3]:
                line(start + [0, 0, 8], tip, (195, 155, 252, 138), 1)
                line(start - [0, 0, 8], tip, (195, 155, 252, 138), 1)
        draw.ellipse((x - 6, y - 6, x + 6, y + 6), outline="white", width=2)
    return picture
