#!/usr/bin/env python3
"""You at the wheel, seen through your own eyes: public/models/drive_glove.glb (a slim leather glove closed round the
steering wheel's rim, a left hand; the game mirrors it) and drive_body.glb (the jacket with its arms, the trousers and
boots, the belt across the chest), sculpted by script as fp_glove.py's glove is and with its tools: distance fields
meshed with surface nets, every normal the field's own gradient, so nothing is faceted or split.
The body sits as a driver sits, in metres from the middle of the hips: +X left, +Y up, +Z ahead. Skinned to nine joints
(JOINTS), which player/cabin_driver.cpp moves to each car's wheel and pedals.   python3 tools/gear/driver_body.py"""
import json, math, os, struct, sys
import numpy as np
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import fp_glove as G
from fp_glove import V, cap, ell, smin, smax, mesh, ao, merge, stitches, boxuv, GRAIN

# ------------------------------------------------------------------------------------------------ the glove
def thin_glove():
    G.YS = [0.0315, 0.0105, -0.0105, -0.0300]; G.RS = [0.0104, 0.0109, 0.0106, 0.0094]
    F = []
    for f, (y, r) in enumerate(zip(G.YS, G.RS)):
        k = [0.99, 1.03, 1.0, 0.93][f]; sl = [0.0, 0.002, 0.0045, 0.007][f]
        F.append([G.around([-16, -10, -12, -18][f], 0.0345 * k, y * 1.05), G.around([52, 56, 55, 50][f], 0.0385 * k, y + sl * 0.25),
                  G.around([126, 130, 130, 126][f], 0.0310 * k, y * 0.97 + sl * 0.7), G.around([196, 201, 202, 199][f], 0.0275, y * 0.92 + sl * 1.1)])
    G.FINGERS = F
    # the thumb hooked over the rim's near side, lying up along it
    G.THUMB = [V(0.002, 0.020, -0.054), V(-0.0130, 0.0350, -0.0385), V(-0.0255, 0.0480, -0.0190), V(-0.0275, 0.0580, 0.0030)]
def glove(p):
    d = None
    for f in range(4):
        q = G.finger(p, f); d = q if d is None else smin(d, q, 0.0022)
    hand = None
    for f in range(4):
        q = cap(p, G.WRIST + V(0, G.YS[f] * 0.50, 0.004), G.FINGERS[f][0], 0.0190, 0.0122); hand = q if hand is None else smin(hand, q, 0.012)
    hand = smin(hand, ell(p, V(-0.004, -0.018, -0.047), V(0.017, 0.022, 0.032)), 0.012)
    hand = smin(hand, ell(p, V(-0.006, 0.018, -0.044), V(0.019, 0.022, 0.029)), 0.012)
    d = smin(d, hand, 0.006)
    T = G.THUMB
    t = cap(p, T[0], T[1], 0.0165, 0.0130); t = smin(t, cap(p, T[1], T[2], 0.0128, 0.0112), 0.004); t = smin(t, cap(p, T[2], T[3], 0.0110, 0.0090), 0.003)
    t = smin(t, ell(p, T[2] * 0.45 + T[3] * 0.55 + V(-0.0012, 0, -0.001), V(0.0098, 0.0130, 0.0118)), 0.004)
    d = smin(d, smax(t, p[:, 2] + 0.028, 0.006), 0.012); d = smin(d, t, 0.003)
    # the wrist and the glove's short cuff
    A = G.WRIST + V(0, 0.002, 0.014); B = G.WRIST + G.ARM * 0.030
    d = smin(d, cap(p, A, B, 0.0268, 0.0258), 0.014)
    s = (p - G.WRIST) @ -G.ARM; rad = np.linalg.norm((p - G.WRIST) + s[:, None] * G.ARM, axis=1)
    d = smax(d, -s - 0.036, 0.004)
    # the band round the wrist
    d = d - 0.0016 * np.exp(-(((s + 0.016) / 0.010) ** 4))
    d = d + 0.0010 * np.exp(-(((s + 0.0015) / 0.0022) ** 2))
    d = smax(d, -(np.hypot(p[:, 0], p[:, 2]) - 0.0168), 0.002)   # (the rim runs through)
    # soft leather: creases across the back towards the wrist, three darts sewn into it
    d += 0.0007 * np.sin(s * 360 + 5 * np.sin(p[:, 1] * 60)) * np.exp(-((s - 0.014) / 0.020) ** 2)
    for k in (-0.0205, 0.0, 0.0205):
        g = np.abs(p[:, 1] - k * (0.75 + 0.25 * np.clip((p[:, 2] + 0.06) / 0.05, 0, 1)))
        m = np.exp(-(g / 0.0016) ** 2) * np.clip((p[:, 2] + 0.058) / 0.010, 0, 1) * np.clip((-0.006 - p[:, 2]) / 0.008, 0, 1) * (p[:, 0] > 0.012)
        d += 0.0011 * m
    d += 0.00025 * np.sin(p[:, 0] * 240 + 1.3) * np.sin(p[:, 1] * 210) * np.sin(p[:, 2] * 260 + 0.7)
    return d

