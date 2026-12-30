# model.py
# LEGACY / alpine retail envelope / dimensions in metres
# Run with the Blender Python module: python model.py out.blend
import bpy
import sys
import math
import random
from mathutils import Vector, Matrix

bpy.ops.wm.read_factory_settings(use_empty=True)
random.seed(1450)
R = random.random
U = random.uniform
sin, cos, pi, sqrt = math.sin, math.cos, math.pi, math.sqrt
V = Vector
scene = bpy.context.scene
scene.unit_settings.system = 'METRIC'
scene.unit_settings.scale_length = 1
scene.render.engine = 'CYCLES'

# ---------------------------------------------------------------------------
# Collections and material library
# ---------------------------------------------------------------------------
collections = {}
def collection(name):
    if name not in collections:
        c = bpy.data.collections.new(name)
        scene.collection.children.link(c)
        collections[name] = c
    return collections[name]

section = '01 | Masonry'
anchor = bpy.data.objects.new('Material coordinates | metres', None)
collection('00 | Coordinates').objects.link(anchor)
anchor.empty_display_size = .12
anchor.hide_render = True

def rgb(h):
    h = h.lstrip('#')
    return tuple((int(h[i:i+2],16)/255.0)**2.2 for i in (0,2,4))+(1,)

def material(name, dark, light, scale=5, fine=180, rough=.55, metal=0,
             strength=.18, distance=.001, stretch=(1,1,1), kind='',
             emission=None, power=0, transmission=0):
    m = bpy.data.materials.new(name)
    m.use_nodes = True
    nt = m.node_tree
    nt.nodes.clear()
    def n(t,x,y):
        a = nt.nodes.new(t)
        a.location = (x,y)
        return a
    def link(a,b):
        nt.links.new(a,b)
    out = n('ShaderNodeOutputMaterial',1050,0)
    bs = n('ShaderNodeBsdfPrincipled',780,0)
    link(bs.outputs['BSDF'],out.inputs['Surface'])
    tc = n('ShaderNodeTexCoord',-1200,0)
    tc.object = anchor
    vec = n('ShaderNodeVectorMath',-1010,0)
    vec.operation = 'MULTIPLY'
    vec.inputs[1].default_value = stretch
    link(tc.outputs['Object'],vec.inputs[0])
    def noise(x,y,s,detail=4,dist=.15,v=None):
        a = n('ShaderNodeTexNoise',x,y)
        a.inputs['Scale'].default_value = s
        a.inputs['Detail'].default_value = detail
        a.inputs['Roughness'].default_value = .68
        a.inputs['Distortion'].default_value = dist
        link(v if v is not None else vec.outputs[0],a.inputs['Vector'])
        return a.outputs['Fac']
    def ramp(value,x,y,c1,c2,lo=.24,hi=.76):
        a = n('ShaderNodeValToRGB',x,y)
        a.color_ramp.elements[0].position = lo
        a.color_ramp.elements[1].position = hi
        a.color_ramp.elements[0].color = c1
        a.color_ramp.elements[1].color = c2
        link(value,a.inputs[0])
        return a.outputs[0]
    def mathnode(op,a,b,x,y):
        z = n('ShaderNodeMath',x,y)
        z.operation = op
        for i,q in enumerate((a,b)):
            if isinstance(q,(float,int)):
                z.inputs[i].default_value = q
            else:
                link(q,z.inputs[i])
        return z.outputs[0]
    a = noise(-790,290,scale,5,.38 if kind=='wood' else .1)
    f = noise(-790,-300,fine,3,.18)
    value = a
    height = f
    if kind == 'wood':
        grain = noise(-790,60,scale*5.8,3,1.1)
        value = mathnode('ADD',mathnode('MULTIPLY',a,.66,-560,300),
                         mathnode('MULTIPLY',grain,.34,-560,130),-380,270)
        height = mathnode('ADD',grain,mathnode('MULTIPLY',f,.33,-530,-280),-300,-230)
    if kind in ('zinc','stone','rubber'):
        vor = n('ShaderNodeTexVoronoi',-800,550)
        vor.feature = 'DISTANCE_TO_EDGE' if kind=='rubber' else 'F1'
        vor.inputs['Scale'].default_value = 65 if kind=='zinc' else 22
        link(vec.outputs[0],vor.inputs['Vector'])
        if kind=='zinc':
            sep = n('ShaderNodeSeparateXYZ',-560,550)
            link(vor.outputs['Color'],sep.inputs[0])
            value = mathnode('ADD',mathnode('MULTIPLY',sep.outputs[0],.42,-390,520),
                             mathnode('MULTIPLY',a,.58,-390,360),-210,400)
        elif kind=='rubber':
            cracks = ramp(vor.outputs['Distance'],-510,550,(.08,.08,.08,1),
                          (.8,.8,.8,1),.002,.025)
            height = mathnode('MULTIPLY',cracks,f,-250,-180)
        else:
            height = mathnode('ADD',a,mathnode('MULTIPLY',f,.5,-510,-300),-300,-200)
    color = ramp(value,-100,260,rgb(dark),rgb(light),
                 .30 if kind=='wood' else .22,.70 if kind=='wood' else .78)
    metallic = ramp(f,120,-360,(max(0,metal-.035),)*3+(1,),
                    (min(1,metal+.025),)*3+(1,))
    if kind=='coat':
        geo = n('ShaderNodeNewGeometry',-560,720)
        edge = mathnode('SUBTRACT',geo.outputs['Pointiness'],.5,-340,720)
        edge = mathnode('MULTIPLY',edge,12,-160,700)
        chips = mathnode('ADD',edge,f,0,650)
        mask = ramp(chips,170,640,(0,0,0,1),(1,1,1,1),.83,.94)
        mix = n('ShaderNodeMixRGB',460,450)
        link(mask,mix.inputs[0])
        link(color,mix.inputs[1])
        mix.inputs[2].default_value = rgb('879092')
        color = mix.outputs[0]
        metallic = mathnode('MAXIMUM',metallic,mask,480,-330)
    if kind=='plaster':
        sep = n('ShaderNodeSeparateXYZ',-570,650)
        link(tc.outputs['Object'],sep.inputs[0])
        low = mathnode('SUBTRACT',1.12,sep.outputs['Z'],-360,640)
        low = mathnode('MAXIMUM',low,0,-210,640)
        stain = noise(-780,850,3.1,5,.45)
        mask = mathnode('MULTIPLY',low,stain,50,650)
        mix = n('ShaderNodeMixRGB',390,480)
        link(mask,mix.inputs[0])
        link(color,mix.inputs[1])
        mix.inputs[2].default_value = rgb('786e5e')
        color = mix.outputs[0]
    link(color,bs.inputs['Base Color'])
    rr = ramp(f,160,30,(max(.01,rough-.075),)*3+(1,),
              (min(1,rough+.075),)*3+(1,))
    link(rr,bs.inputs['Roughness'])
    link(metallic,bs.inputs['Metallic'])
    bump = n('ShaderNodeBump',480,-160)
    bump.inputs['Strength'].default_value = strength
    bump.inputs['Distance'].default_value = distance
    link(height,bump.inputs['Height'])
    link(bump.outputs['Normal'],bs.inputs['Normal'])
    if transmission:
        bs.inputs['Transmission Weight'].default_value = transmission
        bs.inputs['IOR'].default_value = 1.47 if transmission<.97 else 1.46
    if emission:
        bs.inputs['Emission Color'].default_value = rgb(emission)
        bs.inputs['Emission Strength'].default_value = power
    m.diffuse_color = rgb(light)
    return m

black = material('01 | Graphite powder coat / exposed arrises','15191c','353a3d',
                 7,260,.34,.72,.13,.00028,kind='coat')
iron = material('02 | Phosphated iron','222628','44484a',12,160,.48,.75,.18,.0005)
zinc = material('03 | Hot dipped zinc / spangle','626d72','c2c8c6',4,170,.36,.91,
                .18,.00035,(2,2,.28),'zinc')
inox = material('04 | Turned stainless','747b7b','ced2ce',22,320,.25,.95,.09,.00013)
brass = material('05 | Aged bronze','57402c','b79764',9,140,.4,.83,.16,.0005)
copper = material('06 | Oxidised copper','513427','a16b4a',5,190,.39,.82,.2,.0004,
                  (1,1,.2),'zinc')
rubber = material('07 | EPDM cracked gasket','0c1012','2a2d2d',14,260,.76,.015,
                  .28,.00055,kind='rubber')
grease = material('08 | Bearing grease','111414','373229',30,180,.18,.24,.22,.0003)
plaster = material('09 | Lime render / trowelled','b9af9c','e6dfd0',2.5,135,.84,0,
                   .32,.0018,(1,1,.65),'plaster')
mortar = material('10 | Recessed mortar','484744','726f67',6,105,.9,0,.35,.002)
shadow = material('11 | Ventilated rainscreen backing','171614','302a23',6,100,.85)
stone = [material('12 | Split gneiss %02d'%i,a,b,4,130,.78,0,.42,.004,
                  (1.2,1.2,4),'stone') for i,(a,b) in enumerate([
                  ('454749','878983'),('555654','9c9a90'),('505257','85888a'),
                  ('625f58','a39f95'),('454645','797a75')])]
