# Makes the small things of the workshop as GLB files: a torch, and the brass stick (dop) of the faceting machine with its wax or glue.
# small_parts.py OUT_FOLDER, then dve_cook_mesh for each. They point along +y; y = 0 touches the stone (docs/LAPIDARY.md).
import json,math,struct,sys
out=sys.argv[1]; SIDES=32
def lathe(rows): # rows of (radius, y), from the tip to the back; a repeated row makes a sharp edge
    pos=[]; nor=[]; idx=[]
    for (r0,y0),(r1,y1) in zip(rows,rows[1:]):
        if (r0,y0)==(r1,y1): continue
        l=math.hypot(r1-r0,y1-y0); nr,ny=-(y1-y0)/l,(r1-r0)/l; k=len(pos)
        for i in range(SIDES+1):
            a=2*math.pi*i/SIDES; c,s=math.cos(a),math.sin(a)
            for r,y in ((r0,y0),(r1,y1)): pos.append((r*c,y,r*s)); nor.append((nr*c,ny,nr*s))
        for i in range(SIDES): q=k+2*i; idx+=[q,q+2,q+1,q+1,q+2,q+3]
    # smooth where neighbouring bands meet at a small angle
    near={}
    for i,p in enumerate(pos): near.setdefault(tuple(round(c,6) for c in p),[]).append(i)
    soft=list(nor)
    for l in near.values():
        for i in l:
            v=[sum(nor[q][c] for q in l if sum(nor[q][d]*nor[i][d] for d in range(3))>.75) for c in range(3)]; n=math.sqrt(sum(c*c for c in v)) or 1; soft[i]=tuple(c/n for c in v)
    return pos,soft,idx
def save(name,parts):
    blob=bytearray(); views=[]; acc=[]; prims=[]; mats=[]
    def put(rows,f,t,target):
        o=len(blob); flat=[x for r in rows for x in r]; blob.extend(struct.pack('<%d%s'%(len(flat),f),*flat)); views.append({'buffer':0,'byteOffset':o,'byteLength':len(blob)-o,'target':target})
        a={'bufferView':len(views)-1,'componentType':5126 if f=='f' else 5125,'count':len(rows),'type':t}
        if t=='VEC3': a['min']=[min(r[k] for r in rows) for k in range(3)]; a['max']=[max(r[k] for r in rows) for k in range(3)]
        acc.append(a); return len(acc)-1
    for m,rows in parts:
        pos,nor,idx=lathe(rows); mats.append(m); prims.append({'attributes':{'POSITION':put(pos,'f','VEC3',34962),'NORMAL':put(nor,'f','VEC3',34962)},'indices':put([(i,) for i in idx],'I','SCALAR',34963),'material':len(mats)-1})
    g={'asset':{'version':'2.0'},'scene':0,'scenes':[{'nodes':[0]}],'nodes':[{'name':name,'mesh':0}],'meshes':[{'name':name,'primitives':prims}],'materials':mats,'accessors':acc,'bufferViews':views,'buffers':[{'byteLength':len(blob)}]}
    s=json.dumps(g,separators=(',',':')).encode(); s+=b' '*(-len(s)%4); open(out+'/'+name+'.glb','wb').write(struct.pack('<4sIIII',b'glTF',2,28+len(s)+len(blob),len(s),0x4E4F534A)+s+struct.pack('<II',len(blob),0x004E4942)+bytes(blob))
def material(name,color,metal,rough,glow=None):
    m={'name':name,'pbrMetallicRoughness':{'baseColorFactor':color+[1],'metallicFactor':metal,'roughnessFactor':rough}}
    if glow: m['emissiveFactor']=glow
    return m
mm=lambda rows:[(r*.001,y*.001) for r,y in rows]
black=material('torch aluminium',[.035,.036,.04],1,.38); steel=material('torch steel',[.60,.60,.62],1,.22); lamp=material('torch lamp',[1,.95,.85],0,.5,[1,.92,.76]); brass=material('dop brass',[.80,.58,.28],1,.30)
save('Torch',[(lamp,mm([(0,-.6),(5.2,-.6)])),(steel,mm([(5.2,-.6),(5.6,0),(7.2,0),(7.6,-.5),(7.6,-6),(7.6,-6)])),
    (black,mm([(7.6,-6),(9.6,-7),(9.6,-20),(9.0,-21),(6.8,-24)]+[p for k in range(9) for p in ((6.8,-26-6*k),(6.3,-26.6-6*k),(6.3,-29-6*k),(6.8,-29.6-6*k))]+[(6.8,-88),(6.2,-90)])),(steel,mm([(6.2,-90),(3.4,-90),(3.4,-91.5),(0,-91.5)]))])
save('Dop',[(brass,mm([(0,-3),(4.2,-2.4),(4.6,-3),(4.6,-6),(3.2,-13),(3.2,-13),(3.2,-52),(2.8,-52.5),(0,-52.5)]))])
wax=lambda c,r:material('dop',c,0,r)
save('DopWax',[(wax([.33,.030,.022],.34),mm([(0,1.0),(4.6,.9),(6.0,-.3),(6.3,-2.2),(5.5,-5),(4.6,-7.5),(3.5,-10),(3.2,-10.6)]))])
save('DopGlue',[(wax([.55,.42,.20],.12),mm([(0,3.4),(3.6,3.2),(5.0,1.6),(5.2,-1.0),(4.8,-3.0),(4.61,-4.6)]))])
