# Splits the rigged lapidary machines into rigid parts, one GLB each: split.py GAME_FOLDER OUT_FOLDER. Every vertex follows one bone, so no skinning is needed.
import json,struct,sys,os
src,out=sys.argv[1:3]; SIZE={5121:('B',1),5123:('H',2),5125:('I',4),5126:('f',4)}; N={'SCALAR':1,'VEC2':2,'VEC3':3,'VEC4':4}
def load(p):
    d=open(p,'rb').read(); n=struct.unpack('<I',d[12:16])[0]; return json.loads(d[20:20+n]),d[28+n:]
def read(j,b,i):
    a=j['accessors'][i]; v=j['bufferViews'][a['bufferView']]; f,s=SIZE[a['componentType']]; n=N[a['type']]; o=v.get('byteOffset',0)+a.get('byteOffset',0); st=v.get('byteStride',s*n)
    if st==s*n: q=struct.unpack_from('<%d%s'%(a['count']*n,f),b,o); return [q[k*n:(k+1)*n] for k in range(a['count'])]
    return [struct.unpack_from('<%d%s'%(n,f),b,o+k*st) for k in range(a['count'])]
def save(p,j,prims):
    blob=bytearray(); views=[]; acc=[]; used=[]; ps=[]
    def put(rows,f,t,lim=False,target=34962):
        while len(blob)%4: blob.append(0)
        o=len(blob); flat=[x for r in rows for x in r]; blob.extend(struct.pack('<%d%s'%(len(flat),f),*flat)); views.append({'buffer':0,'byteOffset':o,'byteLength':len(blob)-o,'target':target}); a={'bufferView':len(views)-1,'componentType':5126 if f=='f' else 5125,'count':len(rows),'type':t}
        if lim: a['min']=[min(r[k] for r in rows) for k in range(3)]; a['max']=[max(r[k] for r in rows) for k in range(3)]
        acc.append(a); return len(acc)-1
    for m,pos,nor,uv,idx in prims:
        if m not in used: used.append(m)
        at={'POSITION':put(pos,'f','VEC3',True),'NORMAL':put(nor,'f','VEC3')}
        if uv: at['TEXCOORD_0']=put(uv,'f','VEC2')
        ps.append({'attributes':at,'indices':put([(i,) for i in idx],'I','SCALAR',False,34963),'material':used.index(m)})
    while len(blob)%4: blob.append(0)
    name=os.path.basename(p)[:-4]; g={'asset':{'version':'2.0'},'scene':0,'scenes':[{'nodes':[0]}],'nodes':[{'name':name,'mesh':0}],'meshes':[{'name':name,'primitives':ps}],'materials':[j['materials'][m] for m in used],'accessors':acc,'bufferViews':views,'buffers':[{'byteLength':len(blob)}]}
    if j.get('extensionsUsed'): g['extensionsUsed']=j['extensionsUsed']
    s=json.dumps(g,separators=(',',':')).encode(); s+=b' '*(-len(s)%4); open(p,'wb').write(struct.pack('<4sIIII',b'glTF',2,28+len(s)+len(blob),len(s),0x4E4F534A)+s+struct.pack('<II',len(blob),0x004E4942)+bytes(blob))
# The mast of the faceting machine stands loose on the body: pieces of the root bone that lie wholly within its foot and post
def mast(pos,jt,idx,root):
    up=list(range(len(pos))); seen={}
    def top(x):
        while up[x]!=x: up[x]=up[up[x]]; x=up[x]
        return x
    for i,q in enumerate(pos):
        k=(jt[i][0],)+tuple(round(c,5) for c in q); w=seen.setdefault(k,i)
        if w!=i: up[top(i)]=top(w)
    for t in range(0,len(idx),3): up[top(idx[t+1])]=top(idx[t]); up[top(idx[t+2])]=top(idx[t])
    out=set()
    for i in set(idx):
        q=pos[i]
        if not(root[jt[i][0]] and .06<q[0]<.18 and .155<q[1]<.47 and -.05<q[2]<.01): out.add(top(i))
    return [top(i) not in out for i in range(len(pos))]
for f,moving in (('BenchSaw',('Shaft','Guard')),('CabbingMachine',('WheelShaft',)),('FacetingMachine',('Lap','Index','Tilt','Height'))):
    j,b=load(src+'/'+f+'.glb'); sk=j['skins'][0]['joints']; name=[j['nodes'][q]['name'] for q in sk]; up={c:i for i,q in enumerate(j['nodes']) for c in q.get('children',[])}
    for m in j['materials']: # the player draws no see-through materials on ordinary meshes: small gems become solid
        if m['name'].startswith('M_Gem'): m.get('extensions',{}).pop('KHR_materials_transmission',None)
    clear={i for i,m in enumerate(j['materials']) if 'KHR_materials_transmission' in m.get('extensions',{})}
    def part(k):
        q=sk[k]
        while True:
            if j['nodes'][q]['name'] in moving: return j['nodes'][q]['name']
            if q not in up: return 'Body'
            q=up[q]
    of=[part(k) for k in range(len(sk))]; got={}
    for node in j['nodes']:
        if 'mesh' not in node: continue
        for p in j['meshes'][node['mesh']]['primitives']:
            if p.get('material') in clear: continue
            a=p['attributes']; pos=read(j,b,a['POSITION']); nor=read(j,b,a['NORMAL']); uv=read(j,b,a['TEXCOORD_0']) if 'TEXCOORD_0' in a else None; jt=read(j,b,a['JOINTS_0']); idx=[r[0] for r in read(j,b,p['indices'])]; new={}; loose=mast(pos,jt,idx,[q=='Body' for q in of]) if f=='FacetingMachine' else None
            for t in range(0,len(idx),3):
                w='Mast' if loose and loose[idx[t]] else of[jt[idx[t]][0]]; e=new.setdefault(w,({},[],[],[],[]))
                for i in idx[t:t+3]:
                    if i not in e[0]: e[0][i]=len(e[1]); e[1].append(pos[i]); e[2].append(nor[i]); uv and e[3].append(uv[i])
                    e[4].append(e[0][i])
            for w,e in new.items():
                if w=='Index' and j['materials'][p.get('material',0)]['name'].startswith('M_Gem'): continue # the player's own stone goes there
                got.setdefault(w,[]).append((p.get('material',0),e[1],e[2],e[3],e[4]))
    for w,pr in got.items():
        if w=='Guard': continue # only its screw is left without the clear screen
        save(out+'/'+f+'_'+w+'.glb',j,pr); print(f,w,'triangles',sum(len(q[4])//3 for q in pr))
        for m,pos,_,_,_ in pr: print('   %-26s'%j['materials'][m]['name'],' '.join('%.3f..%.3f'%(min(v[k] for v in pos),max(v[k] for v in pos)) for k in range(3)),j['materials'][m].get('extensions',{}).keys() or '', j['materials'][m].get('alphaMode',''))
# The dops do not move: the same file, its acrylic block solid
d=open(src+'/DopSet.glb','rb').read(); n=struct.unpack('<I',d[12:16])[0]; j=json.loads(d[20:20+n])
for m in j['materials']: m.get('extensions',{}).pop('KHR_materials_transmission',None)
s=json.dumps(j,separators=(',',':')).encode(); s+=b' '*(-len(s)%4); rest=d[20+n:]
open(out+'/DopSet.glb','wb').write(struct.pack('<4sIIII',b'glTF',2,20+len(s)+len(rest),len(s),0x4E4F534A)+s+rest)