woodcolors = [('78472a','ce975f'),('835332','dcae78'),('71482e','bd905e'),
              ('946439','e3b884'),('815537','c59c70'),('755841','bca58c'),
              ('68594c','ac9d8a'),('766554','b9a893'),('615950','a59f95')]
woods = [material('13 | Larch vertical %02d'%i,a,b,5.2,145,.59,0,.28,.001,
                  (4.6,4.6,.17),'wood') for i,(a,b) in enumerate(woodcolors)]
beam = material('14 | Planed glulam X','865333','d9a872',5,155,.54,0,.21,.0008,
                (.12,4,5),'wood')
beamY = material('15 | Planed glulam Y','845232','c79863',5,155,.54,0,.21,.0008,
                 (4,.12,5),'wood')
end = material('16 | Exposed end grain','81583a','d7af7c',7,150,.7,0,.32,.001,
               (2,2,2),'wood')
bark = material('17 | Split spruce bark','33271e','735538',9,120,.83,0,.45,.004,
                (.3,5,5),'wood')
linen = material('18 | Washed linen','b4a590','e2d8c5',5,370,.88,0,.26,.0005)
coir = material('19 | Coir / cut fibres','493321','99744a',25,440,.91,0,.57,.003)
snow = material('20 | Wind packed snow','c5d5e1','f9fcff',2.8,260,.77,0,.24,.0013)
ice = material('21 | Clear ice','9fbac5','e4f4fc',7,110,.12,0,.12,.0006,
               transmission=.91)
glass = material('22 | Low iron glazing','d9e8e9','f4f9fa',2.2,270,.055,0,.012,
                 .000025,transmission=1)
opal = material('23 | Warm opal 2850 K','e1c9a0','fff4df',10,250,.36,0,.08,.0001,
                emission='ffd49a',power=4.5)
led = material('24 | Linear warm LED','f5d8a3','fff7e9',7,200,.3,0,.04,.0001,
               emission='ffcf8c',power=6)
room = material('25 | Warm mineral interior','8d7256','c8ac82',3,140,.8,0,.2,.001,
                emission='e4ae70',power=.18)
wool = [material('26 | Felt %02d'%i,a,b,8,350,.83,0,.36,.0009)
        for i,(a,b) in enumerate([('3a4545','77817b'),('773e2d','b26850'),
                                    ('928273','d4c3a8'),('27313c','566575')])]
boot = material('27 | Moulded boot shell','393e42','626c71',9,180,.32,.15,.14,.0004)
amber = material('28 | Ochre boot cuff','9d5931','d38b42',11,200,.42,.12,.15,.0004)

# ---------------------------------------------------------------------------
# Mesh construction. Each solid has a closed manifold boundary. Chamfered
# prisms use inset caps and continuous arris strips with custom loop normals.
# ---------------------------------------------------------------------------
batches = {}
special = []
IDENT = Matrix.Identity(4)
frame = IDENT
def facade(origin=(0,0,0),u=(1,0,0),v=(0,1,0),w=(0,0,1)):
    global frame
    frame = Matrix(((*u,0),(*v,0),(*w,0),(0,0,0,1))).transposed()
    frame.translation = V(origin)

def world(p):
    return frame @ V(p)

class Batch:
    def __init__(self,name,mat,group):
        self.name,self.mat,self.group = name,mat,group
        self.verts,self.faces,self.normals = [],[],[]
        self.tris = 0
    def add(self,vs,fs,ns=None):
        start = len(self.verts)
        self.verts.extend([tuple(p) for p in vs])
        centre = sum((V(p) for p in vs),V((0,0,0)))/len(vs)
        for face in fs:
            q = list(face)
            a,b,c = (V(vs[i]) for i in q[:3])
            normal = (b-a).cross(c-a)
            if normal.length_squared<1e-16 and len(q)>3:
                normal = (b-a).cross(V(vs[q[-1]])-a)
            mid = sum((V(vs[i]) for i in q),V((0,0,0)))/len(q)
            if normal.dot(mid-centre)<0:
                q.reverse()
                normal.negate()
            normal.normalize()
            self.faces.append(tuple(start+i for i in q))
            self.tris += len(q)-2
            if ns is None:
                self.normals.extend([tuple(normal)]*len(q))
            else:
                self.normals.extend([tuple(ns[i]) if ns[i] is not None else tuple(normal)
                                     for i in q])
    def raw(self,vs,fs,ns=None):
        start = len(self.verts)
        self.verts.extend([tuple(p) for p in vs])
        for face in fs:
            q = list(face)
            self.faces.append(tuple(start+i for i in q))
            self.tris += len(q)-2
            a,b,c = [V(vs[i]) for i in q[:3]]
            normal = (b-a).cross(c-a).normalized()
            self.normals.extend([tuple(ns[i]) if ns and ns[i] is not None else tuple(normal)
                                 for i in q])
    def finish(self):
        if not self.faces:
            return
        me = bpy.data.meshes.new(self.name+' | mesh')
        me.from_pydata(self.verts,[],self.faces)
        me.materials.append(self.mat)
        me.update()
        me.polygons.foreach_set('use_smooth',[True]*len(me.polygons))
        if len(me.loops)==len(self.normals):
            me.normals_split_custom_set(self.normals)
        obj = bpy.data.objects.new(self.name,me)
        collection(self.group).objects.link(obj)
        obj['triangles'] = self.tris
        return obj

def batch(name,mat):
    if name.startswith(('GLASS_','LAMP_','SNOW_')):
        a = Batch(name,mat,section)
        special.append(a)
        return a
    key = section,name,mat.name
    if key not in batches:
        batches[key] = Batch(name,mat,section)
    return batches[key]

def prism(name,mat,poly,depth,axis=1,b=.003,full=True,transform=None):
    # poly is a convex ring in the other two axes; depth is a pair.
    axes = [i for i in range(3) if i!=axis]
    N = len(poly)
    tr = frame if transform is None else transform
    trans = tr.to_3x3()
    def point(p,d):
        q = [0.,0.,0.]
        q[axes[0]],q[axes[1]],q[axis] = p[0],p[1],d
        return tr @ V(q)
    def norm(p,d):
        q = [0.,0.,0.]
        q[axes[0]],q[axes[1]],q[axis] = p[0],p[1],d
        return (trans @ V(q)).normalized()
    P = [V(p) for p in poly]
    d0,d1 = sorted(depth)
    b = max(0,min(b,(d1-d0)*.38,min((P[i]-P[i-1]).length for i in range(N))*.26))
    a = batch(name,mat)
    if b<.00001:
        vs = [point(p,d) for d in (d0,d1) for p in P]
        fs = [list(range(N)),list(range(N,2*N))]
        fs += [(i,(i+1)%N,(i+1)%N+N,i+N) for i in range(N)]
        a.add(vs,fs)
        return
    vs,ns,fs = [],[],[]
    for k,d in enumerate((d0,d1)):
        sign = 1 if k==0 else -1
        for i,p in enumerate(P):
            l = (P[i-1]-p).normalized()
            r = (P[(i+1)%N]-p).normalized()
            inset = (l+r)*b/max(.22,1+l.dot(r))
            if full:
                vs.append(point(p+inset,d))
                ns.append(norm((0,0),-sign))
            for vec,other in ((l,r),(r,l)):
                vs.append(point(p+vec*b,d+sign*b if full else d))
                outward = vec*vec.dot(other)-other
                ns.append(norm(outward,0))
    stride = 3 if full else 2
    off = stride*N
    for k in range(2):
        base = k*off
        if full:
            fs.append([base+i*stride for i in range(N)])
        else:
            fs.append([base+i for i in range(off)])
        for i in range(N):
            j = (i+1)%N
            p,q = base+i*stride,base+j*stride
            if full:
                fs += [(p,p+1,p+2),(p,p+2,q+1,q)]
    for i in range(N):
        j = (i+1)%N
        p,q = i*stride,j*stride
        t = 1 if full else 0
        fs += [(p+t,p+t+1,p+t+1+off,p+t+off),
               (p+t+1,q+t,q+t+off,p+t+1+off)]
    a.add(vs,fs,ns)

def box(name,mat,c,size,b=.003,axis=2,full=True,rot=None):
    x,y,z = c
    size = [abs(q) for q in size]
    if min(size)<.00001:
        return
    axes = [i for i in range(3) if i!=axis]
    i,j = axes
    p,q = size[i]/2,size[j]/2
    poly = [(-p,-q),(p,-q),(p,q),(-p,q)]
    tr = frame @ Matrix.Translation(V(c))
    if rot is not None:
        tr = tr @ rot.to_4x4()
    prism(name,mat,poly,(-size[axis]/2,size[axis]/2),axis,b,full,tr)

def bounds(name,mat,x0,x1,y0,y1,z0,z1,b=.003,axis=2,full=True):
    if x1<=x0 or y1<=y0 or z1<=z0:
        return
    box(name,mat,((x0+x1)/2,(y0+y1)/2,(z0+z1)/2),
        (x1-x0,y1-y0,z1-z0),b,axis,full)

