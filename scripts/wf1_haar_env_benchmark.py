#!/usr/bin/env python3
"""WF-1 reference implementation and variance benchmark for Haar wavelet env sampling.

Compares Uniform, ExactAlias, Haar-64, Haar-256, and Haar-1024 on a synthetic
sunspot + cathedral window HDR cubemap using exact solid-angle Jacobians.
"""

from __future__ import annotations

import argparse
import math
import random
from dataclasses import dataclass
from typing import List, Tuple

FOUR_PI = 4.0 * math.pi
INV_SQRT2 = 1.0 / math.sqrt(2.0)


def spherical_area_element(u: float, v: float) -> float:
    return math.atan2(u * v, math.sqrt(u * u + v * v + 1.0))


def cube_texel_solid_angle(res: int, x: int, y: int) -> float:
    inv_n = 2.0 / res
    u0 = -1.0 + x * inv_n
    u1 = -1.0 + (x + 1) * inv_n
    v0 = -1.0 + y * inv_n
    v1 = -1.0 + (y + 1) * inv_n
    return (
        spherical_area_element(u1, v1)
        - spherical_area_element(u0, v1)
        - spherical_area_element(u1, v0)
        + spherical_area_element(u0, v0)
    )


def normalize3(x: float, y: float, z: float) -> Tuple[float, float, float]:
    length = math.sqrt(x * x + y * y + z * z)
    if length <= 0.0:
        return (1.0, 0.0, 0.0)
    inv = 1.0 / length
    return (x * inv, y * inv, z * inv)


def cube_face_uv_to_dir(face: int, u: float, v: float) -> Tuple[float, float, float]:
    if face == 0:
        return normalize3(1.0, v, -u)
    if face == 1:
        return normalize3(-1.0, v, u)
    if face == 2:
        return normalize3(u, 1.0, -v)
    if face == 3:
        return normalize3(u, -1.0, v)
    if face == 4:
        return normalize3(u, v, 1.0)
    return normalize3(-u, v, -1.0)


def haar_1d_forward(data: List[float]) -> List[float]:
    n = len(data)
    arr = list(data)
    length = n
    while length > 1:
        half = length // 2
        tmp = [0.0] * length
        for i in range(half):
            a, b = arr[2 * i], arr[2 * i + 1]
            tmp[i] = (a + b) * INV_SQRT2
            tmp[half + i] = (a - b) * INV_SQRT2
        arr[:length] = tmp
        length = half
    return arr


def haar_1d_inverse(coeffs: List[float]) -> List[float]:
    n = len(coeffs)
    arr = list(coeffs)
    length = 2
    while length <= n:
        half = length // 2
        tmp = [0.0] * length
        for i in range(half):
            avg, diff = arr[i], arr[half + i]
            tmp[2 * i] = (avg + diff) * INV_SQRT2
            tmp[2 * i + 1] = (avg - diff) * INV_SQRT2
        arr[:length] = tmp
        length *= 2
    return arr


def haar_2d_forward(grid: List[float], width: int, height: int) -> List[float]:
    data = list(grid)
    for y in range(height):
        row = haar_1d_forward(data[y * width : (y + 1) * width])
        data[y * width : (y + 1) * width] = row
    for x in range(width):
        col = haar_1d_forward([data[y * width + x] for y in range(height)])
        for y in range(height):
            data[y * width + x] = col[y]
    return data


def haar_2d_inverse(coeffs: List[float], width: int, height: int) -> List[float]:
    data = list(coeffs)
    for x in range(width):
        col = haar_1d_inverse([data[y * width + x] for y in range(height)])
        for y in range(height):
            data[y * width + x] = col[y]
    for y in range(height):
        row = haar_1d_inverse(data[y * width : (y + 1) * width])
        data[y * width : (y + 1) * width] = row
    return data


@dataclass
class AliasTable:
    prob: List[float]
    alias: List[int]

    @classmethod
    def from_weights(cls, weights: List[float]) -> "AliasTable":
        n = len(weights)
        total = sum(weights)
        if total <= 0.0:
            probs = [1.0 / n] * n
        else:
            probs = [w / total for w in weights]
        scaled = [p * n for p in probs]
        small = [i for i, s in enumerate(scaled) if s < 1.0]
        large = [i for i, s in enumerate(scaled) if s >= 1.0]
        prob = [1.0] * n
        alias = list(range(n))

        while small and large:
            s = small.pop()
            l = large.pop()
            prob[s] = scaled[s]
            alias[s] = l
            scaled[l] = (scaled[l] + scaled[s]) - 1.0
            if scaled[l] < 1.0:
                small.append(l)
            else:
                large.append(l)
        return cls(prob=prob, alias=alias)

    def sample(self, u_cell: float) -> int:
        n = len(self.prob)
        scaled = min(u_cell, 0.999999999999) * n
        idx = min(int(scaled), n - 1)
        frac = scaled - idx
        return idx if frac < self.prob[idx] else self.alias[idx]