# ------------------------------------------------------------------------------------------------ the body
R0 = 0.42                                              # the lean of the back
UP = V(0, math.cos(R0), -math.sin(R0)); FW = V(0, math.sin(R0), math.cos(R0))
SH = [V(s * 0.183, 0.425, -0.150) for s in (1, -1)]    # shoulder, elbow, wrist, left first
UA, FA = 0.285, 0.262
WR = [V(s * 0.196, 0.265, 0.270) for s in (1, -1)]
def elbow(s, w, sd):
    d = w - s; L = np.linalg.norm(d); d = d / L; c = (UA * UA + L * L - FA * FA) / (2 * UA * L); h = math.sqrt(max(0, 1 - c * c))
    pole = V(sd * 0.55, -1.0, -0.15); pole -= d * (pole @ d); pole /= np.linalg.norm(pole)
    return s + d * (UA * c) + pole * (UA * h)
EL = [elbow(SH[0], WR[0], 1), elbow(SH[1], WR[1], -1)]
HP = [V(s * 0.088, 0.0, 0.0) for s in (1, -1)]
KN = [V(0.165, 0.115, 0.400), V(-0.150, 0.115, 0.400)]
AN = [V(0.150, -0.245, 0.620), V(-0.095, -0.245, 0.640)]
N3 = lambda p, f, s=0: np.sin(p[:, 0] * f + 1.7 * s + 2.1 * np.sin(p[:, 1] * f * 0.63 + s)) * np.sin(p[:, 1] * f * 0.9 + 0.7 * s + 1.6 * np.sin(p[:, 2] * f * 0.71 + 2 * s)) * np.sin(p[:, 2] * f * 1.1 + 1.3 + s)
def limb(p, a, b, ra, rb):
    pa, ba = p - a, b - a; h = np.clip(pa @ ba / (ba @ ba), 0, 1); q = pa - h[:, None] * ba
    return np.linalg.norm(q, axis=1) - (ra + (rb - ra) * h), h, q
def folds(h, q, inner, at, w, n, amp, seed):
    """creases that pinch together on a bend's inner side and fade round the limb"""
    r = np.linalg.norm(q, axis=1) + 1e-6; c = (q @ inner) / r; m = np.exp(-((h - at) / w) ** 2) * (0.25 + 0.75 * np.clip(0.5 + 0.6 * c, 0, 1) ** 1.5)
    ph = (h - at) / w * n * (1 + 0.35 * c) + 0.7 * np.sin(3 * np.arctan2(q @ np.cross(inner, V(0.3, 0.5, 0.8)), q @ inner) + seed) + seed
    s = np.sin(ph * math.pi); return -amp * m * s
def torso(p):
    t = p @ UP; w = p @ FW; x = p[:, 0]
    a = np.interp(t, [-0.10, 0, 0.12, 0.30, 0.42, 0.50, 0.55, 0.60, 0.66], [0.168, 0.170, 0.160, 0.172, 0.168, 0.120, 0.082, 0.070, 0.070])
    b = np.interp(t, [-0.10, 0, 0.12, 0.30, 0.42, 0.50, 0.55, 0.60, 0.66], [0.105, 0.112, 0.116, 0.122, 0.108, 0.086, 0.074, 0.068, 0.068])
    k = (np.abs(x / a) ** 2.4 + np.abs(w / b) ** 2.4) ** (1 / 2.4)
    d = (k - 1) * np.minimum(a, b) * 0.9
    d = smax(d, -t - 0.030, 0.030); return smax(d, t - 0.615, 0.010)