def rod(name,mat,a,b,r,n=12,r2=None,lip=0):
    a,b = V(a),V(b)
    d = b-a
    if d.length<.00001:
        return
    t = d.normalized()
    side = t.orthogonal().normalized()
    up = t.cross(side).normalized()
    r2 = r if r2 is None else r2
    lip = min(lip,r*.35,r2*.35,d.length*.22)
    rings = [(a,r),(b,r2)] if not lip else [
        (a,r-lip),(a+t*lip,r),(b-t*lip,r2),(b,r2-lip)]
    vs,ns,fs = [],[],[]
    for k,(p,rad) in enumerate(rings):
        for i in range(n):
            theta = 2*pi*i/n
            v = side*cos(theta)+up*sin(theta)
            vs.append(world(p+v*rad))
            normal = v+t*((r-r2)/d.length)
            if lip and k in (0,len(rings)-1):
                normal = t*(-1 if k==0 else 1)
            ns.append((frame.to_3x3() @ normal).normalized())
    for k in range(len(rings)-1):
        for i in range(n):
            j = (i+1)%n
            fs.append((k*n+i,k*n+j,(k+1)*n+j,(k+1)*n+i))
    fs += [list(range(n)),list(range((len(rings)-1)*n,len(rings)*n))]
    a = batch(name,mat)
    a.add(vs,fs,ns)
    # Caps retain flat normals even for the inexpensive two-ring sections.
    if not lip:
        normal = (frame.to_3x3()@t).normalized()
        for k in range(2):
            f = a.faces[-2+k]
            p,q,s = [V(a.verts[i]) for i in f[:3]]
            v = (q-p).cross(s-p).normalized()
            idx = len(a.normals)-2*n+k*n
            a.normals[idx:idx+n] = [tuple(v)]*n

def tube(name,mat,points,r,bend=.06,n=12,steps=5):
    # Circular tangent fillets, rotation-minimising frames.
    P = [V(p) for p in points]
    Q = [P[0]]
    for i in range(1,len(P)-1):
        a,p,c = P[i-1],P[i],P[i+1]
        u,v = (p-a).normalized(),(c-p).normalized()
        theta = math.acos(max(-1,min(1,u.dot(v))))
        if theta<.002 or theta>pi-.002:
            Q.append(p)
            continue
        t = min(bend*math.tan(theta/2),(p-a).length*.45,(c-p).length*.45)
        rad = t/math.tan(theta/2)
        axis = u.cross(v).normalized()
        start = p-u*t
        centre = start+axis.cross(u)*rad
        for j in range(steps+1):
            Q.append(centre+Matrix.Rotation(theta*j/steps,3,axis)@(start-centre))
    Q.append(P[-1])
    vs,ns,fs = [],[],[]
    last = None
    for k,p in enumerate(Q):
        tang = (Q[min(k+1,len(Q)-1)]-Q[max(0,k-1)]).normalized()
        if last is None:
            side = tang.orthogonal().normalized()
        else:
            side = (last-tang*tang.dot(last)).normalized()
        last = side
        up = tang.cross(side)
        for i in range(n):
            v = side*cos(2*pi*i/n)+up*sin(2*pi*i/n)
            vs.append(world(p+r*v))
            ns.append((frame.to_3x3()@v).normalized())
    for k in range(len(Q)-1):
        for i in range(n):
            j = (i+1)%n
            fs.append((k*n+i,k*n+j,(k+1)*n+j,(k+1)*n+i))
    fs += [list(reversed(range(n))),list(range((len(Q)-1)*n,len(Q)*n))]
    if frame.to_3x3().determinant()<0:
        fs = [list(reversed(f)) for f in fs]
    batch(name,mat).raw(vs,fs,ns)

def ball(name,mat,c,rad,n=14,m=7):
    vs,ns,fs = [],[],[]
    for j in range(1,m):
        a = -pi/2+pi*j/m
        for i in range(n):
            t = 2*pi*i/n
            v = V((cos(a)*cos(t),cos(a)*sin(t),sin(a)))
            vs.append(world(V(c)+V(tuple(v[k]*rad[k] for k in range(3)))))
            ns.append((frame.to_3x3()@V(tuple(v[k]/rad[k] for k in range(3)))).normalized())
    for s in (-1,1):
        vs.append(world(V(c)+V((0,0,s*rad[2]))))
        ns.append(frame.to_3x3()@V((0,0,s)))
    for j in range(m-2):
        for i in range(n):
            q = (i+1)%n
            fs.append((j*n+i,j*n+q,(j+1)*n+q,(j+1)*n+i))
    for i in range(n):
        q = (i+1)%n
        fs += [(len(vs)-2,i,q),(len(vs)-1,(m-2)*n+i,(m-2)*n+q)]
    batch(name,mat).add(vs,fs,ns)

def bolt(x,y,z,r=.014,mat=inox):
    rod('Socket fasteners',mat,(x,y-.002,z),(x,y+.009,z),r,8)
    rod('Socket recess',grease,(x,y+.0088,z),(x,y+.0096,z),r*.43,6)

def weld(a,b,r=.003):
    rod('Ground weld beads',iron,a,b,r,8)

def diagonal(name,mat,a,b,w,h=None,bevel=.003):
    a,b = V(a),V(b)
    vec = b-a
    rot = V((0,0,1)).rotation_difference(vec.normalized()).to_matrix()
    box(name,mat,(a+b)/2,(w,h if h is not None else w,vec.length),bevel,2,True,rot)

def grid_surface(name,mat,nx,ny,position,thickness=.008,holes=None):
    # Double skin, welded perimeter and aperture returns.
    vs,fs = [],[]
    stride = nx+1
    N = stride*(ny+1)
    for layer in (0,1):
        for j in range(ny+1):
            for i in range(nx+1):
                p = V(position(i,j,i/nx,j/ny,layer))
                vs.append(world(p))
    occupied = set()
    for j in range(ny):
        for i in range(nx):
            if holes and holes(i,j):
                continue
            occupied.add((i,j))
    for i,j in occupied:
        a = j*stride+i
        q = (a,a+1,a+1+stride,a+stride)
        fs += [q,tuple(reversed([v+N for v in q]))]
        for k,neighbour in enumerate(((i,j-1),(i+1,j),(i,j+1),(i-1,j))):
            if neighbour not in occupied:
                u,v = q[k],q[(k+1)%4]
                fs.append((v,u,u+N,v+N))
    if frame.to_3x3().determinant()<0:
        fs = [tuple(reversed(f)) for f in fs]
    ns = [V((0,0,0)) for p in vs]
    for f in fs:
        a,b,c = [vs[i] for i in f[:3]]
        normal = (b-a).cross(c-a).normalized()
        for i in f:
            ns[i] += normal
    ns = [p.normalized() if p.length>.00001 else V((0,0,1)) for p in ns]
    batch(name,mat).raw(vs,fs,ns)

def drift(name,x0,x1,y0,y1,z,h,nx=20,ny=5):
    seed = U(0,50)
    def pos(i,j,u,v,layer):
        edge = min(1,4.5*sin(pi*u)**.55,3.3*sin(pi*v)**.55)
        x = x0+(x1-x0)*u
        y = y0+(y1-y0)*v
        rip = .76+.12*sin(x*3+y*7+seed)+.08*cos(x*6-y*5)+.04*sin(x*14)
        y += .012*sin(6*x+seed)*sin(pi*u)*(2*v-1)
        zz = z-.002 if layer else z+.003+h*edge*rip
        return (x,y,zz)
    grid_surface(name,snow,nx,ny,pos)

def curtain(name,x0,x1,y,z0,z1,folds=8):
    # Folded textile shell with hem and side returns.
    n = folds*5
    def pos(i,j,u,v,layer):
        a = 2*pi*folds*u+.16*sin(v*4+u*8)
        return (x0+(x1-x0)*u+.012*sin(v*4+u*8),
                y+.040*sin(a)+.009*sin(2*a)+layer*.006,
                z0+(z1-z0)*v+.016*cos(a)*(1-v))
    # Grid winding is -Y for an X/Z surface; second layer is +Y.
    grid_surface(name,linen,n,3,pos)

# A front-local frame has positive Y pointing out of the facade.
def front():
    facade((0,-4.65,0),(1,0,0),(0,-1,0))
def side(s):
    facade((s*8.75,0,0),(0,1,0),(s,0,0))
def back():
    facade((0,6.4,0),(1,0,0),(0,1,0))

def wall_with_holes(name,mat,x0,x1,z0,z1,y0,y1,holes):
    levels = sorted(set([z0,z1]+[a for h in holes for a in h[2:] if z0<a<z1]))
    for a,b in zip(levels,levels[1:]):
        cuts = sorted((max(x0,h[0]),min(x1,h[1])) for h in holes
                      if h[2]<(a+b)/2<h[3] and h[1]>x0 and h[0]<x1)
        p = x0
        for lo,hi in cuts+[(x1,x1)]:
            if lo>p:
                bounds(name,mat,p,lo,y0,y1,a,b,.0015)
            p = max(p,hi)

