"""Inverse light tools. World distances in mm, angles in degrees, optical wavelength in nm."""

import math
from dataclasses import dataclass

import numpy as np
from PIL import Image, ImageOps
from scipy import ndimage as nd
from scipy.sparse import csr_matrix

SHADOWS = (
    "Single shadow",
    "Dual shadow",
    "Rotating sculpture",
    "Voxel sculpture",
    "Hidden message",
)
MODES = (
    *SHADOWS,
    "Architectural",
    "Light pattern",
    "Corrected mask",
    "Engraved relief",
)


@dataclass
class Settings:
    mode: str = "Rotating sculpture"
    size: int = 48
    width: float = 120
    wavelength: float = 532
    na: float = 0.08
    focus: float = 800
    blur: float = 0.45
    exposure: float = 1
    threshold: float = 0.5
    feature: float = 1
    iterations: int = 32
    edge: float = 2
    tolerance: float = 0.15
    depth: float = 3
    distance: float = 800
    lamp: float = 200
    source: float = 1
    angle: float = 0
    radius: float = 0
    lights: str = "White"
    invert: bool = False
    bridges: bool = True
    hour: float = 9
    latitude: float = 40
    declination: float = 0
    azimuth: float = 225
    elevation: float = 25

    def grid(self):
        if self.mode not in MODES:
            raise ValueError("Select a design mode.")
        for field, lo, hi in [
            ("size", 16, 96 if self.mode in SHADOWS else 256),
            ("iterations", 1, 300),
            ("width", 1, 5000),
            ("wavelength", 10, 2000),
            ("na", 0.00001, 1),
            ("focus", 1, 50000),
            ("blur", 0, 100),
            ("exposure", 0.01, 20),
            ("threshold", 0.01, 0.99),
            ("feature", 0, self.width / 8),
            ("edge", 0, 20),
            ("tolerance", 0, self.width / 4),
            ("depth", 0.01, self.width),
            ("distance", 1, 50000),
            ("lamp", 1, 50000),
            ("source", 0, 1000),
            ("angle", -75, 75),
            ("radius", 0, 50000),
            ("hour", 0, 24),
            ("latitude", -90, 90),
            ("declination", -23.45, 23.45),
            ("azimuth", -360, 360),
            ("elevation", 1, 90),
        ]:
            if not lo <= getattr(self, field) <= hi:
                raise ValueError(f"{field} must be {lo:g} to {hi:g}")
        # Leave a tolerance margin on both edges of the smallest occupied cell.
        n = min(
            self.size, int(self.width / max(self.feature + 2 * self.tolerance, 1e-8))
        )
        if n < 8:
            raise ValueError("Feature and tolerance leave fewer than eight cells.")
        return n

    def sigma(self, n):
        airy = 0.22 * self.wavelength * 1e-6 / self.na
        defocus = 0.5 * self.na * (self.distance - self.focus)
        return min(
            n, math.hypot(airy, defocus, self.blur, self.tolerance) * n / self.width
        )


def sample_image(image, n, invert=False, pad=0):
    rgba = ImageOps.exif_transpose(image).convert("RGBA")
    base = Image.new("RGB", rgba.size, "white" if invert else "black")
    base.paste(rgba, mask=rgba.getchannel("A"))
    if invert:
        base = ImageOps.invert(base)
    return (
        np.asarray(
            ImageOps.pad(
                base, (n - 2 * pad,) * 2, method=Image.Resampling.LANCZOS
            ).crop((-pad, -pad, n - pad, n - pad)),
            dtype=float,
        )
        / 255
    )


def gray(a):
    return a @ np.array([0.2126, 0.7152, 0.0722]) if a.ndim == 3 else a


def sun(hour, latitude, declination):
    h, lat, d = map(math.radians, ((hour - 12) * 15, latitude, declination))
    east = -math.cos(d) * math.sin(h)
    north = math.cos(lat) * math.sin(d) - math.sin(lat) * math.cos(d) * math.cos(h)
    up = math.sin(lat) * math.sin(d) + math.cos(lat) * math.cos(d) * math.cos(h)
    if up <= 1e-6:
        raise ValueError("The sun is below the horizon at this solar time.")
    return math.degrees(math.atan2(east, north)) % 360, math.degrees(
        math.asin(min(1, up))
    )