def softbody(p):
    d = torso(p)
    for i in range(2):
        u, h, q = limb(p, SH[i], EL[i], 0.0680, 0.0535); f, h2, q2 = limb(p, EL[i], WR[i], 0.0535, 0.0400)
        inner = (SH[i] + WR[i]) / 2 - EL[i]; inner /= np.linalg.norm(inner)
        u = u + folds(h, q, inner, 0.93, 0.24, 2.6, 0.0055, 0.4 + i) + folds(h, q, V(0, -0.2, 1), 0.10, 0.16, 1.7, 0.0045, 1.9 + i)
        f = f + folds(h2, q2, inner, 0.06, 0.24, 2.6, 0.0055, 1.1 + i) + folds(h2, q2, -inner, 0.90, 0.13, 2.3, 0.0030, 2.3 + i)
        d = smin(d, smin(u, f, 0.022), 0.038)
    return d
def jacket(p):
    d = softbody(p); t = p @ UP; x = p[:, 0]; w = p @ FW
    front = np.clip(w / 0.05, 0, 1)
    # the cloth hangs over the belt in a few long soft folds, pulls from the armpits, never level rings
    d += front * 0.0052 * np.exp(-((t - 0.07) / 0.075) ** 2) * np.sin(t * 118 + 2.2 * np.sin(x * 11 + 0.5) + 1.1)
    for s in (1, -1):
        q = np.stack([x - s * 0.150, t - 0.355], 1); l = np.hypot(q[:, 0], q[:, 1]); a = np.arctan2(q[:, 1], -s * q[:, 0])
        d += front * 0.0042 * np.exp(-((l - 0.055) / 0.060) ** 2) * np.sin(a * 6.5 + 14 * l + s)
    d += 0.0016 * N3(p, 24, 0.5) + 0.0007 * N3(p, 61, 1.5)
    # the zip's placket down the middle, the yoke's seam across the chest, a sleeve pocket's seam
    zipm = np.exp(-(np.abs(x) / 0.011) ** 6) * front * (t > -0.02); d -= 0.0016 * zipm
    d += 0.0016 * np.exp(-(np.abs(np.abs(x) - 0.0140) / 0.0045) ** 2) * front
    y = t - 0.355 - 0.10 * np.abs(x); d += 0.0013 * np.exp(-(y / 0.0050) ** 2) * front * (np.abs(x) > 0.013) * (np.abs(x) < 0.17)
    # the cuffs: open, a hem round them
    for i in range(2):
        a = WR[i] - EL[i]; L = np.linalg.norm(a); a /= L; s = (p - EL[i]) @ a - L; r = np.linalg.norm((p - EL[i]) - ((p - EL[i]) @ a)[:, None] * a, axis=1)
        near = (r < 0.09) & (s > -0.08)
        c = d - 0.0012 * np.exp(-((s + 0.014) / 0.012) ** 4) + 0.0014 * np.exp(-((s + 0.0300) / 0.0055) ** 2)
        c = smax(c, s, 0.005)
        d = np.where(near, c, d)
    return d
def zipteeth(p):
    x = p[:, 0]; t = p @ UP
    return np.maximum(np.abs(jacket(p) - 0.0006) - 0.0013, np.maximum(np.abs(x) - 0.0032, np.maximum(-0.015 - t, np.maximum(t - 0.60, 0.02 - p @ FW))))