def plinth(x0,x1,doorholes=()):
    intervals = [(x0,x1)]
    for a,b in doorholes:
        intervals = [(p,q) for lo,hi in intervals for p,q in
                     ((lo,min(a,hi)),(max(b,lo),hi)) if q>p]
    for lo,hi in intervals:
        bounds('Plinth | recessed beds',mortar,lo,hi,-.025,.012,.004,.50,.002)
        for row in range(2):
            p = lo
            while p<hi-.025:
                w = U(.47,.96)
                if row==1 and p==lo:
                    w *= .62
                q = min(hi,p+w)
                if hi-q<.21:
                    q = hi
                z = .012+row*.245
                d = U(.047,.067)
                bounds('Gneiss | staggered split courses',random.choice(stone),
                       p+.005,q-.005,-.002,d,z,z+.233,.009,0,False)
                p = q
        bounds('Plinth | folded cap',zinc,lo,hi,.002,.077,.492,.508,.003,0,False)

# ---------------------------------------------------------------------------
# Street wall, actual clear openings and stonework
# ---------------------------------------------------------------------------
front()
openings = [(-5.47,-.97,.56,2.37),(-.73,.73,.03,2.27),(.97,5.47,.56,2.37)]
wall_with_holes('Street | lime render',plaster,-8.75,8.75,-.14,3.92,-.34,0,openings)
plinth(-8.75,8.75,[(-.73,.73)])

def mitre_frame(name,mat,x0,x1,z0,z1,y0,y1,w,b=.003):
    polys = [
        [(x0,z0),(x1,z0),(x1-w,z0+w),(x0+w,z0+w)],
        [(x1,z0),(x1,z1),(x1-w,z1-w),(x1-w,z0+w)],
        [(x1,z1),(x0,z1),(x0+w,z1-w),(x1-w,z1-w)],
        [(x0,z1),(x0,z0),(x0+w,z0+w),(x0+w,z1-w)]]
    for p in polys:
        prism(name,mat,p,(y0,y1),1,b)
    for x,sx in ((x0,1),(x1,-1)):
        for z,sz in ((z0,1),(z1,-1)):
            weld((x+sx*.006,y1,z+sz*.006),(x+sx*(w-.006),y1,z+sz*(w-.006)),.0018)

def glazing(name,x0,x1,z0,z1,y,count=1,post=.042,beads=True):
    span = (x1-x0)/count
    for i in range(count):
        l = x0+i*span+(post/2 if i else 0)
        r = x0+(i+1)*span-(post/2 if i<count-1 else 0)
        bounds(name if count==1 else name+'_%02d'%(i+1),glass,
               l,r,y-.005,y+.005,z0,z1,.0013)
        if beads:
            for x in (l+.009,r-.009):
                box('Glazing | rubber dry seal',rubber,(x,y+.010,(z0+z1)/2),
                    (.018,.015,z1-z0),.002,2,False)
            for z in (z0+.009,z1-.009):
                box('Glazing | captive bead',black,((l+r)/2,y+.015,z),
                    (r-l,.028,.018),.002,0,False)
        if i:
            box('Glazing | thermally broken mullions',black,
                (x0+i*span,y+.018,(z0+z1)/2),(post,.102,z1-z0),.004,2,False)

section = '02 | Shopfront glazing'
for s in (-1,1):
    x0,x1 = (-5.47,-.97) if s<0 else (.97,5.47)
    tag = 'WEST' if s<0 else 'EAST'
    mitre_frame('Display | welded steel box',black,x0,x1,.56,2.37,-.325,.14,.09,.004)
    glazing('GLASS_DISPLAY_'+tag,x0+.09,x1-.09,.65,2.28,-.075,3,.046)
    for x in (x0+.095,x1-.095):
        box('Display | sprung snap bead',iron,(x,-.048,1.465),(.017,.045,1.63),.002)
    bounds('Display | head diffuser channel',iron,x0+.095,x1-.095,-.25,.025,2.247,2.28,.003)
    bounds('LAMP_DISPLAY_'+tag,led,x0+.115,x1-.115,-.205,-.173,2.241,2.249,.0015)
    bounds('Display | sill flashing',zinc,x0-.038,x1+.038,-.05,.244,.544,.57,.004)
    bounds('Display | hemmed drip',black,x0-.038,x1+.038,.219,.247,.507,.555,.004)
    for x in (x0-.025,x1+.025):
        bounds('Display | sill end dam',zinc,x-.009,x+.009,-.015,.243,.554,.602,.002)
    drift('SNOW_SILL_'+tag,x0+.025,x1-.025,.052,.245,.57,.055,26,4)
    for x in (x0+.046,x1-.046):
        for z in (.73,2.19):
            bolt(x,.141,z,.012)

# Door: frame sits entirely within the prescribed rough opening.
section = '03 | Entry assembly'
mitre_frame('Entry | outer jamb',black,-.73,.73,.03,2.27,-.32,.092,.065)
for x in (-.642,.642):
    box('Entry | larch lining',woods[2],(x,-.182,1.15),(.042,.29,2.10),.004)
mitre_frame('Entry | glazed leaf',black,-.615,.615,.095,2.19,-.068,.049,.062)
bounds('Entry | kick rail',black,-.553,.553,-.064,.05,.15,.295,.005)
bounds('Entry | brushed kick plate',inox,-.535,.535,.05,.055,.164,.28,.0015)
glazing('GLASS_DOOR',-.553,.553,.295,2.128,-.018,1)
for z in (.32,1.12,1.94):
    rod('Entry | lift-off hinges',inox,(-.624,.059,z-.071),(-.624,.059,z+.071),.021,16,lip=.003)
    rod('Entry | hinge grease rings',grease,(-.624,.059,z-.009),(-.624,.059,z+.009),.022,12)
    box('Entry | hinge leaf',iron,(-.635,.048,z),(.101,.025,.12),.003)
for z in (.68,1.67):
    rod('Entry | pull standoffs',inox,(.466,.042,z),(.466,.225,z),.019,16,lip=.003)
    rod('Entry | pull rosettes',black,(.466,.044,z),(.466,.065,z),.041,16,lip=.003)
rod('Entry | oiled larch pull',woods[1],(.466,.213,.565),(.466,.213,1.785),.029,20,lip=.006)
for z in (.565,1.785):
    rod('Entry | handle ferrule',inox,(.466,.213,z-.023),(.466,.213,z+.023),.030,16,lip=.003)
box('Entry | closer housing',iron,(-.30,.093,2.134),(.38,.096,.076),.009)
tube('Entry | articulated closer',inox,[(-.43,.137,2.15),(-.21,.245,2.178),
     (.015,.14,2.219)],.011,.026,10,3)
box('Entry | floor spring',inox,(-.488,.006,.059),(.29,.235,.026),.005)
for x in (-.59,-.39):
    bolt(x,.119,.063,.009)
bounds('Entry | threshold',inox,-.724,.724,-.32,.174,.006,.034,.004)
# A low, broad stone step with a true recessed mat pocket.
bounds('Entry | step substrate',stone[1],-1.19,1.19,-.018,1.03,-.135,-.012,.025)
for x0,x1,y0,y1 in [(-1.19,-.76,0,1.03),(.76,1.19,0,1.03),
                      (-.76,.76,0,.235),(-.76,.76,.891,1.03)]:
    bounds('Entry | worn gneiss nosing',stone[3],x0,x1,y0,y1,-.035,.022,.012)
bounds('Entry | mat pan',black,-.759,.759,.236,.89,-.013,.007,.004)
bounds('Entry | recessed coir',coir,-.74,.74,.251,.875,.006,.019,.005)
for i in range(15):
    y = .265+i*.042
    bounds('Entry | coir ribs',coir,-.735,.735,y,y+.018,.018,.023,.002,0,False)

# ---------------------------------------------------------------------------
# Repeated architectural screens
# ---------------------------------------------------------------------------
section = '04 | Street screens'
for s in (-1,1):
    for k in range(3):
        cx = s*(5.75+.475+.95*k)
        bounds('Screens | ventilated back',shadow,cx-.47,cx+.47,.012,.049,.515,3.738,.002)
        for z in (.61,1.62,2.63,3.65):
            box('Screens | cross battens',iron,(cx,.068,z),(.916,.046,.046),.003,0,False)
        for x in (cx-.462,cx+.462):
            box('Screens | flat steel stiles',black,(x,.101,2.125),(.025,.126,3.24),.003,2,False)
        for z in (.519,3.731):
            box('Screens | folded perimeter',black,(cx,.102,z),(.95,.124,.028),.003,0,False)
        for j in range(15):
            x = cx+(j-7)*.06
            box('Screens | 45 mm larch',random.choice(woods[:5]),(x,.119,2.125),
                (.045,.071,3.177),.003,2,False)
        for x in (cx-.462,cx+.462):
            for z in (.61,3.64):
                bolt(x,.165,z,.009)

# A pair of horizontally extended ski supports on the east screen.
for x in (6.33,7.79):
    box('Ski bracket | countersunk plate',black,(x,.176,1.34),(.103,.032,.65),.008)
    for z in (1.095,1.585):
        bolt(x,.192,z,.016)
    tube('Ski bracket | mandrel bent rail',iron,[(x,.176,1.45),(x,.595,1.45),
         (x,.595,1.565)],.019,.055,14,6)
    diagonal('Ski bracket | knee',black,(x,.19,1.13),(x,.492,1.426),.029,.029)
    rod('Ski bracket | rubber sleeve',rubber,(x,.252,1.45),(x,.522,1.45),.024,16,lip=.003)
    for z in (1.13,1.45):
        rod('Ski bracket | welded boss',iron,(x,.19,z),(x,.21,z),.034,12)