def matrix(n, points, angles, tick=lambda _: None):
    # Coordinates are X (east), Y (up), Z (north). Orthographic screens
    # face the source. Test each candidate pixel ray against the projected
    # cube's three pairs of parallel edges, rather than dropping its centre.
    rows, cols = [], []
    for j, (az, el) in enumerate(angles):
        if not (-720 <= az <= 720 and -90 <= el <= 90):
            raise ValueError("Invalid light angles.")
        a, b = map(math.radians, (az, el))
        u = np.array([math.cos(a), 0, -math.sin(a)])
        v = np.array(
            [math.sin(a) * math.sin(b), -math.cos(b), math.cos(a) * math.sin(b)]
        )
        x = np.einsum("ij,j->i", points, u) + (n - 1) / 2
        y = np.einsum("ij,j->i", points, v) + (n - 1) / 2
        bounds = [
            (vx, -ux, 0.5 * np.abs(vx * u - ux * v).sum()) for ux, vx in zip(u, v)
        ]
        for i in range(4):
            xx = np.floor(x).astype(int) + i % 2
            yy = np.floor(y).astype(int) + i // 2
            ok = (xx >= 0) & (xx < n) & (yy >= 0) & (yy < n)
            dx, dy = xx - x, yy - y
            for p, q, h in bounds:
                if h > 1e-10:
                    ok &= np.abs(dx * p + dy * q) <= h + 1e-9
            rows.append(j * n * n + yy[ok] * n + xx[ok])
            cols.append(np.flatnonzero(ok))
        tick(0.22 * (j + 1) / len(angles))
    ii, jj = np.concatenate(rows), np.concatenate(cols)
    return csr_matrix(
        (np.ones(len(ii), np.float32), (ii, jj)),
        shape=(len(angles) * n * n, len(points)),
    )


def weight(t, edge):
    return 1 + edge * (nd.maximum_filter(t, 3) - nd.minimum_filter(t, 3))


def score(target, image, threshold):
    t = gray(target) >= threshold
    p = gray(image) >= threshold
    union = (p | t).sum()
    return {
        "iou": float((p & t).sum() / union) if union else 1.0,
        "missing": int((t & ~p).sum()),
        "extra": int((p & ~t).sum()),
        "rmse": float(np.mean((target - image) ** 2) ** 0.5),
    }


def connect(solid):
    """Join disconnected regions by short face-connected paths between Voronoi neighbours."""
    from scipy.sparse.csgraph import minimum_spanning_tree

    labels, count = nd.label(solid)
    if count < 2:
        return solid
    source = nd.distance_transform_edt(
        ~solid, return_distances=False, return_indices=True
    )
    near = labels[tuple(source)]
    edges = []
    for axis in range(solid.ndim):
        at = np.nonzero(np.diff(near, axis=axis))
        other = list(at)
        other[axis] = at[axis] + 1
        u = source[(slice(None), *at)].T
        v = source[(slice(None), *other)].T
        i = near[at]
        j = near[tuple(other)]
        edges.append(
            np.column_stack(
                [np.minimum(i, j), np.maximum(i, j), abs(u - v).sum(axis=1), u, v]
            )
        )
    edges = np.vstack(edges)
    key = edges[:, 0] * (count + 1) + edges[:, 1]
    order = np.lexsort((edges[:, 2], key))
    edges = edges[order[np.unique(key[order], return_index=True)[1]]]
    costs = csr_matrix(
        (edges[:, 2].astype(float), (edges[:, 0], edges[:, 1])),
        shape=(count + 1, count + 1),
    )
    chosen = set(zip(*minimum_spanning_tree(costs).nonzero()))
    joined = solid.copy()
    for i, j, _, *points in edges:
        if (i, j) not in chosen:
            continue
        p, q = np.array(points).reshape(2, -1)
        delta = q - p
        start = p.copy()
        for k in range(1, 1 + max(abs(delta))):
            end = start + np.rint(delta * k / max(abs(delta))).astype(int)
            for axis in np.flatnonzero(end != p):
                p[axis] = end[axis]
                joined[tuple(p)] = True
    return joined


def project(volume, angle, s):
    n = len(volume)
    coords = np.argwhere(volume)[:, [2, 0, 1]] - (n - 1) / 2
    coverage = matrix(n, coords, [angle]).getnnz(axis=1).reshape(n, n) > 0
    return np.clip(
        s.exposure
        * nd.gaussian_filter(coverage.astype(float), s.sigma(n), mode="constant"),
        0,
        1,
    )