def beltbase(p): return smin(softbody(p), pants0(p), 0.045)
def ribbon(line, face, half=0.0232, thick=0.0014, lift=0.0062, n=90):
    """a woven belt: a band with rounded edges laid over the body along a line, taut: its small ups and downs ironed out"""
    line = np.array(line, float); seg = np.linalg.norm(np.diff(line, axis=0), axis=1); cum = np.r_[0, np.cumsum(seg)]; t = np.linspace(0, cum[-1], n)
    C = np.stack([np.interp(t, cum, line[:, k]) for k in range(3)], 1)
    def iron(A, w):
        k = np.exp(-(np.arange(-3 * w, 3 * w + 1) / w) ** 2 / 2); k /= k.sum(); return np.stack([np.convolve(np.pad(A[:, j], 3 * w, mode='reflect', reflect_type='odd'), k, 'valid') for j in range(A.shape[1])], 1)
    C = iron(C, 5); D = np.gradient(C, axis=0); D /= np.linalg.norm(D, axis=1)[:, None]
    for _ in range(3):    # the middle line drops onto the body along `face`
        h = np.full(n, 0.10)
        for _ in range(60): h -= np.clip(beltbase(C + h[:, None] * face), -0.01, 0.01) * 0.9
        C = iron(C + np.maximum(h, -0.05)[:, None] * face, 4)
    N = iron(grad3(C), 6); N -= D * (N * D).sum(1)[:, None]; N /= np.linalg.norm(N, axis=1)[:, None]; S = np.cross(D, N)
    us = np.linspace(-1, 1, 15); H = np.zeros((n, 15))
    for j, u in enumerate(us):
        q = C + S * u * half; h = np.zeros(n)
        for _ in range(30): h -= np.clip(beltbase(q + h[:, None] * N), -0.004, 0.004)
        H[:, j] = h
    H = iron(H, 4); H = np.maximum(H, H.mean(1)[:, None] - 0.004) + lift
    sec = [(u, 1.0) for u in us] + [(1.035, 0.0)] + [(u, -1.0) for u in us[::-1]] + [(-1.035, 0.0)]; m = len(sec); P = np.zeros((n, m, 3))
    for k, (u, s) in enumerate(sec):
        hh = np.array([np.interp(np.clip(u, -1, 1), us, H[i]) for i in range(n)]); P[:, k] = C + S * (u * half) + N[0:n] * (hh + s * thick)[:, None]
    dl = np.gradient(P, axis=0); dc = np.roll(P, -1, 1) - np.roll(P, 1, 1); NN = np.cross(dc, dl); NN /= np.maximum(np.linalg.norm(NN, axis=2, keepdims=True), 1e-9)
    if (NN[:, 7] * N).sum() < 0: NN = -NN
    I = np.arange(n * m).reshape(n, m); a = I[:-1]; b = I[1:]; T = np.concatenate([np.stack([a, np.roll(a, -1, 1), b], -1).reshape(-1, 3), np.stack([np.roll(a, -1, 1), np.roll(b, -1, 1), b], -1).reshape(-1, 3)])
    P = P.reshape(-1, 3); NN = NN.reshape(-1, 3); c = np.einsum('ij,ij->i', np.cross(P[T[:, 1]] - P[T[:, 0]], P[T[:, 2]] - P[T[:, 0]]), NN[T].sum(1)); T[c < 0] = T[c < 0][:, ::-1]
    return P, NN, T
def grad3(P): g = G.grad(beltbase, P, 4e-3); return g / np.linalg.norm(g, axis=1)[:, None]
def belts():
    sh = V(0.125, 0, 0) + UP * 0.50 + FW * 0.02
    chest = ribbon([sh, V(0.060, 0.30, -0.04), V(-0.085, 0.13, 0.04), V(-0.178, 0.045, 0.02)], FW)
    lap = ribbon([V(0.182, 0.030, 0.000), V(0.10, 0.10, 0.075), V(0.0, 0.10, 0.085), V(-0.10, 0.10, 0.075), V(-0.182, 0.030, 0.000)], nz(V(0, 0.80, 0.60)))
    return merge([chest, lap])
nz = lambda v: v / np.linalg.norm(v)
def pants0(p):
    d = ell(p, V(0, 0.000, -0.020), V(0.176, 0.112, 0.135))
    for i in range(2):
        u, h, q = limb(p, HP[i], KN[i], 0.0900, 0.0665); s, h2, q2 = limb(p, KN[i], AN[i], 0.0665, 0.0560)
        d = smin(d, smin(u, s, 0.022), 0.024)
    return d