# ---------------------------------------------------------------------------
# Canopy and suspension
# ---------------------------------------------------------------------------
section = '05 | Suspended canopy'
bounds('Canopy | waterproof tray',black,-5.9,5.9,.005,1.35,2.844,2.938,.006)
for i in range(10):
    y = .037+i*.129
    bounds('Canopy | larch soffit boards',beam,-5.855,5.855,y,y+.125,2.754,2.848,.003,0,False)
for z in (2.757,2.933):
    bounds('Canopy | channel flanges',black,-5.9,5.9,1.245,1.364,z,z+.018,.003)
bounds('Canopy | channel web',black,-5.9,5.9,1.339,1.365,2.76,2.948,.003)
bounds('Canopy | shadow reveal',iron,-5.882,5.882,1.365,1.369,2.794,2.912,.001)
for s in (-1,1):
    box('Canopy | channel end return',black,(s*5.88,.68,2.853),(.04,1.36,.198),.004)
for i,x in enumerate((-5.15,-3.72,-2.29,-.86,.86,2.29,3.72,5.15)):
    rod('Canopy | recessed spot bezel',black,(x,.93,2.741),(x,.93,2.767),.064,20,lip=.003)
    rod('LAMP_CANOPY_%02d'%i,opal,(x,.93,2.738),(x,.93,2.744),.049,20)

for x in (-5.42,-1.93,1.93,5.42):
    a = V((x,.12,3.784))
    b = V((x,1.227,2.939))
    direction = (b-a).normalized()
    box('Ties | masonry anchor',black,(x,.064,3.78),(.155,.125,.265),.007)
    for z in (3.696,3.868):
        bolt(x,.128,z,.015)
    box('Ties | lower shoe',iron,(x,1.22,2.956),(.157,.169,.037),.005)
    rod('Ties | tension rod',inox,a,b,.013,14)
    for p,sg in ((a,1),(b,-1)):
        for dx in (-.024,.024):
            q = p+V((dx,0,0))
            diagonal('Ties | clevis ears',iron,q-direction*.031*sg,q+direction*.086*sg,.018,.044,.004)
        rod('Ties | shoulder pin',inox,p+V((-.049,0,0)),p+V((.049,0,0)),.015,12,lip=.002)
    c = a.lerp(b,.57)
    for q in (-.128,.128):
        p = c+direction*q
        rod('Ties | jam nut',zinc,p-direction*.018,p+direction*.018,.024,6)
    for dx in (-.022,.022):
        off = V((dx,0,0))
        rod('Ties | open barrel',zinc,c-direction*.105+off,c+direction*.105+off,.007,10)
    for q in (-.108,.108):
        p = c+direction*q
        rod('Ties | forged collar',zinc,p-direction*.016,p+direction*.016,.029,12,lip=.003)
drift('SNOW_CANOPY',-5.93,5.93,.02,1.395,2.949,.145,42,8)
for x0 in (-4.61,3.52):
    for i in range(9):
        x = x0+i*.062+U(-.015,.015)
        length = U(.048,.188)
        y = 1.368+U(-.005,.008)
        rod('Canopy | clear icicles',ice,(x,y,2.958),(x+.009,y+.006,2.958-length),
            U(.012,.026),10,.002)
        rod('Canopy | frozen melt neck',ice,(x,y,2.937),(x,y,2.968),.021,10,.025)

# ---------------------------------------------------------------------------
# Glulam fascia, gable envelope and shop loft
# ---------------------------------------------------------------------------
section = '06 | Glulam and gables'
bounds('Street | continuous glulam lintel',beam,-8.75,8.75,-.316,.18,3.75,4.15,.013)
for i in range(1,6):
    z = 3.75+i*.4/6
    bounds('Street | lamination lines',woods[2],-8.69,8.69,.18,.181,z,z+.002,.0003,0,False)
for x in (-8.49,-5.66,5.66,8.49):
    box('Glulam | shoe face',black,(x,.198,3.953),(.25,.037,.405),.006)
    box('Glulam | shoe bottom',iron,(x,.028,3.742),(.257,.385,.028),.004)
    for dx in (-.071,.071):
        for z in (3.835,4.065):
            bolt(x+dx,.217,z,.021)

pitch = .445
def roofz(x):
    return 9.6-pitch*abs(x)

def gable(s_front):
    # Structural wall behind exposed ventilated battens.
    low = 4.15 if s_front else 3.0
    holes = [(-3.3,3.3,5.95,7.35)] if s_front else []
    wall_with_holes('Gable | insulated backing',shadow,-8.75,8.75,low,5.50,-.31,.005,[])
    for s in (-1,1):
        for xa,xb in ((0,3.3),(3.3,8.75)):
            x0,x1 = sorted((s*xa,s*xb))
            top0,top1 = roofz(x0)-.13,roofz(x1)-.13
            if s_front and xa==0:
                bounds('Gable | spandrel',shadow,x0,x1,-.31,.005,5.5,5.95,.002)
                prism('Gable | raking head',shadow,
                      [(x0,7.35),(x1,7.35),(x1,top1),(x0,top0)],(-.31,.005),1,.002)
            else:
                prism('Gable | raking infill',shadow,
                      [(x0,5.5),(x1,5.5),(x1,top1),(x0,top0)],(-.31,.005),1,.002)
    count = 174 if s_front else 136
    step = 17.5/count
    for i in range(count):
        x0 = -8.75+i*step+.009
        x1 = x0+step-.018
        x = (x0+x1)/2
        top0,top1 = roofz(x0)-.14,roofz(x1)-.14
        idx = int(max(0,min(8,random.gauss(2.3+abs(x)*.35,1.5))))
        if abs(x)<4.25 and s_front:
            idx = random.choice((1,2,3,4,4,5))
        mat = woods[idx]
        out = U(.095,.114)
        intervals = [(low+.009,top0,top1)]
        if s_front and x0<3.30 and x1> -3.30:
            intervals = [(low+.009,5.944,5.944),(7.356,top0,top1)]
        for z,t0,t1 in intervals:
            if min(t0,t1)>z:
                prism('Gable | weathered larch fins',mat,
                      [(x0,z),(x1,z),(x1,t1),(x0,t0)],(.006,out),1,.003,False)

gable(True)
section = '07 | Loft display room'
# A sealed shallow room, with real sill, ceiling and return walls.
bounds('Loft | oak floor',beam,-3.35,3.35,-1.065,-.025,5.895,5.95,.004)
bounds('Loft | plaster ceiling',room,-3.35,3.35,-1.065,-.025,7.35,7.408,.005)
for x in (-3.325,3.325):
    box('Loft | plaster cheeks',room,(x,-.55,6.65),(.05,1.03,1.4),.004)
bounds('Loft | back substrate',room,-3.35,3.35,-1.11,-1.045,5.91,7.39,.004)
for i in range(42):
    x = -3.27+i*.159
    box('Loft | back wall lining',random.choice(woods[:5]),(x,-1.026,6.65),
        (.153,.043,1.4),.002,2,False)
mitre_frame('Loft | thermally broken steel',black,-3.3,3.3,5.95,7.35,-.23,.145,.072)
glazing('GLASS_LOFT',-3.228,3.228,6.022,7.278,-.028,6,.043)
bounds('Loft | deep oak display shelf',beam,-3.22,3.22,-1.018,-.336,6.181,6.235,.008)
for x in (-2.74,-1.15,1.15,2.74):
    diagonal('Loft | shelf knee',iron,(x,-.997,5.966),(x,-.46,6.174),.032,.032)
for i,x in enumerate((-1.4,-1.07,-.74,.26,.59,.92)):
    c = amber if i in (1,2,4) else boot
    box('Loft | boot outsole',rubber,(x,-.59,6.264),(.218,.376,.055),.014)
    box('Loft | injection moulded foot',c,(x,-.599,6.338),(.204,.332,.135),.032)
    box('Loft | ski boot cuff',c,(x,-.685,6.485),(.207,.211,.245),.033)
    rod('Loft | boot liner',rubber,(x,-.685,6.59),(x,-.685,6.634),.093,14,lip=.006)
    for z in (6.412,6.506,6.566):
        box('Loft | buckle straps',iron,(x,-.567,z),(.208,.025,.024),.004,0,False)
        box('Loft | ratchet tabs',inox,(x+.045,-.548,z),(.047,.019,.027),.003)
for i,x in enumerate((-2.19,-1.84,-.255,1.49,1.89)):
    ball('Loft | helmets',wool[i%4],(x,-.59,6.375),(.163,.184,.147),14,7)
    box('Loft | helmet brow',rubber,(x,-.445,6.342),(.239,.078,.055),.014)
for i,x in enumerate((-.94,.94)):
    rod('Loft | textile pendant flex',black,(x,-.52,6.974),(x,-.52,7.36),.006,8)
    rod('Loft | spun brass socket',brass,(x,-.52,6.945),(x,-.52,7.029),.036,14,lip=.004)
    ball('LAMP_LOFT_PENDANT_%d'%i,opal,(x,-.52,6.837),(.142,.142,.148),20,10)
