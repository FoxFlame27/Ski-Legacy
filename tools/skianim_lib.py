# Reads the animator's .glb (Mixamo skeleton, Maya export) with plain Python: nodes, rest pose, clips, FK.
import json, struct, math

def qmul(a, b):
    ax, ay, az, aw = a; bx, by, bz, bw = b
    return (aw*bx + ax*bw + ay*bz - az*by, aw*by - ax*bz + ay*bw + az*bx, aw*bz + ax*by - ay*bx + az*bw, aw*bw - ax*bx - ay*by - az*bz)
def qconj(q): return (-q[0], -q[1], -q[2], q[3])
def qrot(q, v):
    x, y, z = v; qx, qy, qz, qw = q
    tx, ty, tz = 2*(qy*z - qz*y), 2*(qz*x - qx*z), 2*(qx*y - qy*x)
    return (x + qw*tx + qy*tz - qz*ty, y + qw*ty + qz*tx - qx*tz, z + qw*tz + qx*ty - qy*tx)
def qnorm(q):
    l = math.sqrt(sum(c*c for c in q)) or 1
    return tuple(c/l for c in q)
def qslerp(a, b, t):
    d = sum(x*y for x, y in zip(a, b))
    if d < 0: b = tuple(-c for c in b); d = -d
    if d > 0.9995: return qnorm(tuple(x + (y - x)*t for x, y in zip(a, b)))
    th = math.acos(d); s = math.sin(th)
    wa, wb = math.sin((1 - t)*th)/s, math.sin(t*th)/s
    return tuple(wa*x + wb*y for x, y in zip(a, b))
def vadd(a, b): return (a[0]+b[0], a[1]+b[1], a[2]+b[2])
def vsub(a, b): return (a[0]-b[0], a[1]-b[1], a[2]-b[2])
def vscale(a, s): return (a[0]*s, a[1]*s, a[2]*s)
def vlen(a): return math.sqrt(a[0]*a[0] + a[1]*a[1] + a[2]*a[2])
def vnorm(a):
    l = vlen(a) or 1
    return (a[0]/l, a[1]/l, a[2]/l)

class Glb:
    def __init__(self, path):
        f = open(path, 'rb'); f.read(12)
        n, _ = struct.unpack('<II', f.read(8)); self.j = json.loads(f.read(n))
        n2, _ = struct.unpack('<II', f.read(8)); self.bin = f.read(n2)
        j = self.j
        self.names = [x.get('name', '') for x in j['nodes']]
        self.parent = [-1]*len(self.names)
        for i, nd in enumerate(j['nodes']):
            for c in nd.get('children', []): self.parent[c] = i
        self.restT = [tuple(nd.get('translation', (0, 0, 0))) for nd in j['nodes']]
        self.restR = [tuple(nd.get('rotation', (0, 0, 0, 1))) for nd in j['nodes']]
        self.clips = {}
        for a in j.get('animations', []):
            ch = {}
            for c in a['channels']:
                s = a['samplers'][c['sampler']]
                ch[(c['target']['node'], c['target']['path'])] = (self.acc(s['input']), self.acc(s['output']))
            self.clips[a['name']] = ch
    def acc(self, i):
        a = self.j['accessors'][i]; bv = self.j['bufferViews'][a['bufferView']]
        off = bv.get('byteOffset', 0) + a.get('byteOffset', 0)
        c = {'SCALAR': 1, 'VEC3': 3, 'VEC4': 4, 'MAT4': 16}[a['type']]; st = bv.get('byteStride', 4*c)
        out = [struct.unpack_from('<%df' % c, self.bin, off + k*st) for k in range(a['count'])]
        return [o[0] for o in out] if c == 1 else out
    def node(self, name): return self.names.index(name)
    def duration(self, clip): return max(t[-1] for t, _ in self.clips[clip].values())
    def sample(self, clip, t):
        """local (T, R) per node at time t (rest where the clip has no channel)"""
        T = list(self.restT); R = list(self.restR)
        if clip:
            for (nd, path), (times, vals) in self.clips[clip].items():
                if path == 'scale': continue
                if t <= times[0]: v = vals[0]
                elif t >= times[-1]: v = vals[-1]
                else:
                    lo, hi = 0, len(times) - 1
                    while hi - lo > 1:
                        m = (lo + hi)//2
                        if times[m] <= t: lo = m
                        else: hi = m
                    a = (t - times[lo])/max(1e-9, times[hi] - times[lo])
                    v = qslerp(vals[lo], vals[hi], a) if path == 'rotation' else tuple(x + (y - x)*a for x, y in zip(vals[lo], vals[hi]))
                if path == 'rotation': R[nd] = qnorm(v)
                else: T[nd] = v
        return T, R
    def world(self, T, R):
        """world (position, rotation) per node"""
        n = len(self.names); P = [None]*n; Q = [None]*n
        def go(i):
            if P[i] is not None: return
            p = self.parent[i]
            if p < 0: P[i], Q[i] = T[i], R[i]
            else:
                go(p)
                P[i] = vadd(P[p], qrot(Q[p], T[i])); Q[i] = qnorm(qmul(Q[p], R[i]))
        for i in range(n): go(i)
        return P, Q