def pants(p):
    d = ell(p, V(0, 0.000, -0.020), V(0.176, 0.112, 0.135))
    for i in range(2):
        s0 = 1 if i == 0 else -1
        u, h, q = limb(p, HP[i], KN[i], 0.0900, 0.0665); s, h2, q2 = limb(p, KN[i], AN[i], 0.0665, 0.0560)
        top = V(-s0 * 0.35, 0.93, 0.1); back = V(0, -0.6, -0.8)
        u = u + folds(h, q, top, 0.10, 0.20, 2.2, 0.0060, 0.8 + i) + folds(h, q, back, 0.98, 0.20, 2.2, 0.0060, 2.0 + i) + folds(h, q, V(s0 * 0.8, 0.6, 0), 0.52, 0.30, 1.6, 0.0030, 3.1 + i)
        s = s + folds(h2, q2, back, 0.06, 0.22, 2.4, 0.0050, 0.3 + i) + folds(h2, q2, V(0, 0.3, 1), 0.80, 0.20, 2.6, 0.0045, 1.3 + i)
        # the side seam
        a = KN[i] - HP[i]; a = a / np.linalg.norm(a); o = np.cross(a, V(0, 1, 0)); o /= np.linalg.norm(o); r = np.linalg.norm(q, axis=1) + 1e-6
        side = (q @ np.cross(o, a)) / r; u = u + 0.0014 * np.exp(-((side - 0.25) * r / 0.0050) ** 2) * ((q @ o) * s0 > 0)
        d = smin(d, smin(u, s, 0.022), 0.024)
    d += 0.0016 * N3(p, 22, 2.5) + 0.0006 * N3(p, 57, 0.8)
    for i in range(2):
        a = AN[i] - KN[i]; L = np.linalg.norm(a); a /= L; d = np.where(np.abs(p[:, 0] - AN[i][0]) < 0.12, smax(d, (p - AN[i]) @ a + 0.030, 0.004), d)
    return smax(d, p @ UP - 0.12, 0.02)
def boot(i):
    A = AN[i]; f = V(0.10 if i == 0 else -0.10, -0.10, 1.0); f /= np.linalg.norm(f)
    u = V(0, 1, 0) - f * f[1]; u /= np.linalg.norm(u); s = np.cross(u, f)
    def g(p):
        q = p - A; x, y, z = q @ s, q @ u, q @ f
        shaft = cap(p, A + V(0, 0.05, -0.030), A + u * -0.015, 0.0500, 0.0440)
        foot = smin(cap(p, A + u * -0.035 + f * -0.030, A + u * -0.045 + f * 0.060, 0.0370, 0.0360), cap(p, A + u * -0.045 + f * 0.060, A + u * -0.055 + f * 0.140, 0.0365, 0.0300), 0.02)
        d = smin(shaft, foot, 0.03); d = smax(d, -y - 0.078, 0.004)
        sole = smax(smax(np.abs(y + 0.079) - 0.011, np.hypot(np.maximum(np.abs(z - 0.045) - 0.070, 0), x * 1.15) - 0.046, 0.004), -1, 0.001)
        d = np.minimum(smin(d, sole, 0.0015), sole)
        d += 0.0010 * np.sin(z * 300) * np.exp(-(((z - 0.055) / 0.03) ** 2)) * (y > -0.05)
        return d
    return g

JOINTS = [('body', -1, V(0, 0, 0))]
for i, s in enumerate('LR'): JOINTS += [(f'arm{s}', 0, SH[i]), (f'fore{s}', 1 + 2 * i, EL[i])]
for i, s in enumerate('LR'): JOINTS += [(f'thigh{s}', 0, HP[i]), (f'shin{s}', 5 + 2 * i, KN[i])]
sm = lambda a, b, x: (lambda t: t * t * (3 - 2 * t))(np.clip((x - a) / (b - a), 0, 1))
def weights(P, kind):
    W = np.zeros((len(P), len(JOINTS)))
    if kind in ('jacket', 'zip', 'belt'):
        W[:, 0] = 1
        if kind == 'jacket':
            for i in range(2):
                sd = 1 if i == 0 else -1
                du = cap(P, SH[i], EL[i], 0.06, 0.05); df = cap(P, EL[i], WR[i], 0.05, 0.04); arm = np.minimum(du, df); tr = torso(P)
                out = V(sd * 0.75, -0.25, 0.60); out /= np.linalg.norm(out)
                k = sm(-0.10, 0.16, (P - SH[i]) @ out) * sm(0.12, -0.12, arm - tr) * sm(0, 0.10, P[:, 0] * sd)   # (wide: the cloth never folds over at the front of the shoulder)
                b = EL[i]; bis = (WR[i] - b) / FA - (SH[i] - b) / UA; bis /= np.linalg.norm(bis); f = sm(-0.055, 0.055, (P - b) @ bis)
                W[:, 0] -= k; W[:, 1 + 2 * i] = k * (1 - f); W[:, 2 + 2 * i] = k * f
    else:
        W[:, 0] = 1
        for i in range(2):
            sd = 1 if i == 0 else -1; ax = KN[i] - HP[i]; ax /= np.linalg.norm(ax)
            k = sm(-0.02, 0.13, (P - HP[i]) @ ax) * (sm(-0.018, 0.018, P[:, 0] * sd) if True else 1)
            b = KN[i]; bis = (AN[i] - b) / np.linalg.norm(AN[i] - b) + ax; bis /= np.linalg.norm(bis); f = sm(-0.06, 0.06, (P - b) @ bis)
            W[:, 0] -= k; W[:, 5 + 2 * i] = k * (1 - f); W[:, 6 + 2 * i] = k * f
    W = np.clip(W, 0, 1); W /= W.sum(1, keepdims=True)
    o = np.argsort(-W, 1)[:, :4]; w = np.take_along_axis(W, o, 1); w /= w.sum(1, keepdims=True); return o.astype('<u2'), w.astype('<f4')

