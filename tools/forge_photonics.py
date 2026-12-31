"""Angle-selective artwork, synthetic game headlights and a DVE beam test scene."""
from pathlib import Path
import base64
import json
import math
import subprocess

import numpy as np
from PIL import Image, ImageDraw, ImageOps

from forge_hologram import write_slide


def emblem(side=512):
    im = Image.new("L", (side, side))
    d = ImageDraw.Draw(im)
    def ring(r, w):
        a = round(side*(.5-r))
        d.ellipse((a, a, side-a, side-a), outline=255, width=round(side*w))
    ring(.438, .009)
    ring(.396, .022)
    for i in range(24):
        a = i*np.pi/12
        d.line([(side*(.5+r*np.cos(a)), side*(.5+r*np.sin(a))) for r in (.39, .43)],
               fill=255, width=3 if i%3 else 7)
    points = []
    for i in range(16):
        a = i*np.pi/8
        r = .345 if i%4 == 0 else (.23 if i%2 == 0 else .105)
        points.append((side*(.5+r*np.cos(a)), side*(.5+r*np.sin(a))))
    d.polygon(points, fill=255)
    d.ellipse((side*.44, side*.44, side*.56, side*.56), fill=0)
    return np.asarray(im) > 127


def artwork(path, side=512):
    with Image.open(path) as source:
        im = ImageOps.exif_transpose(source).convert("RGBA")
        bg = Image.new("RGB", im.size)
        bg.paste(im, mask=im.getchannel("A"))
        return np.asarray(ImageOps.pad(bg.convert("L"), (side, side))) >= 128


def pattern(mask, pitch=1.6, azimuth=30., tilt=20., separation=30., pixel=.1):
    """Two local blaze directions. First-order color estimate at normal illumination."""
    if not (.8 <= pitch <= 4 and -90 <= azimuth <= 90 and 0 <= tilt <= 60
            and 5 <= separation <= 80 and 0 < pixel <= pitch/4):
        raise ValueError("Check grating pitch and viewing angles")
    y, x = np.indices(mask.shape, dtype=float)
    u = np.deg2rad(separation)
    direction = np.where(mask, 1., -1.)
    ramp = ((x*np.cos(u)+direction*y*np.sin(u))*pixel/pitch) % 1
    # Project the view onto the tangent plane and compare to the m=+1 order.
    a = np.deg2rad(azimuth)
    radial = np.sin(np.deg2rad(tilt))
    vx, vy = radial*np.cos(a), radial*np.sin(a)
    wavelength = np.arange(400, 701, 2)
    bands = np.exp(-.5*((wavelength[:, None]-[615, 540, 455])/[43, 34, 28])**2)
    q = wavelength/(1000*pitch)
    def color(sign):
        d2 = (vx-q*np.cos(u))**2 + (vy-sign*q*np.sin(u))**2
        return np.clip((np.exp(-d2/(2*.014**2)) @ bands)/18, 0, 1)
    rgb = np.where(mask[:, :, None], color(1), color(-1))
    return np.uint8(np.floor(ramp*256)), rgb


def headlights(high=False, hand="Right", aim=-1., spread=13., lift=2., softness=.35,
               yaw=0., side=256, fov=60.):
    """Intensity per ray of a square pinhole projector, before distance falloff."""
    if not (hand in ("Right","Left") and -8 <= aim <= 5 and 3 <= spread <= 25
            and 0 <= lift <= 6 and .1 <= softness <= 3 and -10 <= yaw <= 10
            and 8 <= side <= 1024 and 30 <= fov <= 100):
        raise ValueError("Check beam settings")
    uv = (2*(np.arange(side)+.5)/side-1)*math.tan(math.radians(fov/2))
    x, y = np.meshgrid(np.rad2deg(np.arctan(uv))-yaw, -np.rad2deg(np.arctan(uv))-aim)
    shoulder = np.clip(x*(1 if hand=="Right" else -1)/10, 0, 1)*lift
    cutoff = .5-.5*np.tanh((y-shoulder)/softness)
    wide = np.exp(-.5*((x/spread)**2+((y+2.5)/4)**2))
    spot = np.exp(-.5*((x/(spread*.48))**2+(y/2.5)**2))
    edge = np.clip((fov/2-np.abs(x+yaw))/8, 0, 1)
    wide *= edge*edge*(3-2*edge)
    low = (.36*wide+.32*spot)*cutoff
    return np.clip(low+.74*spot if high else low, 0, 1)


