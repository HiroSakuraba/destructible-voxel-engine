# Makes the small things of the workshop as GLB files: a torch, the brass stick (dop) of the faceting machine with its wax or glue, the display case and the scale.
# small_parts.py OUT_FOLDER, then dve_cook_mesh for each. Torch and sticks point along +y; y = 0 touches the stone (docs/LAPIDARY.md).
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
        pos,nor,idx=rows if len(rows)==3 and isinstance(rows[0],list) else lathe(rows); mats.append(m); prims.append({'attributes':{'POSITION':put(pos,'f','VEC3',34962),'NORMAL':put(nor,'f','VEC3',34962)},'indices':put([(i,) for i in idx],'I','SCALAR',34963),'material':len(mats)-1})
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

# The display case: three steps of velvet in a walnut frame, brass along the edges. Front is +z, metres
def hull(corners,faces): # flat faces, each a loop of corners seen from outside
    pos=[]; nor=[]; idx=[]
    for f in faces:
        a,b,c=(corners[i] for i in f[:3]); u=[b[k]-a[k] for k in range(3)]; v=[c[k]-a[k] for k in range(3)]; n=[u[1]*v[2]-u[2]*v[1],u[2]*v[0]-u[0]*v[2],u[0]*v[1]-u[1]*v[0]]; l=math.sqrt(sum(q*q for q in n)) or 1; k=len(pos)
        for i in f: pos.append(tuple(corners[i])); nor.append(tuple(q/l for q in n))
        for i in range(1,len(f)-1): idx+=[k,k+i,k+i+1]
    return pos,nor,idx
def join(*all):
    pos=[]; nor=[]; idx=[]
    for p,n,i in all: k=len(pos); pos+=p; nor+=n; idx+=[k+q for q in i]
    return pos,nor,idx
def box(x0,x1,y0,y1,z0,z1,edge=.0012): # with bevelled edges
    c=[]; at={}
    for i,x in enumerate((x0,x1)):
        for j,y in enumerate((y0,y1)):
            for k,z in enumerate((z0,z1)):
                for axis in range(3):
                    p=[x+(edge if i==0 else -edge),y+(edge if j==0 else -edge),z+(edge if k==0 else -edge)]; p[axis]=(x,y,z)[axis]; at[i,j,k,axis]=len(c); c.append(p)
    f=[]
    def put(loop): # turned so that it looks away from the middle
        a,b,d=(c[i] for i in loop[:3]); u=[b[k]-a[k] for k in range(3)]; v=[d[k]-a[k] for k in range(3)]; n=[u[1]*v[2]-u[2]*v[1],u[2]*v[0]-u[0]*v[2],u[0]*v[1]-u[1]*v[0]]; m=((x0+x1)/2,(y0+y1)/2,(z0+z1)/2)
        f.append(loop if sum(n[k]*(a[k]-m[k]) for k in range(3))>0 else loop[::-1])
    for a in range(3):
        b,d=(a+1)%3,(a+2)%3
        def key(s,p,q,axis): t=[0,0,0]; t[a]=s; t[b]=p; t[d]=q; return at[t[0],t[1],t[2],axis]
        for s in (0,1): put([key(s,0,0,a),key(s,1,0,a),key(s,1,1,a),key(s,0,1,a)])
        for p in (0,1):
            for q in (0,1): put([key(0,p,q,b),key(1,p,q,b),key(1,p,q,d),key(0,p,q,d)])
    for i in (0,1):
        for j in (0,1):
            for k in (0,1): put([at[i,j,k,0],at[i,j,k,1],at[i,j,k,2]])
    return hull(c,f)
velvet=material('case velvet',[.010,.012,.030],0,1); walnut=material('case walnut',[.115,.052,.024],0,.34); trim=material('case brass',[.80,.58,.28],1,.24)
W,ROWS,DEEP,RISE,LOW=.260,3,.058,.034,.030 # of the inside; the front step lies LOW above the bench. LapidaryBench knows these too
back=-DEEP*ROWS/2; front=DEEP*ROWS/2; tops=[(back+DEEP*r,LOW+RISE*(ROWS-1-r)) for r in range(ROWS)]
save('Case',[(velvet,join(*[box(-W/2,W/2,.012,y,z,z+DEEP,.0010) for z,y in tops],box(-W/2,W/2,.012,LOW+RISE*(ROWS-1)+.056,back-.004,back+.0005,.0002))),
    (walnut,join(box(-W/2-.014,W/2+.014,0,.013,back-.018,front+.014,.002),box(-W/2-.012,-W/2,.012,LOW+RISE*(ROWS-1)+.062,back-.016,back+.030,.002),box(W/2,W/2+.012,.012,LOW+RISE*(ROWS-1)+.062,back-.016,back+.030,.002),box(-W/2-.012,W/2+.012,.012,LOW+RISE*(ROWS-1)+.062,back-.016,back-.003,.002),
        box(-W/2-.012,-W/2,.012,LOW+.012,back+.028,front+.012,.002),box(W/2,W/2+.012,.012,LOW+.012,back+.028,front+.012,.002),box(-W/2-.012,W/2+.012,.012,LOW-.021,front,front+.012,.0015))),
    (trim,join(*[box(-W/2,W/2,y-.0022,y+.0003,z+DEEP-.0018,z+DEEP+.0006,.0004) for z,y in tops]))])
