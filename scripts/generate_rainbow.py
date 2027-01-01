"""Rebuild the original Rainbow Run circuit meshes with the DVE glTF cooker."""
import base64
import json
import struct
import subprocess
import sys
import tempfile
from math import cos, sin, pi
from pathlib import Path

# Linear albedos for seven lanes, porcelain, navy, turbine glass and brass.
PALETTE = [
    (1, .038, .12), (1, .28, .02), (1, .83, .08), (.04, .88, .4),
    (.01, .55, 1), (.18, .08, .85), (.83, .06, .78),
    (.9, .94, 1), (.018, .03, .095), (.025, .85, .98), (1, .55, .08),
]
SEGMENTS = 48
RADIUS = 62


class Mesh:
    def __init__(self):
        self.faces = {}

    def quad(self, color, a, b, c, d):
        self.faces.setdefault(color, []).extend([a, b, c, a, c, d])

    def bridge(self, color, front, back):
        for i in range(len(front)):
            self.quad(color, front[i-1], front[i], back[i], back[i-1])

    def box(self, color, x, y, z, w, h, depth, tip=0):
        def face(side):
            return [(x + a*w/2 + side*tip, y + b*h/2, z + side*depth/2)
                    for a, b in [(1, 1), (-1, 1), (-1, -1), (1, -1)]]
        a, b = face(-1), face(1)
        self.bridge(color, a, b)
        self.quad(color, *a[::-1])
        self.quad(color, *b)

    def ring(self, x, y, z, radius, tube, color, segments=48):
        def loop(i):
            a = i * 2*pi / segments
            return [(x + (radius+tube*cos(t))*cos(a), y + (radius+tube*cos(t))*sin(a), z+tube*sin(t))
                    for t in [j*pi/4 for j in range(8)]]
        for i in range(segments):
            self.bridge(7 if i % 12 == 0 else color, loop(i+1), loop(i))

    def cook(self, cooker, target):
        buf = bytearray()
        views, accessors, materials, primitives = [], [], [], []
        for color, points in self.faces.items():
            view = len(views)
            views.append(dict(buffer=0, byteOffset=len(buf), byteLength=len(points)*12))
            for p in points:
                buf.extend(struct.pack('<fff', *p))
            accessors.append(dict(bufferView=view, componentType=5126, count=len(points),
                                  type='VEC3', min=list(map(min, zip(*points))),
                                  max=list(map(max, zip(*points)))))
            pbr = dict(baseColorFactor=[*PALETTE[color], 1], roughnessFactor=.23 if color>=8 else .5,
                       metallicFactor=.55 if color>=8 else .04)
            materials.append(dict(name=f'paint{color}', pbrMetallicRoughness=pbr))
            primitives.append(dict(attributes={'POSITION': view}, material=view, mode=4))
        uri = 'data:application/octet-stream;base64,' + base64.b64encode(buf).decode()
        doc = dict(asset={'version': '2.0'}, scene=0, scenes=[{'nodes':[0]}], nodes=[{'mesh':0}],
                   buffers=[dict(uri=uri, byteLength=len(buf))], bufferViews=views, accessors=accessors,
                   meshes=[dict(primitives=primitives)], materials=materials)
        with tempfile.TemporaryDirectory() as tmp:
            src = Path(tmp) / (target.stem + '.gltf')
            src.write_text(json.dumps(doc), encoding='utf-8')
            subprocess.run([cooker, src, '--output', target], check=True)


def build(cooker, folder):
    folder.mkdir(parents=True, exist_ok=True)
    road = Mesh()
    for i in range(7):
        # Circular lane sections meet at the same radial seam.
        def point(k, n):
            a = (n/12 - .5) * 2*pi / SEGMENTS
            r = RADIUS + (3.5-k)*1.28
            return RADIUS-r*cos(a), 0, -r*sin(a)
        for j in range(12):
            road.quad(i, point(i, j), point(i+1, j), point(i+1, j+1), point(i, j+1))
    road.box(8, 0, -.34, 0, 8.85, .62, 8.0)
    for sign in [-1, 1]:
        road.box(7, 4.53*sign, 0, 0, .14, .19, 8.1)
        road.box(8, 4.53*sign, .23, 0, .09, .28, 7.6)
        road.box(9, 4.53*sign, .42, 0, .16, .09, 7.6)
    road.cook(cooker, folder/'lane.dmesh')

    gate = Mesh()
    gate.ring(0, 2.3, 0, 4.35, .18, 9)
    gate.ring(0, 2.3, -.34, 4.59, .08, 10)
    for sign in [-1, 1]:
        gate.box(8, 4.5*sign, .84, 0, .66, 2.5, 1)
        gate.box(10, 4.5*sign, 1.65, 0, .74, .28, 1.12)
    gate.cook(cooker, folder/'gate.dmesh')

    tower = Mesh()
    tower.box(8, 0, -7, 0, 4, 32, 4)
    for n in range(9):
        tower.box(9 if n%3==0 else 7, 0, 8-n*2.2, 0, 4.3, .18, 4.3)
    tower.box(7, 0, 10, 0, 1.8, 2, 1.8)
    tower.box(10, 0, 12, 0, .23, 3, .23)
    tower.cook(cooker, folder/'tower.dmesh')

    jet = Mesh()
    jet.box(8, 0, 0, 0, .74, .38, 2.1)
    jet.box(9, 0, .23, -.31, .53, .31, .93)
    jet.box(7, 0, 0, -1.25, .48, .28, .62)
    for sign in [-1, 1]:
        jet.box(7, sign*.81, .06, .25, 1.32, .13, .73, .32*sign)
        jet.box(0, sign*1.44, .1, .58, .17, .18, .64)
        jet.box(7, sign*.43, 0, .54, .33, .5, 1.3)
        jet.box(8, sign*.43, .35, .93, .1, .46, .41)
        jet.ring(sign*.43, 0, 1.23, .16, .063, 9, 24)
        jet.box(4, sign*.43, 0, 1.2, .25, .25, .09)
    jet.cook(cooker, folder/'glider.dmesh')


if __name__ == '__main__':
    build(sys.argv[1], Path(sys.argv[2]))