def beam_slide(path, intensity, height=.75, power=2500., distance=25.):
    pose = (0, height, 0, 0, 0, -1, 0, 1, 0, 60, power, distance*1.5)
    write_slide(path, intensity[:, :, None]*[.88,.94,1.], pose, len(intensity))


def range_project(folder, player, distance=25.):
    """Build a reusable DVE project from an original glTF using DVE's mesh cooker."""
    if not 5 <= distance <= 60:
        raise ValueError("Set wall distance to 5–60 m")
    folder = Path(folder)
    folder.mkdir(exist_ok=True, parents=True)
    palette = dict(road=[.08,.095,.12], panel=[.55,.58,.62],
                   stripe=[.98,.98,.86], marker=[.13,.15,.19])
    groups = {k:[] for k in palette}
    def quad(a, b, c, d, material):
        groups[material].extend([a,b,c,a,c,d])

    def paving(left, right, near, far, height, material):
        quad((left,height,-near), (right,height,-near), (right,height,-far),
             (left,height,-far), material)

    def wall(left, right, bottom, top, depth, material):
        quad((left,bottom,-depth), (right,bottom,-depth), (right,top,-depth),
             (left,top,-depth), material)

    paving(-55,55,-3,distance,0,"road")
    wall(-55,55,0,24,distance,"panel")
    for sign in (-1,1):
        x = 3.5*sign
        paving(x-.06,x+.06,0,distance,.0007,"stripe")
        for z in range(5, int(distance), 5):
            wall(x-.075,x+.075,0,.95,z,"marker")
            wall(x-.075,x+.075,.7,.8,z-.01,"stripe")
    for z in range(2, int(distance)-1, 4):
        paving(-.06,.06,z,z+1,.0007,"stripe")
    for y in (.75,1.75,2.75,3.75):
        wall(-45,45,y-.012,y+.012,distance-.01,"marker")
    for x in range(-36,37,2):
        wall(x-.012,x+.012,0,5,distance-.015,"marker")
    # glTF preserves linear material colors through DVE's cooker.
    raw = bytearray()
    materials, views, accessors, primitives = [], [], [], []
    for i, (name, vertices) in enumerate(groups.items()):
        mesh = np.array(vertices, dtype="<f4")
        views.append(dict(buffer=0, byteOffset=len(raw), byteLength=mesh.nbytes))
        raw.extend(mesh.tobytes())
        accessors.append(dict(bufferView=i, componentType=5126, count=len(mesh), type="VEC3",
                              min=mesh.min(axis=0).tolist(), max=mesh.max(axis=0).tolist()))
        materials.append(dict(name=name, pbrMetallicRoughness=dict(
            baseColorFactor=palette[name]+[1.], metallicFactor=0, roughnessFactor=.9)))
        primitives.append(dict(attributes=dict(POSITION=i), material=i))
    uri = "data:application/octet-stream;base64,"+base64.b64encode(raw).decode("ascii")
    gltf = dict(asset=dict(version="2.0"), scene=0, scenes=[dict(nodes=[0])], nodes=[dict(mesh=0)],
                meshes=[dict(primitives=primitives)], materials=materials, accessors=accessors,
                bufferViews=views, buffers=[dict(byteLength=len(raw), uri=uri)])
    (folder/"range.gltf").write_text(json.dumps(gltf),encoding="ascii")
    cooker = player.with_name("dve_cook_mesh"+player.suffix)
    run = subprocess.run([str(cooker), "range.gltf", "--output", "range.dmesh", "--object-id", "621"],
                         cwd=folder, capture_output=True, text=True, timeout=30,
                         creationflags=getattr(subprocess, "CREATE_NO_WINDOW", 0))
    if run.returncode:
        raise RuntimeError(run.stderr or run.stdout)
    obj = dict(index=0,id=621,name="Range",nodePath="/Range",file="range.dmesh",parent=None,
               extensions=dict(version=1,geometry="polygon"),anchored=True,structural=False,
               generateCollision=False,worldMatrix=np.eye(4).ravel().tolist())
    scene = dict(format="DVOXSCENE",version=1,name="Beam range",objects=[obj])
    (folder/"range.dvoxscene.json").write_text(json.dumps(scene), encoding="ascii")
    (folder/"game.dvegame").write_text("DVE_GAME 1\nname=Forge beam range\nversion=1.0.0\n"
        "entryScene=range.dvoxscene.json\nstartupScript=range.lua\ncamera=0,1.45,0 -> 0,1,-12\n",
        encoding="ascii")
    (folder/"range.lua").write_text("function update(dt) end\n", encoding="ascii")