curtain('Loft | gathered linen',-3.236,-1.665,-.238,6.018,7.306,12)
rod('Loft | curtain pole',inox,(-3.245,-.238,7.303),(3.245,-.238,7.303),.012,12)

# Sliding shutters sit in front of the outer thirds, leaving a central view.
for z in (5.874,7.437):
    box('Loft | sliding shutter track',black,(0,.187,z),(7.62,.086,.068),.005,0,False)
    box('Loft | running rail',zinc,(0,.239,z),(7.55,.019,.017),.003,0,False)
for s in (-1,1):
    cx = 2.23*s
    for x in (cx-1.038,cx+1.038):
        box('Loft | shutter stiles',black,(x,.271,6.65),(.036,.075,1.483),.004,2,False)
        for z in (5.875,7.436):
            rod('Loft | track wheel',iron,(x,.221,z),(x,.286,z),.043,14,lip=.004)
            bolt(x,.286,z,.017)
    for z in (5.935,7.365):
        box('Loft | shutter rails',iron,(cx,.275,z),(2.109,.079,.047),.004,0,False)
    for j in range(23):
        x = cx+(j-11)*.089
        box('Loft | sliding larch blades',random.choice(woods[2:7]),(x,.308,6.65),
            (.061,.064,1.401),.003,2,False)

# ---------------------------------------------------------------------------
# Side elevations and ten independent shallow display bays
# ---------------------------------------------------------------------------
for s in (-1,1):
    section = ('08 | West elevation' if s<0 else '09 | East elevation')
    side(s)
    windows = [(-2.79,1.01),(.01,1.01),(-2.72,3.45),(.65,3.45),(4.09,3.45)]
    if s>0:
        windows[1] = (-.03,1.01)
    holes = [(x-.45,x+.45,z,z+1.30) for x,z in windows]
    if s<0:
        holes.append((3.77,5.03,.015,2.302))
    wall_with_holes('Side | mineral render',plaster,-4.31,6.03,-.14,3.0,-.425,0,holes)
    wall_with_holes('Side | insulated timber wall',shadow,-4.31,6.09,3.0,5.65,-.425,0,holes)
    plinth(-4.62,6.37,[(3.77,5.03)] if s<0 else [])
    box('Side | horizontal transition flashing',black,(.875,.055,3.014),(11.05,.11,.052),.004,0,False)
    for i in range(76):
        x0 = -4.65+i*11.05/76+.003
        x1 = x0+11.05/76-.006
        spans = [(3.044,5.647)]
        if any(x0<x+.46 and x1>x-.46 for x,z in windows if z>3):
            spans = [(3.044,3.44),(4.76,5.647)]
        for a,b in spans:
            bounds('Side | vertical boarding',random.choice(woods[2:8]),
                   x0,x1,.002,.049,a,b,.002,2,False)
            bounds('Side | raised cover battens',random.choice(woods[3:8]),
                   x0-.012,x0+.015,.047,.078,a,b,.0025,2,False)
    for idx,(x,z) in enumerate(windows):
        tag = ('WEST' if s<0 else 'EAST')+'_%02d'%idx
        mitre_frame('Side | window profiles',black,x-.45,x+.45,z,z+1.3,-.084,.116,.059)
        glazing('GLASS_SIDE_'+tag,x-.391,x+.391,z+.059,z+1.241,.043,1)
        bounds('Side | room back',room,x-.454,x+.454,-.411,-.365,z,z+1.3,.003)
        for xx in (x-.434,x+.434):
            box('Side | window return',room,(xx,-.165,z+.65),(.032,.42,1.30),.002)
        for zz in (z+.023,z+1.278):
            box('Side | oak reveal',beam,(x,-.166,zz),(.87,.425,.045),.003)
        bounds('Side | deep interior sill',beam,x-.41,x+.41,-.362,.025,z+.046,z+.098,.006)
        bounds('Side | exterior sill',zinc,x-.495,x+.495,.015,.198,z-.024,z+.012,.004)
        bounds('Side | drip fold',iron,x-.495,x+.495,.178,.199,z-.053,z-.011,.003)
        curtain('Side | folded half curtains',x-.403,x-.097,-.118,z+.101,z+1.244,4)
        rod('Side | curtain rod',iron,(x-.415,-.131,z+1.235),(x+.415,-.131,z+1.235),.01,8)
        for k in range(3):
            box('Side | folded knitwear',wool[(idx+k)%4],
                (x+.137+U(-.018,.018),-.204,z+.137+k*.079),
                (.344-k*.017,.241,.079),.017)
        if idx in (0,3):
            drift('SNOW_SIDE_SILL_'+tag,x-.46,x+.46,.083,.206,z+.012,.033,8,3)

    # Copper rainwater system; tangent bends connect gutter, offsets and shoe.
    xp = 5.81
    tube('Rainwater | copper downpipe',copper,[(xp,1.016,5.146),(xp,1.016,4.968),
         (xp,.164,4.629),(xp,.164,.34),(xp,.164,.205),(xp,.46,.119)],
         .053,.12,18,6)
    for z in (.53,2.13,3.78,4.47):
        rod('Rainwater | clamping bands',iron,(xp,.164,z-.025),(xp,.164,z+.025),.062,16,lip=.003)
        box('Rainwater | wall clips',iron,(xp,.075,z),(.044,.145,.039),.004)
        bolt(xp,.229,z,.012)
    for z in (1.43,3.21,4.54):
        rod('Rainwater | swaged joints',copper,(xp,.164,z-.032),(xp,.164,z+.032),.058,16,lip=.004)
    rod('Rainwater | ice tongue',ice,(xp,.44,.12),(xp+.015,.525,.008),.049,14,.009)
    tube('Rainwater | half-round gutter',copper,[(-6.49,1.015,5.158),(7.03,1.015,5.158)],
         .072,.085,18,4)
    for y in (-5.91,-3.35,-.81,1.74,4.28,6.62):
        diagonal('Rainwater | gutter straps',iron,(y,.86,5.239),(y,1.016,5.158),.025,.034)

# ---------------------------------------------------------------------------
# West workshop and outdoor bench
# ---------------------------------------------------------------------------
section = '10 | Workshop and bench'
side(-1)
mitre_frame('Workshop | steel casing',black,3.77,5.03,.015,2.302,-.33,.086,.068)
bounds('Workshop | insulated lower leaf',shadow,3.841,4.959,-.19,.033,.085,1.654,.004)
bounds('Workshop | insulated upper leaf',shadow,3.841,4.959,-.19,.033,1.994,2.234,.004)
for i in range(11):
    x = 3.85+i*.101
    for z0,z1 in ((.095,1.644),(2.004,2.224)):
        bounds('Workshop | vertical larch leaf',random.choice(woods[:5]),
               x,x+.095,.022,.073,z0,z1,.003,2,False)
for z in (1.661,1.987):
    box('Workshop | glazing rail',black,(4.4,.038,z),(1.12,.104,.04),.004)
glazing('GLASS_WORKSHOP',3.841,4.959,1.681,1.967,.014,4,.029,False)
for x in (3.854,4.946):
    box('Workshop | leaf stile',black,(x,.056,1.161),(.03,.061,2.138),.003,2,False)
box('Workshop | lock plate',iron,(4.808,.091,1.031),(.079,.03,.263),.005)
tube('Workshop | return lever',inox,[(4.808,.091,1.078),(4.808,.197,1.078),
     (4.656,.197,1.078),(4.656,.17,1.078)],.013,.026,12,4)
for z in (.32,1.15,2.008):
    rod('Workshop | barrel hinges',iron,(3.846,.089,z),(3.846,.089,z+.113),.019,14,lip=.003)

for x in (1.23,3.061):
    for y in (.215,.603):
        box('Bench | square steel legs',black,(x,y,.236),(.064,.064,.446),.005)
        box('Bench | rubber glides',rubber,(x,y,.018),(.079,.079,.036),.004)
    box('Bench | frame crossrail',iron,(x,.406,.409),(.073,.542,.072),.005)
    prism('Bench | folded gusset',black,[(.194,.274),(.194,.409),(.337,.409)],
          (x-.039,x+.039),0,.005)
for y in (.273,.537):
    box('Bench | thick larch seat',beam,(2.144,y,.492),(2.325,.25,.108),.014)
    for x in (1.23,3.061):
        rod('Bench | flush fixings',inox,(x,y,.542),(x,y,.548),.013,10)
box('Bench | stretcher',iron,(2.145,.412,.245),(1.85,.043,.051),.004)
box('Workshop | hook rail',black,(2.14,.087,1.879),(2.298,.105,.124),.006)
for i in range(6):
    x = 1.197+i*.377
    tube('Workshop | six coat hooks',inox,[(x,.13,1.882),(x,.275,1.808),
         (x,.345,1.808),(x,.345,1.913)],.012,.037,10,4)
    rod('Workshop | hook boss',iron,(x,.13,1.882),(x,.158,1.882),.033,12)