# What a stone lies on: a velvet wedge, its middle at the origin, tilted towards the front; the plate before it, and a star for it
LEAN=math.radians(38); H=.021; c,s=math.cos(LEAN),math.sin(LEAN); w,l=.0185,.0185
pad=[(-w,-l*s,l*c),(w,-l*s,l*c),(w,l*s,-l*c),(-w,l*s,-l*c)]; low=[(-w-.001,-H,l*c+.001),(w+.001,-H,l*c+.001),(w+.001,-H,-l*c-.001),(-w-.001,-H,-l*c-.001)]
cushion=material('case cushion',[.020,.022,.050],0,.95); save('CasePad',[(cushion,hull(pad+low,[[0,1,2,3],[4,5,1,0],[5,6,2,1],[6,7,3,2],[7,4,0,3]]))])
for name,color,rough in (('PlateGold',[1.0,.76,.33],.20),('PlateSilver',[.92,.92,.94],.24),('PlateBronze',[.55,.32,.18],.36)): save(name,[(material(name,color,1,rough),box(-.017,.017,-.0055,.0055,0,.0012,.0005))])
star=[(math.cos(math.pi/2+math.pi*i/5)*(.0024 if i%2==0 else .0010),math.sin(math.pi/2+math.pi*i/5)*(.0024 if i%2==0 else .0010)) for i in range(10)]
save('PlateStar',[(material('plate star',[.75,.04,.05],0,.15),hull([(x,y,0) for x,y in star]+[(0,0,.0010)],[[i,(i+1)%10,10] for i in range(10)]))])
# The points of a stone stand on its plate, as on a display: seven bars a digit
ink=material('plate ink',[.012,.010,.008],0,.30); bars={'a':(-.0011,.0011,.0025,.0031),'b':(.0011,.0017,.0003,.0025),'c':(.0011,.0017,-.0025,-.0003),'d':(-.0011,.0011,-.0031,-.0025),'e':(-.0017,-.0011,-.0025,-.0003),'f':(-.0017,-.0011,.0003,.0025),'g':(-.0011,.0011,-.0003,.0003)}
for n,on in enumerate(('abcdef','bc','abged','abgcd','fgbc','afgcd','afgedc','abc','abcdefg','abcdfg')): save('Digit%d'%n,[(ink,join(*[box(x0-.00008,x1+.00008,y0-.00008,y1+.00008,0,.0004,.0001) for x0,x1,y0,y1 in (bars[b] for b in on)]))])

# The digital scale: a rounded body that slopes down to its display, a steel pan, two buttons. LapidaryBench knows its measures too
def rounded(corners,radius,steps=6): # a convex outline, counterclockwise, as (u,v,normal u,normal v)
    loop=[]; n=len(corners)
    def way(a,b): l=math.hypot(b[0]-a[0],b[1]-a[1]); return (b[1]-a[1])/l,-(b[0]-a[0])/l
    for i in range(n):
        a,b,c=corners[i-1],corners[i],corners[(i+1)%n]; p,q=way(a,b),way(b,c); f,t=math.atan2(p[1],p[0]),math.atan2(q[1],q[0]); t+=2*math.pi if t<f else 0
        k=radius/(1+p[0]*q[0]+p[1]*q[1]); m=(b[0]-(p[0]+q[0])*k,b[1]-(p[1]+q[1])*k) # middle of the arc
        for s in range(steps+1): g=f+(t-f)*s/steps; loop.append((m[0]+radius*math.cos(g),m[1]+radius*math.sin(g),math.cos(g),math.sin(g)))
    return loop
def prism(loop,w0,w1,edge,place,turn,steps=4): # the outline drawn out from w0 to w1, its edges rounded
    pos=[]; nor=[]; idx=[]; rings=[]
    def ring(inset,w,k,nw):
        rings.append(len(pos))
        for u,v,a,b in loop: pos.append(place(u-a*inset,v-b*inset,w)); nor.append(turn(a*k,b*k,nw))
    def tri(a,b,c):
        u=[pos[b][k]-pos[a][k] for k in range(3)]; v=[pos[c][k]-pos[a][k] for k in range(3)]; n=(u[1]*v[2]-u[2]*v[1],u[2]*v[0]-u[0]*v[2],u[0]*v[1]-u[1]*v[0]); idx.extend((a,b,c) if sum(n[k]*(nor[a][k]+nor[b][k]+nor[c][k]) for k in range(3))>0 else (a,c,b))
    for s in range(steps+1): t=math.pi/2*s/steps; ring(edge*(1-math.sin(t)),w0+edge*(1-math.cos(t)),math.sin(t),-math.cos(t))
    for s in range(steps,-1,-1): t=math.pi/2*s/steps; ring(edge*(1-math.sin(t)),w1-edge*(1-math.cos(t)),math.sin(t),math.cos(t))
    n=len(loop)
    for a,b in zip(rings,rings[1:]):
        for i in range(n): j=(i+1)%n; tri(a+i,a+j,b+i); tri(b+i,a+j,b+j)
    for r in (rings[0],rings[-1]):
        for i in range(1,n-1): tri(r,r+i,r+i+1)
    return pos,nor,idx