def build_sunspot_cathedral_cubemap(res: int = 32) -> List[List[float]]:
    faces = [[0.05] * (res * res) for _ in range(6)]
    # Sunspot on PosY (face 2)
    for y in range(res // 2 - 1, res // 2 + 1):
        for x in range(res // 2 - 1, res // 2 + 1):
            faces[2][y * res + x] = 4500.0
    # Cathedral window on PosZ (face 4)
    for y in range(res // 2, (res * 7) // 8):
        for x in range((res * 3) // 8, (res * 5) // 8):
            faces[4][y * res + x] = 160.0
    return faces


class RefEnvSampler:
    def __init__(
        self,
        faces: List[List[float]],
        res: int,
        mode: str,
        keep_coeffs: int = 256,
        exploration_prob: float = 0.02,
    ) -> None:
        self.faces = faces
        self.res = res
        face_texels = res * res
        solid_angles = [
            cube_texel_solid_angle(res, x, y)
            for _ in range(6)
            for y in range(res)
            for x in range(res)
        ]
        prior = [w / FOUR_PI for w in solid_angles]

        if mode == "Uniform":
            probs = prior
        elif mode == "ExactAlias":
            weights = [
                max(0.0, faces[f][i]) * solid_angles[f * face_texels + i]
                for f in range(6)
                for i in range(face_texels)
            ]
            total_w = sum(weights)
            probs = [
                (1.0 - exploration_prob) * (w / total_w) + exploration_prob * p
                for w, p in zip(weights, prior)
            ]
        elif mode == "Haar":
            pos_mass: List[float] = []
            for f in range(6):
                signal = [
                    max(0.0, faces[f][i]) * solid_angles[f * face_texels + i]
                    for i in range(face_texels)
                ]
                coeffs = haar_2d_forward(signal, res, res)
                if keep_coeffs < face_texels:
                    top_idx = sorted(
                        range(face_texels), key=lambda k: abs(coeffs[k]), reverse=True
                    )[:keep_coeffs]
                    filtered = [0.0] * face_texels
                    for k in top_idx:
                        filtered[k] = coeffs[k]
                    coeffs = filtered
                recon = haar_2d_inverse(coeffs, res, res)
                pos_mass.extend(max(0.0, v) for v in recon)
            total_m = sum(pos_mass)
            if total_m <= 0.0:
                probs = prior
            else:
                probs = [
                    (1.0 - exploration_prob) * (m / total_m) + exploration_prob * p
                    for m, p in zip(pos_mass, prior)
                ]
        else:
            raise ValueError(f"Unknown mode: {mode}")

        norm = sum(probs)
        self.probs = [p / norm for p in probs]
        self.alias = AliasTable.from_weights(self.probs)

    def sample(self, rng: random.Random) -> Tuple[Tuple[float, float, float], float, float]:
        chosen = self.alias.sample(rng.random())
        face_texels = self.res * self.res
        face = chosen // face_texels
        rem = chosen % face_texels
        y = rem // self.res
        x = rem % self.res

        inv_n = 2.0 / self.res
        u = -1.0 + (x + rng.random()) * inv_n
        v = -1.0 + (y + rng.random()) * inv_n
        direction = cube_face_uv_to_dir(face, u, v)
        du_dv = inv_n * inv_n
        r2 = 1.0 + u * u + v * v
        pdf_omega = (self.probs[chosen] / du_dv) * (r2 * math.sqrt(r2))
        radiance = self.faces[face][y * self.res + x]
        return direction, radiance, pdf_omega


def run_benchmark(samples: int, res: int, seed: int) -> None:
    faces = build_sunspot_cathedral_cubemap(res)
    inv_sqrt2 = 1.0 / math.sqrt(2.0)
    normal = (0.0, inv_sqrt2, inv_sqrt2)

    configs = [
        ("Uniform", "Uniform", 0),
        ("ExactAlias", "ExactAlias", 0),
        ("Haar-64", "Haar", 64),
        ("Haar-256", "Haar", 256),
        ("Haar-1024", "Haar", 1024),
    ]

    uniform_var = None
    print(f"WF-1 Environment Benchmark (res={res}x{res}/face, samples={samples})")
    print(f"{'Method':<12} {'Mean':>12} {'Variance':>14} {'Reduction':>12}")
    print("-" * 54)

    for idx, (label, mode, keep_k) in enumerate(configs):
        sampler = RefEnvSampler(faces, res, mode, keep_coeffs=keep_k)
        rng = random.Random(seed + idx)
        mean = 0.0
        m2 = 0.0
        for i in range(samples):
            direction, rad, pdf = sampler.sample(rng)
            cos_theta = max(
                0.0,
                direction[0] * normal[0]
                + direction[1] * normal[1]
                + direction[2] * normal[2],
            )
            val = (rad * cos_theta) / pdf
            delta = val - mean
            mean += delta / (i + 1)
            m2 += delta * (val - mean)
        var = m2 / (samples - 1)
        if uniform_var is None:
            uniform_var = var
        reduction = uniform_var / var if var > 0.0 else float("inf")
        print(f"{label:<12} {mean:>12.4f} {var:>14.2f} {reduction:>11.2f}x")


def main() -> None:
    parser = argparse.ArgumentParser(description="WF-1 Haar wavelet env sampler benchmark")
    parser.add_argument("--samples", type=int, default=20000)
    parser.add_argument("--res", type=int, default=32)
    parser.add_argument("--seed", type=int, default=2026)
    args = parser.parse_args()
    run_benchmark(args.samples, args.res, args.seed)


if __name__ == "__main__":
    main()