# ---------------------------------------------------------------------------
# East firewood store: split polygonal sections with independent bark faces
# ---------------------------------------------------------------------------
section = '11 | Firewood store'
side(1)
for x in (2.286,4.534):
    for y in (.121,.831):
        box('Store | galvanised uprights',iron,(x,y,.843),(.063,.063,1.686),.004,2,False)
        box('Store | foot plates',zinc,(x,y,.025),(.141,.14,.05),.006)
    for z in (.152,.793,1.446):
        box('Store | end rails',iron,(x,.477,z),(.052,.762,.044),.003,1,False)
for y in (.211,.739):
    box('Store | dry base stringers',beam,(3.41,y,.113),(2.27,.114,.136),.007)
roofrot = Matrix.Rotation(-.11,3,'X')
box('Store | larch roof deck',beam,(3.41,.515,1.787),(2.53,1.09,.085),.007,0,True,roofrot)
box('Store | folded zinc cap',zinc,(3.41,.515,1.842),(2.57,1.13,.029),.004,0,True,roofrot)
def store_snow(i,j,u,v,layer):
    x,y = 2.125+2.57*u,-.04+1.12*v
    e = min(1,4*sin(pi*u)**.5,3*sin(pi*v)**.5)
    return (x,y,1.858-.11*(y-.515)+(0 if layer else .004+e*(.073+.017*sin(7*x+3*y))))
grid_surface('SNOW_WOODSTORE',snow,16,5,store_snow)

def log_piece(x,z,rad,length,angle):
    n = random.choice((5,6,7))
    pts = []
    for i in range(n):
        a = angle+2*pi*i/n
        r = rad*U(.84,1.07)
        pts.append((x+r*cos(a),z+r*sin(a)))
    # Ring faces are assigned independently: dark bark and pale split grain.
    y0,y1 = .102,.102+length
    vs = [world((a,d,b)) for d in (y0,y1) for a,b in pts]
    # Add boundary faces with explicit winding for each local orientation.
    flip = frame.to_3x3().determinant()<0
    def part(name,mat,f):
        if flip:
            f = list(reversed(f))
        batch(name,mat).raw(vs,[f])
    part('Store | sawn spruce end grain',end,list(range(n)))
    part('Store | sawn spruce end grain',end,list(reversed(range(n,2*n))))
    for i in range(n):
        j = (i+1)%n
        mat = bark if i in (0,1,n-1) else random.choice((woods[2],woods[4],end))
        part('Store | bark and split facets',mat,[i,i+n,j+n,j])
for row in range(9):
    for i in range(13):
        x = 2.401+i*.166+(row%2)*.038
        z = .263+row*.148
        if x>4.442:
            continue
        log_piece(x+U(-.008,.008),z+U(-.007,.007),U(.084,.098),U(.65,.755),U(0,2*pi))

# ---------------------------------------------------------------------------
# Rear elevation
# ---------------------------------------------------------------------------
section = '12 | Service elevation'
back()
wall_with_holes('Rear | insulated larch wall',shadow,-8.75,8.75,-.14,3.0,-.37,0,
                [(-5.24,-3.93,.018,2.346)])
plinth(-8.73,8.73,[(-5.24,-3.93)])
for i in range(122):
    x = -8.75+i*17.5/122
    z0 = 2.35 if x< -3.93 and x+.143> -5.24 else .51
    bounds('Rear | vertical shiplap',random.choice(woods[2:8]),
           x+.004,x+17.5/122-.004,.001,.063,z0,3.0,.003,2,False)
gable(False)
mitre_frame('Service | steel frame',black,-5.24,-3.93,.018,2.346,-.285,.119,.073)
bounds('Service | door slab',iron,-5.167,-4.003,-.202,.077,.091,2.273,.01)
for i in range(10):
    x = -5.154+i*.114
    bounds('Service | larch door face',random.choice(woods[2:6]),
           x,x+.108,.071,.107,.11,2.254,.003,2,False)
box('Service | lock case',black,(-4.149,.13,1.041),(.088,.044,.316),.007)
tube('Service | lever',inox,[(-4.149,.132,1.094),(-4.149,.236,1.094),
     (-4.323,.236,1.094)],.014,.031,12,4)
box('Service | wall light mount',iron,(-4.585,.114,2.617),(.32,.105,.197),.008)
box('LAMP_SERVICE',opal,(-4.585,.193,2.606),(.272,.08,.134),.017)
box('Service | light hood',black,(-4.585,.181,2.701),(.369,.24,.049),.007)
box('Service | vent recess',rubber,(.71,.074,2.116),(1.312,.073,.83),.008)
mitre_frame('Service | vent frame',iron,.045,1.375,1.695,2.537,.066,.149,.043)
for i in range(12):
    box('Service | weather louvres',zinc,(.71,.143,1.756+i*.064),
        (1.234,.106,.025),.003,0,False,Matrix.Rotation(.38,3,'X'))
box('Service | distribution enclosure',zinc,(5.548,.19,1.426),(1.027,.28,1.21),.017)
box('Service | cabinet gasket',rubber,(5.548,.34,1.426),(.963,.031,1.146),.008)
box('Service | folded cabinet door',iron,(5.548,.362,1.426),(.944,.035,1.13),.009)
box('Service | cabinet drip hood',zinc,(5.548,.214,2.061),(1.102,.385,.062),.007)
for z in (1.012,1.83):
    rod('Service | cabinet hinge',inox,(5.085,.386,z),(5.085,.386,z+.107),.019,12,lip=.002)
bolt(5.907,.382,1.426,.029)
for x in (5.34,5.62,5.801):
    tube('Service | cable conduit',zinc,[(x,.198,.849),(x,.198,.51),(x,.103,.418),
         (x,.103,.026)],.023,.057,12,4)

# ---------------------------------------------------------------------------
# Roof structure. Sloping coordinates use X along the roof and Z normal to it.
# ---------------------------------------------------------------------------
section = '13 | Roof carpentry'
facade()
theta = math.atan(pitch)
ct,st = cos(theta),sin(theta)
for s in (-1,1):
    ang = s*theta
    rot = Matrix.Rotation(ang,3,'Y')
    cx = s*9.75/2
    slope_length = 9.75/ct
    zc = roofz(cx)
    box('Roof | insulated deck',shadow,(cx,.275,zc-.087),
        (slope_length,13.65,.169),.008,1,True,rot)
    # Longitudinal soffit boards cover the entire underside.
    for i in range(30):
        d = (i+.5)*9.75/30
        x = s*d
        z = roofz(x)-.177
        box('Roof | larch soffit',random.choice((beamY,beamY,woods[3])),
            (x,.275,z),(9.75/30/ct-.004,13.64,.041),.002,1,False,rot)
    for j,y in enumerate((-6.42,-5.53,-4.62,-3.71,-2.8,-1.89,-.98,-.07,
                          .84,1.75,2.66,3.57,4.48,5.39,6.30,6.94)):
        box('Roof | glulam rafters 160 x 340',beam,
            (cx,y,zc-.348),(slope_length-.025,.16,.34),.008,0,False,rot)
    for d in (.17,3.96,7.96):
        x = s*d
        if s<0 and d<.2:
            continue
        box('Roof | projecting purlins',beamY,(x,.267,roofz(x)-.553),
            (.205,13.653,.28),.008,1,False)
        for y in (-6.571,7.105):
            box('Roof | exposed purlin end grain',end,(x,y,roofz(x)-.553),
                (.195,.014,.267),.003)
    for y in (-6.535,7.085):
        box('Roof | black verge web',black,(cx,y,zc-.092),
            (slope_length+.026,.075,.253),.005,0,False,rot)
        box('Roof | folded weather edge',iron,(cx,y,zc+.018),
            (slope_length+.045,.116,.047),.005,0,False,rot)
        if y<0:
            box('Roof | verge light recess',black,(cx,y+.038,zc-.229),
                (slope_length-.10,.061,.048),.004,0,False,rot)
            box('LAMP_VERGE_'+('WEST' if s<0 else 'EAST'),led,
                (cx,y+.044,zc-.255),(slope_length-.129,.023,.012),.002,0,False,rot)
    box('Roof | standing eave fascia',black,(s*9.729,.275,roofz(9.75)-.085),
        (.082,13.695,.247),.006,1,False)
    for y in (-5.84,-3.58,-1.32,.94,3.2,5.46,6.68):
        x = s*9.04
        zz = roofz(x)
        box('Roof | snow stop cleats',iron,(x,y,zz+.263),(.092,.076,.558),.005,2,False)
        diagonal('Roof | guard braces',iron,(x,y,zz+.47),(x-s*.286,y,zz+.154),.035,.039)
    for h in (.464,.595):
        rod('Roof | tubular snow rails',zinc,(s*9.04,-6.449,roofz(9.04)+h),
            (s*9.04,7.004,roofz(9.04)+h),.024,14,lip=.003)

# ---------------------------------------------------------------------------
# Continuous displaced roof blanket with three genuine openings.
# Adaptive coordinate knots make skylight and chimney curbs line up exactly.
# ---------------------------------------------------------------------------
section = '14 | Roof snow and penetrations'
facade()
xs = sorted(set([round(-9.91+i*19.82/52,6) for i in range(53)]
                +[-9.86,-9.76,-9.59,-5.89,-4.49,-.18,0,.18,1.51,2.25,4.49,5.89,
                  9.59,9.76,9.86]))