def write_skinned(name, parts):
    bin_, views, acc, prims, mats, tris = b'', [], [], [], [], 0
    def put(a, target, typ, ct, mm=False, norm=False):
        nonlocal bin_
        bin_ += b'\0' * (-len(bin_) % 4); v = {'buffer': 0, 'byteOffset': len(bin_), 'byteLength': a.nbytes}
        if target: v['target'] = target
        views.append(v); bin_ += a.tobytes(); d = {'bufferView': len(views) - 1, 'componentType': ct, 'count': len(a) if typ != 'SCALAR' else a.size, 'type': typ}
        if mm: d['min'] = a.min(0).tolist(); d['max'] = a.max(0).tolist()
        if typ == 'VEC3' and ct == 5122: d['normalized'] = True; views[-1]['byteStride'] = 8
        if typ == 'VEC4' and ct == 5121 and norm: d['normalized'] = True
        acc.append(d); return len(acc) - 1
    n16 = lambda n: np.concatenate([np.round(np.clip(n, -1, 1) * 32767), np.zeros((len(n), 1))], 1).astype('<i2')
    def w8(w):
        q = np.round(w * 255); q[:, 0] += 255 - q.sum(1); return q.astype('u1')
    images, texs, seen = [], [], {}
    for m, (mn, hexc, rough, (P, N, T), o, gr, kind) in enumerate(parts):
        lin = [((int(hexc[i:i + 2], 16) / 255 + 0.055) / 1.055) ** 2.4 for i in (1, 3, 5)]
        mats.append({'name': mn, 'pbrMetallicRoughness': {'baseColorFactor': lin + [1], 'roughnessFactor': rough, 'metallicFactor': 0}})
        J, W = weights(P, kind); v, uv, T = boxuv(P, N, T, GRAIN[gr][1] if gr else 1); tris += len(T)
        if gr:
            if gr not in seen:
                b = GRAIN[gr][0](); bin_ += b'\0' * (-len(bin_) % 4); views.append({'buffer': 0, 'byteOffset': len(bin_), 'byteLength': len(b)}); bin_ += b
                seen[gr] = len(texs); images.append({'bufferView': len(views) - 1, 'mimeType': 'image/png'}); texs.append({'source': len(images) - 1, 'sampler': 0})
            mats[-1]['normalTexture'] = {'index': seen[gr]}
        prims.append({'attributes': {'POSITION': put(P[v].astype('<f4'), 34962, 'VEC3', 5126, True), 'NORMAL': put(n16(N[v] * o[v][:, None]), 34962, 'VEC3', 5122), 'TEXCOORD_0': put(uv.astype('<f4'), 34962, 'VEC2', 5126),
                                     'JOINTS_0': put(J[v].astype('u1'), 34962, 'VEC4', 5121), 'WEIGHTS_0': put(w8(W[v]), 34962, 'VEC4', 5121, norm=True)}, 'indices': put(T.astype('<u4').ravel(), 34963, 'SCALAR', 5125), 'material': m})
    ibm = np.tile(np.eye(4, dtype='<f4'), (len(JOINTS), 1, 1))
    for k, (n, pa, at) in enumerate(JOINTS): ibm[k, 3, :3] = -at     # (column-major: the translation is the last row here)
    ib = put(ibm.reshape(-1, 16), None, 'MAT4', 5126)
    nodes = [{'name': n, 'translation': (at - (JOINTS[pa][2] if pa >= 0 else 0)).tolist()} for n, pa, at in JOINTS]
    for k, (n, pa, at) in enumerate(JOINTS):
        if pa >= 0: nodes[pa].setdefault('children', []).append(k)
    nodes.append({'name': name, 'mesh': 0, 'skin': 0}); bin_ += b'\0' * (-len(bin_) % 4)
    g = {'asset': {'version': '2.0', 'generator': 'tools/gear/driver_body.py'}, 'scene': 0, 'scenes': [{'nodes': [0, len(nodes) - 1]}], 'nodes': nodes, 'meshes': [{'primitives': prims}], 'skins': [{'joints': list(range(len(JOINTS))), 'inverseBindMatrices': ib}],
         'materials': mats, 'images': images, 'textures': texs, 'samplers': [{'magFilter': 9729, 'minFilter': 9987, 'wrapS': 10497, 'wrapT': 10497}], 'accessors': acc, 'bufferViews': views, 'buffers': [{'byteLength': len(bin_)}]}
    j = json.dumps(g, separators=(',', ':')).encode(); j += b' ' * (-len(j) % 4)
    out = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', 'public', 'models', name + '.glb')
    open(out, 'wb').write(struct.pack('<4sII', b'glTF', 2, 28 + len(j) + len(bin_)) + struct.pack('<I4s', len(j), b'JSON') + j + struct.pack('<I4s', len(bin_), b'BIN\0') + bin_)
    print(name, tris, 'triangles', os.path.getsize(out) // 1024, 'KB')

if __name__ == '__main__':
    what = sys.argv[1:] or ['glove', 'body']
    if 'glove' in what:
        thin_glove()
        M = mesh(glove, V(-0.065, -0.085, -0.16), V(0.085, 0.100, 0.075), 0.0021); parts = [('glove', '#1b1a1a', 0.55, M, ao(M[0], M[1], [glove], 0.012), 'leather')]
        st = [stitches(glove, [V(0.05, y, -0.050), V(0.055, y, -0.030), V(0.052, y, -0.008)], 13) for y in (-0.0232, -0.0178, -0.0027, 0.0027, 0.0178, 0.0232)]
        M = merge(st); parts.append(('stitch', '#8a8d92', 0.8, M, np.full(len(M[0]), 0.9), None)); G.write('drive_glove', parts)
    if 'body' in what:
        parts = []
        lo, hi = V(-0.36, -0.16, -0.40), V(0.36, 0.66, 0.31)
        for mn, col, ro, f, a, b, h, gr, kind in (('jacket', '#1f6fd1', 0.72, jacket, lo, hi, 0.0066, 'weave', 'jacket'),
                ('zip', '#15171a', 0.58, zipteeth, V(-0.01, -0.02, -0.20), V(0.01, 0.62, 0.16), 0.0020, None, 'zip'), ('belt', '#101113', 0.62, None, 0, 0, 0, 'weave', 'belt'),
                ('trousers', '#23262b', 0.8, pants, V(-0.30, -0.26, -0.18), V(0.30, 0.24, 0.72), 0.0066, 'weave', 'trousers'),
                ('boots', '#17181a', 0.6, boot(0), V(0.06, -0.37, 0.53), V(0.26, -0.13, 0.84), 0.0050, 'leather', 'trousers'), ('boots', '#17181a', 0.6, boot(1), V(-0.21, -0.37, 0.55), V(-0.01, -0.13, 0.86), 0.0050, 'leather', 'trousers')):
            M = mesh(f, a, b, h) if f else belts(); f = f or beltbase; o = ao(M[0], M[1], [f] if mn != 'jacket' else [softbody, pants0], 0.045 if mn in ('jacket', 'trousers') else 0.02); print(mn, len(M[2]), 'triangles', flush=True); parts.append((mn, col, ro, M, o, gr, kind))
        write_skinned('drive_body', parts)