def moved(part,x,y,z): return [(p[0]+x,p[1]+y,p[2]+z) for p in part[0]],part[1],part[2]
A,B=(.030,.030),(.078,.008); l=math.hypot(B[0]-A[0],B[1]-A[1]); UP=(0,(A[1]-B[1])/l,(A[0]-B[0])/l); OUT=(0,-UP[2],UP[1]); MID=(0,(A[1]+B[1])/2,(A[0]+B[0])/2) # the slope the display lies in
on=lambda u,v,w:(u,MID[1]+UP[1]*v+OUT[1]*w,MID[2]+UP[2]*v+OUT[2]*w); along=lambda a,b,c:(a,UP[1]*b+OUT[1]*c,UP[2]*b+OUT[2]*c)
rect=lambda u0,u1,v0,v1:[(u0,v0),(u1,v0),(u1,v1),(u0,v1)]
shell=material('scale shell',[.055,.058,.064],0,.42); frame=material('scale frame',[.006,.006,.007],0,.12); dull=material('scale display off',[.10,.12,.10],0,.30); rubber=material('scale rubber',[.012,.012,.012],0,.85); print_=material('scale print',[.70,.72,.72],0,.5)
BARS={'a':(0,1),'b':(.5,.5),'c':(.5,-.5),'d':(0,-1),'e':(-.5,-.5),'f':(-.5,.5),'g':(0,0)} # middles, in bar lengths; a, d and g lie flat
LETTERS={'t':'defg','A':'abcefg','r':'eg','E':'adefg','U':'bcdef','n':'ceg','i':'c'}
def words(text,u,v,size): # tiny print, of the same bars as the display
    r=[]
    for i,ch in enumerate(text):
        for b in LETTERS[ch]:
            x,y=BARS[b]; h=b in 'adg'; x=u+(i-(len(text)-1)/2)*size*1.75+x*size; y=v+y*size; a,b_=(size*.54,size*.11) if h else (size*.11,size*.54); r.append(hull([on(*p) for p in [(x-a,y-b_,.0001),(x+a,y-b_,.0001),(x+a,y+b_,.0001),(x-a,y+b_,.0001)]],[[0,1,2,3]]))
    return r
feet=[moved(lathe(mm([(0,3),(6,3),(6,0),(0,0)])),x,0,z) for x in (-.050,.050) for z in (-.060,.062)]
save('ScaleBody',[(shell,prism(rounded([(-.075,.002),(.078,.002),(.078,.008),(.030,.030),(-.075,.030)],.0022),-.065,.065,.004,lambda u,v,w:(w,v,u),lambda a,b,c:(c,b,a))),
    (frame,prism(rounded(rect(-.0475,.0475,-.0075,.0215),.003),-.001,.0008,.0005,on,along)),(dull,prism(rounded(rect(-.0430,.0430,-.0045,.0185),.001),0,.0010,.0001,on,along)),
    (rubber,join(*feet)),(print_,join(*words('tArE',-.0050,-.0165,.0017),*words('Unit',.0390,-.0165,.0017)))])
save('ScaleGlow',[(material('scale display',[.30,.42,.34],0,.30,[.26,.42,.31]),prism(rounded(rect(-.0430,.0430,-.0045,.0185),.001),.0002,.0011,.0001,on,along))])
save('ScalePan',[(material('scale pan',[.62,.62,.64],1,.27),mm([(0,36),(36,36),(38.5,36.3),(40.5,37.6),(41.5,38),(42.3,37.6),(42.4,37),(40.8,34.6),(38.6,33.4),(38.6,33.4),(13,33.4),(13,33.4),(13,29)]))])
save('ScaleKey',[(material('scale key',[.42,.44,.46],0,.38),prism(rounded(rect(-.0085,.0085,-.0030,.0030),.0020),-.0012,.0016,.0007,lambda u,v,w:(u,v,w),lambda a,b,c:(a,b,c)))])
save('ScaleBar',[(ink,hull([(-.0027,0,0),(-.0021,-.0006,0),(.0021,-.0006,0),(.0027,0,0),(.0021,.0006,0),(-.0021,.0006,0)],[[0,1,2,3,4,5]]))])
save('ScaleDot',[(ink,hull([(-.0009,-.0009,0),(.0009,-.0009,0),(.0009,.0009,0),(-.0009,.0009,0)],[[0,1,2,3]]))])