def range_args(player, folder, high):
    return [str(player),"--project",str(folder),"--renderer","vulkan","--quality","fast",
            "--ao","off","--light","starlight","--render-size","960x540","--free-camera",
            "--projector",str(folder/("high.dveproj" if high else "low.dveproj")),
            "--save-dir",str(folder/"save")]


def film_project(folder, player, table):
    """A polished sphere and diffuse pedestal lit by DVE's environment."""
    import forge_coatings
    forge_coatings.save_table(folder/"surface.dvefilm",table)
    n = 80
    phi, theta = np.meshgrid(np.arange(2*n)*np.pi/n,np.arange(n+1)*np.pi/n)
    points = np.stack([np.sin(theta)*np.cos(phi),np.cos(theta),
                       np.sin(theta)*np.sin(phi)],-1).reshape(-1,3)
    faces = []
    for row in range(n):
        for col in range(n*2):
            a = row*2*n+col
            b = row*2*n+(col+1)%(n*2)
            if row:
                faces.extend([a,b,a+2*n])
            if row<n-1:
                faces.extend([a+2*n,b,b+2*n])
    # A flat, uncoated second material provides a fixed color reference.
    offset = len(points)
    positions = np.vstack((points,[[-7,-1,-7],[-7,-1,7],[7,-1,7],[7,-1,-7]]))
    normals = np.vstack((points,np.tile([0,1,0],(4,1))))
    indices = faces+[offset+i for i in [0,1,2,0,2,3]]
    raw = bytearray()
    views,accessors = [],[]
    for i, array in enumerate([positions,normals,indices[:len(faces)],indices[len(faces):]]):
        data = np.array(array,dtype="<f4" if i<2 else "<u4")
        views.append(dict(buffer=0,byteOffset=len(raw),byteLength=data.nbytes))
        raw.extend(data.tobytes())
        acc = dict(bufferView=i,componentType=5126 if i<2 else 5125,
                   count=len(data),type="VEC3" if i<2 else "SCALAR")
        if i==0:
            acc.update(min=data.min(0).tolist(),max=data.max(0).tolist())
        accessors.append(acc)
    uri = "data:application/octet-stream;base64,"+base64.b64encode(raw).decode("ascii")
    materials = [dict(pbrMetallicRoughness=dict(baseColorFactor=color,metallicFactor=0,roughnessFactor=r))
                 for color,r in [([.018,.018,.022,1],.21),([.12,.14,.17,1],.78)]]
    primitives = [dict(attributes=dict(POSITION=0,NORMAL=1),material=i,indices=i+2) for i in range(2)]
    gltf = dict(asset=dict(version="2.0"),scene=0,scenes=[dict(nodes=[0])],nodes=[dict(mesh=0)],
                meshes=[dict(primitives=primitives)],materials=materials,accessors=accessors,
                bufferViews=views,buffers=[dict(byteLength=len(raw),uri=uri)])
    (folder/"film.gltf").write_text(json.dumps(gltf),encoding="ascii")
    cooker = player.with_name("dve_cook_mesh"+player.suffix)
    run = subprocess.run([str(cooker),"film.gltf","--output","film.dmesh","--object-id","622"],
                         cwd=folder,capture_output=True,text=True,timeout=30,
                         creationflags=getattr(subprocess,"CREATE_NO_WINDOW",0))
    if run.returncode:
        raise RuntimeError(run.stderr or run.stdout)
    obj = dict(index=0,id=622,name="Film",nodePath="/Film",file="film.dmesh",parent=None,
               extensions=dict(version=1,geometry="polygon"),anchored=True,structural=False,
               generateCollision=False,worldMatrix=np.eye(4).ravel().tolist())
    scene = dict(format="DVOXSCENE",version=1,name="Film study",objects=[obj])
    (folder/"film.dvoxscene.json").write_text(json.dumps(scene),encoding="ascii")
    (folder/"game.dvegame").write_text("DVE_GAME 1\nname=Structural color\nversion=1.0.0\n"
        "entryScene=film.dvoxscene.json\nstartupScript=film.lua\ncamera=0,0.45,2.55 -> 0,0,0\n",encoding="ascii")
    (folder/"film.lua").write_text("function update(dt) end\n",encoding="ascii")
    return [str(player),"--project",str(folder),"--renderer","vulkan","--quality","fast",
            "--film-lut",str(folder/"surface.dvefilm"),"--film-material","0",
            "--free-camera","--render-size","960x540","--save-dir",str(folder/"save")]