def shadows(s, targets, angles, tick):
    n = len(targets[0])
    y, z, x = np.indices((n,) * 3, dtype=np.float32) - (n - 1) / 2
    region = (x * x + y * y + z * z) <= (n * 0.5) ** 2
    points = np.column_stack((x[region], y[region], z[region]))
    a = matrix(n, points, angles, tick)
    want = np.array(targets, np.float32)
    w = np.array([weight(t, s.edge) for t in want], np.float32)
    # Maximal silhouette intersection, then allow a controlled loss in one
    # view if it recovers more weighted pixels across the others.
    bad = a.T @ (1 - want.ravel())
    occupied = (bad == 0) & ((a.T @ want.ravel()) > 0)
    hit = a @ occupied.astype("f")
    sigma = s.sigma(n)

    def predict(count):
        return np.clip(
            s.exposure
            * nd.gaussian_filter(
                (count > 0).astype("f").reshape(want.shape),
                (0, sigma, sigma),
                mode="constant",
            ),
            0,
            1,
        )

    def loss(pred):
        return float(np.mean(w * (pred - want) ** 2))

    # Include physical supports in the objective from the first iteration.
    volume = np.zeros_like(region)
    volume[region] = occupied
    if s.bridges:
        volume = connect(volume)
        occupied = volume[region]
        hit = a @ occupied.astype("f")
        if volume[~region].any():
            extra = matrix(
                n, np.argwhere(volume & ~region)[:, [2, 0, 1]] - (n - 1) / 2, angles
            )
            hit += extra.getnnz(axis=1)
    init = predict(hit)
    best = loss(init)
    original = best
    rng = np.random.default_rng(7)
    # Score additions and removals by their marginal effect on visible rays.
    # Only accept batches that improve the actual blurred forward projections.
    for k in range(s.iterations):
        tick(0.23 + 0.74 * k / s.iterations)
        pred = predict(hit)
        residual = nd.gaussian_filter(
            (want - pred) * w, (0, sigma, sigma), mode="constant"
        ).ravel()
        benefit = a.T @ ((hit == 0) * residual)
        remove = a.T @ ((hit == 1) * residual)
        benefit[occupied] = -remove[occupied]
        if s.bridges and occupied.any():
            volume[region] = occupied
            benefit[~nd.binary_dilation(volume)[region]] = 0
        choices = np.flatnonzero(benefit > 1e-5)
        if not len(choices):
            break
        values = benefit[choices] * rng.uniform(0.8, 1.2, len(choices))
        amount = min(len(values), max(4, n * n // 6))
        top = choices[np.argpartition(values, -amount)[-amount:]]
        for candidate in (
            top,
            rng.choice(top, max(1, len(top) // 8), replace=False),
            choices[[values.argmax()]],
        ):
            change = np.zeros(len(points), "f")
            change[candidate] = 1 - 2 * occupied[candidate].astype("f")
            trial = hit + a @ change
            err = loss(predict(trial))
            if err < best:
                if s.bridges and (not occupied.any() or occupied[candidate].any()):
                    # Reject edits that split a support or create floating islands.
                    check = volume.copy()
                    proposed = occupied.copy()
                    proposed[candidate] = ~proposed[candidate]
                    check[region] = proposed
                    if nd.label(check)[1] != 1:
                        continue
                best = err
                hit = trial
                occupied[candidate] = ~occupied[candidate]
                break
    volume[region] = occupied
    return {
        "volume": volume,
        "mask": volume.any(axis=0),
        "height": np.where(volume.any(axis=0), n - volume[::-1].argmax(axis=0), 0)
        * s.width
        / n,
        "outputs": list(predict(hit)),
        "initial": original,
        "loss": best,
        "angles": angles,
    }


def receiver(s, n):
    # Source plane z=-lamp, mask z=0, nominal receiver z=distance.
    # Each receiver pixel maps back to four mask samples by perspective.
    i, j = np.indices((n, n), dtype=float)
    pitch = s.width / n
    mag = 1 + s.distance / s.lamp
    arc = (j - (n - 1) / 2) * pitch * mag
    y = (i - (n - 1) / 2) * pitch * mag
    x, z = arc, np.zeros_like(arc)
    if s.radius:
        if abs(arc).max() / s.radius >= math.pi / 2:
            raise ValueError("Increase receiver radius for this field.")
        x = s.radius * np.sin(arc / s.radius)
        z = s.radius * (np.cos(arc / s.radius) - 1)
    tilt = math.radians(s.angle)
    x, z = (
        x * math.cos(tilt) - z * math.sin(tilt),
        s.distance + x * math.sin(tilt) + z * math.cos(tilt),
    )
    if z.min() <= 0:
        raise ValueError("The wall intersects the mask. Reduce tilt or curvature.")
    ratio = s.lamp / (s.lamp + z)
    patterns = {
        "White": [(0, (1, 1, 1))],
        "RGB": [(-1, (1, 0, 0)), (0, (0, 1, 0)), (1, (0, 0, 1))],
        "Amber + blue": [(-1, (1, 0.55, 0.1)), (1, (0, 0.45, 0.9))],
    }
    for side, color in patterns[s.lights]:
        u = (x * ratio + side * s.width * 0.045 * (1 - ratio)) / pitch + (n - 1) / 2
        v = y * ratio / pitch + (n - 1) / 2
        rows, cols, values = [], [], []
        for a, b in ((0, 0), (0, 1), (1, 0), (1, 1)):
            px, py = np.floor(u).astype(int) + a, np.floor(v).astype(int) + b
            ok = (px >= 0) & (px < n) & (py >= 0) & (py < n)
            rows.append(np.flatnonzero(ok))
            cols.append(py[ok] * n + px[ok])
            values.append(((1 - abs(u - px)) * (1 - abs(v - py)))[ok])
        yield (
            csr_matrix(
                (np.concatenate(values), (np.concatenate(rows), np.concatenate(cols))),
                shape=(n * n, n * n),
            ),
            np.array(color),
        )


def stencil(s, t, tick):
    n = len(t)
    pattern = s.mode in ("Light pattern", "Architectural")
    maps = list(receiver(s, n)) if pattern else []
    pitch = s.width / n
    penumbra = (
        0.25 * s.source * s.distance / (s.lamp + s.distance) / pitch if pattern else 0
    )
    sigma = min(n, math.hypot(s.sigma(n), penumbra))

    def smooth(x):
        return nd.gaussian_filter(x, (sigma, sigma, 0), mode="constant")

    def forward(x):
        result = np.zeros_like(t)
        for a, color in maps:
            result += (a @ x.ravel()).reshape(n, n, 1) * color
        if not maps:
            result[:] = x[:, :, None]
        return s.exposure * smooth(result)

    def backward(res):
        res = smooth(res) * s.exposure
        if not maps:
            return res.sum(axis=2)
        grad = np.zeros(n * n)
        for a, color in maps:
            grad += a.T @ (res @ color).ravel()
        return grad.reshape(n, n)

    weightmap = weight(gray(t), s.edge)[:, :, None]

    def error(y):
        return float(np.mean(weightmap * (y - t) ** 2))

    openable = np.ones((n, n), bool)
    if s.mode == "Architectural":
        openable[[0, -1], :] = False
        openable[:, :: max(4, n // 5)] = False
        openable[:: max(4, n // 4), :] = False
        openable[:, -1] = False
    x = gray(t) * openable
    resist = s.mode == "Corrected mask"

    def develop(mask):
        dose = forward(mask)
        return (dose >= s.threshold).astype(float) if resist else np.clip(dose, 0, 1)

    cutoff = 0.5 if resist else s.threshold
    bestMask = x >= cutoff
    initial_solid = connect(~bestMask) if s.bridges else ~bestMask
    initial = error(develop(~initial_solid))
    best = error(develop(bestMask))
    scale = max(1e-6, float(backward(weightmap * np.ones_like(t)).max()))
    for k in range(s.iterations):
        tick(k / s.iterations)
        r = forward(x)
        if resist:
            # Smooth approximation for gradients, hard resist for acceptance.
            developed = 0.5 + 0.5 * np.tanh(6 * (r - s.threshold))
            residual = (t - developed) * 4 * developed * (1 - developed)
        else:
            residual = t - r
        x = np.clip(x + 1.5 * backward(weightmap * residual) / scale, 0, 1) * openable
        trial = x >= cutoff
        loss = error(develop(trial))
        if loss < best:
            best, bestMask = loss, trial
    solid = connect(~bestMask) if s.bridges else ~bestMask
    bestMask = ~solid
    best = error(develop(bestMask))
    if initial < best:
        best, solid, bestMask = initial, initial_solid, ~initial_solid
    layers = max(1, round(s.depth / pitch))
    volume = np.zeros((n, n, n), bool)
    volume[:layers] = solid
    return {
        "mask": bestMask,
        "volume": volume,
        "height": solid * s.depth,
        "outputs": [develop(bestMask)],
        "initial": initial,
        "loss": best,
    }


def relief(s, t, tick):
    n = len(t)
    pitch = s.width / (n - 1)
    az, el = map(math.radians, (s.azimuth, s.elevation))
    lx, lz = np.cos(el) * np.cos(az), np.cos(el) * np.sin(az)
    h = np.zeros_like(t)
    weights = weight(t, s.edge)
    sigma = s.sigma(n)

    def evaluate(h):
        x = np.diff(h, axis=1, append=h[:, -1:])
        z = np.diff(h, axis=0, append=h[-1:])
        inv = (1 + x * x + z * z) ** -0.5
        lambert = (np.sin(el) - x * lx - z * lz) * inv
        image = nd.gaussian_filter(np.maximum(lambert, 0), sigma) * s.exposure
        residual = image - t
        # Straight-through slope at shadowed facets allows them to recover.
        g = nd.gaussian_filter(weights * residual, sigma) * s.exposure
        dx = g * (-lx * inv - lambert * x * inv**2) + 0.005 * x
        dz = g * (-lz * inv - lambert * z * inv**2) + 0.005 * z
        dx[:, -1] = 0
        dz[-1] = 0
        grad = np.roll(dx, 1, 1) - dx + np.roll(dz, 1, 0) - dz
        return float(np.mean(weights * residual**2)), grad, np.clip(image, 0, 1)

    initial, grad, pred = evaluate(h)
    best, step = initial, 0.35
    for k in range(s.iterations):
        tick(k / s.iterations)
        trial = np.clip(h - step * grad, -0.5 * s.depth / pitch, 0.5 * s.depth / pitch)
        loss, g, p = evaluate(trial)
        if loss < best:
            h, best, grad, pred = trial, loss, g, p
            step = min(1, step * 1.08)
        else:
            step *= 0.5
    mm = h * pitch + s.depth * 0.5 + max(0.5, s.feature)
    layers = np.maximum(1, np.rint(mm * n / s.width))
    if layers.max() > n:
        raise ValueError("Relief is deeper than the volume. Reduce depth.")
    volume = np.arange(n)[:, None, None] < layers
    return {
        "mask": mm >= mm.min() + np.ptp(mm) * s.threshold,
        "height": mm,
        "volume": volume,
        "outputs": [pred],
        "initial": initial,
        "loss": best,
    }


def solve(s, images, angles, tick=lambda _: None):
    n = s.grid()
    count = len(images)
    if s.mode == "Single shadow" or s.mode not in SHADOWS:
        count = min(count, 1)
    elif s.mode == "Dual shadow":
        count = min(count, 2)
    if count < 1 or (s.mode in ("Dual shadow", "Rotating sculpture") and count < 2):
        raise ValueError("Import at least two pictures for this mode.")
    if count > 8:
        raise ValueError("Select at most eight views.")
    goals = [
        sample_image(im, n, s.invert, n // 10 if s.mode in SHADOWS else 0)
        for im in images[:count]
    ]
    if s.mode in SHADOWS:
        if len(angles) < count:
            raise ValueError("Specify an angle for each picture.")
        angles = list(angles[:count])
        if s.mode == "Hidden message":
            angles[0] = sun(s.hour, s.latitude, s.declination)
        goals = [(gray(t) >= s.threshold).astype(float) for t in goals]
        if not any(np.any(t) for t in goals):
            raise ValueError("Targets are blank. Check inversion and threshold.")
        result = shadows(s, goals, angles, tick)
    elif s.mode == "Engraved relief":
        goals = [gray(goals[0])]
        result = relief(s, goals[0], tick)
    else:
        if s.mode != "Light pattern":
            goals = [np.repeat(gray(goals[0])[:, :, None], 3, axis=2)]
        if s.mode == "Corrected mask":
            goals = [(goals[0] >= 0.5).astype(float)]
        result = stencil(s, goals[0], tick)
    result.update(
        targets=goals,
        scores=[score(t, p, s.threshold) for t, p in zip(goals, result["outputs"])],
        components=nd.label(result["volume"])[1],
        n=n,
    )
    tick(1)
    return result
