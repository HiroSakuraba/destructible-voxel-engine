# Cooks the rigged lapidary machines for the workshop: cook_machines.py GAME_FOLDER BUILD_FOLDER [assets/lapidary]
# GAME_FOLDER holds the .glb files and controls.json, BUILD_FOLDER dve_cook_rig and dve_cook_mesh. The files there are only read.
import json,os,struct,subprocess,sys,tempfile
src,tools=sys.argv[1:3]; out=sys.argv[3] if len(sys.argv)>3 else 'assets/lapidary'
def load(p):
    d=open(p,'rb').read(); n=struct.unpack('<I',d[12:16])[0]; return json.loads(d[20:20+n]),bytearray(d[28+n:])
def save(p,j,b):
    while len(b)%4: b.append(0)
    j['buffers'][0]['byteLength']=len(b); s=json.dumps(j,separators=(',',':')).encode(); s+=b' '*(-len(s)%4)
    open(p,'wb').write(struct.pack('<4sIIII',b'glTF',2,28+len(s)+len(b),len(s),0x4E4F534A)+s+struct.pack('<II',len(b),0x004E4942)+bytes(b))
def at(j,i):
    a=j['accessors'][i]; v=j['bufferViews'][a['bufferView']]; size={5121:1,5123:2,5125:4,5126:4}[a['componentType']]*{'SCALAR':1,'VEC2':2,'VEC3':3,'VEC4':4,'MAT4':16}[a['type']]
    return a,v.get('byteOffset',0)+a.get('byteOffset',0),v.get('byteStride',size)
# On a real machine the whole mast slides towards the lap. The model has no bone for that, so it gets one between Root and
# Height: pieces of the root that lie wholly within the foot and post of the mast follow it
def add_mast(j,b):
    N=j['nodes']; s=j['skins'][0]; bone={N[q]['name']:k for k,q in enumerate(s['joints'])}
    if 'Mast' in bone: return
    root,height=s['joints'][bone['Root']],s['joints'][bone['Height']]; N.append({'name':'Mast','children':[height]}); N[root]['children'].remove(height); N[root]['children'].append(len(N)-1)
    mast=len(s['joints']); s['joints'].append(len(N)-1)
    a,o,st=at(j,s['inverseBindMatrices']); rows=[bytes(b[o+k*st:o+k*st+64]) for k in range(a['count'])]; rows.append(rows[bone['Root']])
    while len(b)%4: b.append(0)
    j['bufferViews'].append({'buffer':0,'byteOffset':len(b),'byteLength':64*len(rows)}); j['accessors'].append({'bufferView':len(j['bufferViews'])-1,'componentType':5126,'count':len(rows),'type':'MAT4'}); s['inverseBindMatrices']=len(j['accessors'])-1; b.extend(b''.join(rows))
    moved=0
    for n in list(N):
        if 'mesh' not in n or 'skin' not in n: continue
        for p in j['meshes'][n['mesh']]['primitives']:
            q=p['attributes']; a,o,st=at(j,q['POSITION']); count=a['count']; pos=[struct.unpack_from('<3f',b,o+k*st) for k in range(count)]
            a,jo,js=at(j,q['JOINTS_0']); assert a['componentType']==5121; a,o,st=at(j,p['indices']); kind={5121:'B',5123:'H',5125:'I'}[a['componentType']]; idx=[struct.unpack_from('<'+kind,b,o+k*st)[0] for k in range(a['count'])]
            up=list(range(count)); seen={}
            def top(x):
                while up[x]!=x: up[x]=up[up[x]]; x=up[x]
                return x
            for i,c in enumerate(pos):
                w=seen.setdefault((b[jo+i*js],)+tuple(round(v,5) for v in c),i)
                if w!=i: up[top(i)]=top(w)
            for t in range(0,len(idx),3): up[top(idx[t+1])]=top(idx[t]); up[top(idx[t+2])]=top(idx[t])
            stays={top(i) for i,c in enumerate(pos) if not(b[jo+i*js]==bone['Root'] and .06<c[0]<.18 and .155<c[1]<.47 and -.05<c[2]<.01)}
            for i in range(count):
                if top(i) not in stays: b[jo+i*js]=mast; moved+=1
    print('mast:',moved,'corners')
def run(*a):
    r=subprocess.run(a,capture_output=True,text=True); print((r.stdout+r.stderr).strip())
    if r.returncode: sys.exit(r.returncode)
machines=json.load(open(src+'/controls.json',encoding='utf-8'))['machines']
with tempfile.TemporaryDirectory() as t:
    for name in ('BenchSaw','CabbingMachine','FacetingMachine'):
        m=machines[name]; j,b=load(src+'/'+m['file']); own=[n for d in m.get('displays',{}).values() for n in (d['material'],d['digits_node'])]+[c['material'] for c in m['controls'] if c.get('material')]
        own+=[q['name'] for q in j['materials'] if q['name'].startswith('M_Gem') or q['name'] in ('M_ClearGuard','M_ClearTube')] # the player's own stone goes on the dop
        if name=='FacetingMachine': add_mast(j,b)
        save(t+'/'+name+'.glb',j,b); run(tools+'/dve_cook_rig',t+'/'+name+'.glb','--output',out+'/'+name+'.dverig',*(a for n in own for a in ('--separate',n)))
    j,b=load(src+'/DopSet.glb')
    for q in j['materials']: q.get('extensions',{}).pop('KHR_materials_transmission',None) # its block as solid: glass in the scene costs time even out of sight
    save(t+'/DopSet.glb',j,b); run(tools+'/dve_cook_mesh',t+'/DopSet.glb','--output',out+'/DopSet.dmesh')