ys = sorted(set([round(-6.711+i*13.976/30,6) for i in range(31)]
                +[-6.659,-6.55,-6.39,-2.83,-1.04,2.32,3.08,6.96,7.109,7.209]))
apertures = [(-5.89,-4.49,-2.83,-1.04),(4.49,5.89,-2.83,-1.04),(1.51,2.25,2.32,3.08)]
def cut(i,j):
    x = (xs[i]+xs[i+1])/2
    y = (ys[j]+ys[j+1])/2
    return any(a<x<b and c<y<d for a,b,c,d in apertures)
def roof_snow(i,j,u,v,layer):
    x,y = xs[i],ys[j]
    edge = min(9.91-abs(x),y+6.711,7.265-y)
    edge = max(0,edge)
    e = min(1,edge/.31)
    e = sqrt(max(0,1-(1-e)**2))
    wave = .033*sin(y*1.54+x*.77)+.018*cos(x*2.27-y*.65)+.013*sin(3.64*y+x*1.61)
    thick = .427-.161*math.exp(-(x/.95)**2)+wave
    for a,b,c,d in apertures:
        dist = math.hypot(max(a-x,0,x-b),max(c-y,0,y-d))
        thick += .065*math.exp(-dist*dist/.17)
    xw = x+.026*sin(y*2.4+x)*max(0,1-edge/.33)
    yw = y+.036*cos(x*1.9+y)*max(0,1-edge/.33)
    floor = roofz(xw)
    if layer:
        z = floor-.018+.078*(1-e)
    else:
        z = floor+.077+e*(thick-.077)
    return (xw,yw,z)
grid_surface('SNOW_ROOF',snow,len(xs)-1,len(ys)-1,roof_snow,holes=cut)

for s in (-1,1):
    x = 5.19*s
    y = -1.935
    z = roofz(x)
    rot = Matrix.Rotation(s*theta,3,'Y')
    def sloped(name,mat,offset,dims,b=.005):
        centre = V((x,y,z))+rot@V(offset)
        box(name,mat,centre,dims,b,1,True,rot)
    width = 1.40/ct
    sloped('Rooflight | insulated curb',black,(0,0,.198),(width+.075,1.86,.421),.008)
    sloped('Rooflight | zinc apron',zinc,(0,0,.421),(width+.141,1.93,.078),.007)
    sloped('Rooflight | recessed gasket',rubber,(0,0,.471),(width-.024,1.767,.034),.005)
    sloped('GLASS_ROOFLIGHT_'+('WEST' if s<0 else 'EAST'),glass,
           (0,0,.499),(width-.141,1.651,.024),.003)
    for sign in (-1,1):
        sloped('Rooflight | pressure cap',black,(sign*(width/2-.045),0,.51),
               (.086,1.812,.076))
        sloped('Rooflight | pressure cap',black,(0,sign*.862,.51),
               (width-.10,.086,.076))
    sloped('Rooflight | central glazing bar',iron,(0,0,.518),(.043,1.693,.043),.004)

bounds('Chimney | rendered stack',plaster,1.515,2.245,2.325,3.075,8.008,10.497,.021)
bounds('Chimney | lead flashing',zinc,1.465,2.295,2.277,3.123,9.056,9.264,.012)
bounds('Chimney | weathering course',stone[1],1.444,2.316,2.252,3.148,10.453,10.566,.014)
bounds('Chimney | flue throat',black,1.549,2.211,2.35,3.05,10.548,10.652,.009)
for x in (1.567,2.193):
    for y in (2.372,3.028):
        box('Chimney | cowl posts',iron,(x,y,10.738),(.045,.045,.313),.004)
bounds('Chimney | folded cowl',black,1.392,2.368,2.207,3.193,10.871,10.947,.012)
drift('SNOW_CHIMNEY',1.376,2.385,2.191,3.209,10.945,.099,9,7)

# ---------------------------------------------------------------------------
# Triangle budget management. The compact secondary-detail meshes use
# longitudinal arris bevels. If necessary, reduce only hidden/secondary
# coplanar chamfer strips, preserving all silhouettes and named components.
# ---------------------------------------------------------------------------
all_batches = list(batches.values())+special

def tri_count():
    return sum(a.tris for a in all_batches)

# Merge adjacent coplanar faces in selected secondary batches using BMesh.
# No evaluated modifiers, external data, or context-dependent object commands.
import bmesh

def compact(a,angle):
    if not a.faces:
        return
    me = bpy.data.meshes.new('Temporary topology')
    me.from_pydata(a.verts,[],a.faces)
    me.update()
    bm = bmesh.new()
    bm.from_mesh(me)
    bm.normal_update()
    bmesh.ops.dissolve_limit(bm,angle_limit=angle,use_dissolve_boundaries=False,
                             verts=list(bm.verts),edges=list(bm.edges),
                             delimit={'NORMAL'})
    bm.normal_update()
    bm.verts.ensure_lookup_table()
    bm.verts.index_update()
    vs = [tuple(v.co) for v in bm.verts]
    fs = [tuple(v.index for v in f.verts) for f in bm.faces]
    ns = [tuple(f.normal) for f in bm.faces for v in f.verts]
    count = sum(len(f)-2 for f in fs)
    if count<a.tris:
        a.verts,a.faces,a.normals,a.tris = vs,fs,ns,count
    bm.free()
    bpy.data.meshes.remove(me)

# Remove redundant interior cap triangulation only if the budget needs it.
if tri_count()>159500:
    for a in sorted(batches.values(),key=lambda a:-a.tris):
        if tri_count()<=159500:
            break
        if any(k in a.name for k in ('backing','insulated','substrate','return',
                                      'mortar','soffit','lining','battens','shiplap')):
            compact(a,.012)

# A deterministic fallback for unexpectedly high mesh totals: simplify only
# secondary closed bevel strips, never glazing, luminaires or snow.
def reduce_secondary(a):
    # Rebuild selected disconnected solids with a smaller cross-section.
    # Only components with the exact 16-vertex longitudinal bevel signature
    # are eligible; their bounds and smooth silhouette normals are retained.
    if len(a.verts)%16 or len(a.faces)%10:
        return
    groups = len(a.verts)//16
    if len(a.faces)!=groups*10:
        return
    oldv,oldf = a.verts,a.faces
    new = Batch(a.name,a.mat,a.group)
    for k in range(groups):
        verts = [V(p) for p in oldv[k*16:k*16+16]]
        q = [sum((verts[i],verts[i+1]),V((0,0,0)))/2 for i in (0,2,4,6,8,10,12,14)]
        faces = [(0,1,2,3),(4,5,6,7),(0,1,5,4),(1,2,6,5),
                 (2,3,7,6),(3,0,4,7)]
        new.add(q,faces)
    if new.tris<a.tris:
        a.verts,a.faces,a.normals,a.tris = new.verts,new.faces,new.normals,new.tris

if tri_count()>159500:
    for term in ('back wall lining','cross battens','soffit','shiplap',
                 'vertical boarding','raised cover battens','weathered larch fins'):
        for a in batches.values():
            if tri_count()<=159500:
                break
            if term in a.name:
                reduce_secondary(a)

# Supplementary construction fittings scale to the remaining triangle budget.
# These are installed only on visible, supported structural members.
section = '15 | Secondary fittings'
facade()
if tri_count()<111000:
    for s in (-1,1):
        for y in (-6.522,7.028):
            for k in range(1,29):
                if tri_count()>112500:
                    break
                x = s*k*.331
                z = roofz(x)-.094
                rod('Verge | stainless fixings',inox,(x,y-.025,z),(x,y+.025,z),.013,12,lip=.002)
if tri_count()<111000:
    front()
    for i in range(174):
        x = -8.70+i*.1003
        for z in (4.241,5.756):
            if tri_count()>112500:
                break
            if z<roofz(x)-.2:
                rod('Gable | dark finishing pins',iron,(x,.089,z),(x,.116,z),.006,8)

all_batches = list(batches.values())+special
total = sum(a.tris for a in all_batches)
print('Building %d mesh objects; %d triangles'%(len(all_batches),total),flush=True)
for a in all_batches:
    a.finish()

# A neutral world, no ground plane or placeholder interior; all luminous
# surfaces remain separately selectable for the game lighting pass.
world_data = bpy.data.worlds.new('Alpine neutral environment')
world_data.use_nodes = True
world_data.node_tree.nodes.get('Background').inputs[0].default_value = (.48,.57,.71,1)
world_data.node_tree.nodes.get('Background').inputs[1].default_value = .45
scene.world = world_data
scene['asset'] = 'LEGACY | contemporary alpine retail envelope'
scene['units'] = 'metres'
scene['street_normal'] = '-Y'
scene['reserved_interior'] = 'X -8.3..8.3 / Y -4.3..4.3 / Z -0.15..3.9'
scene['mesh_triangles'] = total
scene['seed'] = 1450
scene['glass_policy'] = 'One separately named closed optical solid per pane'
scene['snow_policy'] = 'Closed displaced double skins with perimeter returns'
scene.cursor.location = (0,0,0)
bpy.ops.wm.save_as_mainfile(filepath=sys.argv[1],compress=True)
print('Saved:',sys.argv[1],flush=True)
