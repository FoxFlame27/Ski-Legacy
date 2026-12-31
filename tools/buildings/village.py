#!/usr/bin/env python3
"""The village's buildings, modelled by hand in code: python3 tools/buildings/village.py [out dir] [names...]
Writes <name>.glb, each filling exactly the bounds native/tools/village/village_layout.mjs (MODELS) gives it, so the
layout, the colliders and the doors stay where they are: front +z, walls about 0.84 of the footprint, the door on the
front wall. Same input, same file."""
import os
import sys
import numpy as np
from kit import *
from parts import *

SIZE = {'hotel_grand': (1.899, 1.409, 1.341), 'hotel_lodge': (1.891, .938, 1.650), 'hotel_tyrol': (1.899, 1.351, 1.638), 'hotel_modern': (1.899, 1.360, 1.592),
        'hotel_valais': (1.611, 1.898, 1.353), 'shop_townhouse': (.961, 1.900, 1.286), 'shop_pastel': (1.898, 1.107, .818), 'shop_timber': (1.898, 1.367, 1.445),
        'cafe': (1.898, 1.643, 1.778), 'bakery': (1.898, 1.435, 1.387), 'sports_shop': (1.898, 1.332, 1.575), 'restaurant_stube': (1.899, 1.611, 1.627),
        'church': (1.897, 1.785, 1.160), 'town_hall': (1.898, 1.790, 1.601), 'apartment_lodge': (1.594, 1.899, 1.226), 'apartment_modern': (1.899, 1.438, 1.451),
        'bus_terminal': (1.898, 1.029, 1.239), 'lift_hall': (1.898, .867, 1.618), 'garages': (1.898, .717, 1.183), 'bus_shelter': (1.898, 1.549, .833),
        'fountain': (1.612, 1.898, 1.612), 'retaining_wall': (1.899, .666, .615), 'stone_stairs': (1.730, 1.735, 1.899),
        'chalet_classic': (1.899, 1.379, 1.897), 'chalet_modern': (1.899, 1.094, 1.897), 'chalet_stone': (1.782, 1.583, 1.893), 'chalet_small': (1.485, 1.240, 1.896)}
B = {}


def building(width):
    """width: the metres the layout gives it (its first placement)"""
    def deco(f): B[f.__name__] = (f, width); return f
    return deco


def common(k, trim='#4a2f1d', soffit='#8a6a48', door='#5a3a22', shut='#2f5a3a', plaster=None):
    woodset(k, 'trim', trim); woodset(k, 'soffit', soffit); woodset(k, 'door', door, rough=.6); woodset(k, 'shut', shut, rough=.7)
    if plaster: mat('plaster', 'plaster', 3, lin(plaster), rough=.93)


def rake(yr, s, hw, y0, x=0):
    """a gable wall's outline from y0 up to the roof's underside"""
    e = yr - hw * s - .10
    return [(x - hw, y0), (x + hw, y0), (x + hw, e), (x, yr - .10), (x - hw, e)]


def rect(hw, y0, y1): return [(-hw, y0), (hw, y0), (hw, y1), (-hw, y1)]


def plinth(k, hw, hd, h, m='stone', out=.10, gaps=()):
    """a battered stone foot all round; gaps: (side, x0, x1) left open for doors"""
    for n, h_, M in sides(k, hw, hd):
        with k.at(M):
            xs = [-h_ - out]
            for s, a, b in sorted(gaps):
                if s == n: xs += [a, b]
            xs.append(h_ + out)
            for a, b in zip(xs[::2], xs[1::2]):
                k.quad(m, (a, 0, out + .05), (b, 0, out + .05), (b, h, out), (a, h, out)); k.quad(m, (a, h, out), (b, h, out), (b, h + .07, 0), (a, h + .07, 0))
                if a > -h_ - out: k.poly(m, [(a, 0, 0), (a, 0, out + .05), (a, h, out), (a, h + .07, 0)])
                if b < h_ + out: k.poly(m, [(b, 0, out + .05), (b, 0, 0), (b, h + .07, 0), (b, h, out)])
                k.loaf(a - (.6 if a < -h_ else 0), b + (.6 if b > h_ else 0), out - .02, out + .62, .0, .66, r=.42, nx=max(2, int((b - a) / 1.4))) if b - a > 1.2 else None


@building(21)
def hotel_tyrol(k):
    common(k, trim='#4b2e1b', soffit='#93704a', door='#4c2f1c', shut='#2d5b3c', plaster='#fffaf0')
    at = Atlas(k)
    hw, hd, a, s, yr = 8.75, 7.5, 10.5, .42, 13.75
    D = 9.05
    f1, f2, f3 = 3.55, 6.6, 9.5
    fr = {n: (h, M) for n, h, M in sides(k, hw, hd)}
    plinth(k, hw, hd, 1.0, gaps=[('F', -1.55, 1.55)])
    # front: arched ground floor, balcony across the first floor, a second one, the timbered gable
    with k.at(fr['F'][1]):
        F = Facade(k)
        F.door(0, .82, 2.1, 2.5, leaf='door', case='ashlar', arch=1.0, double=True, steps=3, casew=.26)
        for x in (-7, -4.2, 4.2, 7): F.window(x, 1.25, 1.45, 1.75, arch=.5, case='ashlar', muntin=(2, 3), lit=True, sill='ashlar')
        for x in (-7.1, -4.4, 4.4, 7.1): F.window(x, f1 + .95, 1.15, 1.45, case='trim', shut='shut')
        for x in (-1.75, 1.75): F.window(x, f1 + .06, 1.25, 2.3, case='trim', door=True, muntin=(2, 3), lit=True)
        F.wall('plaster', rect(hw, 0, f2))
        G = Facade(k, .06)
        for x in (-6.3, -3.4, 0, 3.4, 6.3): G.window(x, f2 + (.06 if abs(x) < 4 else .95), 1.15, 2.25 if abs(x) < 4 else 1.35, case='trim', door=abs(x) < 4, muntin=(2, 3), frame='white', shut=None if abs(x) < 4 else 'shut')
        for x in (-1.5, 1.5): G.window(x, f3 + .95, .95, 1.15, case='trim', shut='shut')
        G.wall('soffit_v', rake(yr, s, hw, f2))
        k.box('trim', -hw - .02, hw + .02, f2 - .16, f2 + .12, 0, .16, skip='z', bev=.02)
        k.box('trim', -hw + .1, hw - .1, f3 - .1, f3 + .12, .05, .15, skip='z', bev=.015)
        balcony(k, -hw + .15, hw - .15, f1 + .02, 1.25, style='tyrol')
        balcony(k, -5.0, 5.0, f2 + .04, 1.12, z=.06, style='tyrol')
        r = at.text(['HOTEL'], 3.6, .72, '#3a2314', '#f0d9a0', border='#c79a4a')
        with k.at(T(0, 0, 1.36)): sign_board(k, at, r, 0, f1 - .74, 3.6, .66, t=.05)
        for x in (-5.6, 5.6): lantern(k, x, 2.1, 0)
    for n in 'RL':
        h, M = fr[n]
        with k.at(M):
            F = Facade(k)
            for i, x in enumerate((-5.6, -2.8, 0, 2.8, 5.6)):
                F.window(x, 1.3, 1.15, 1.45, case='ashlar', sill='ashlar', muntin=(2, 2))
                F.window(x, f1 + .95, 1.15, 1.45, case='trim', shut='shut', box='trim' if i % 2 == 0 else None)
            F.wall('plaster', rect(h, 0, f2))
            G = Facade(k, .06)
            for x in (-5.6, -2.8, 0, 2.8, 5.6): G.window(x, f2 + .9, 1.1, 1.35, case='trim', shut='shut')
            G.wall('soffit_v', rect(h, f2, yr - hw * s - .1))
            k.box('trim', -h - .1, h + .1, f2 - .16, f2 + .12, 0, .16, skip='z', bev=.02)
    with k.at(fr['B'][1]):
        F = Facade(k)
        F.door(3.4, .82, 1.1, 2.2, leaf='door', case='ashlar', steps=3, lamp=False)
        for x in (-6.6, -3.4, 0, 6.6):
            F.window(x, 1.3, 1.15, 1.45, case='ashlar', sill='ashlar')
        for x in (-6.6, -3.4, 0, 3.4, 6.6): F.window(x, f1 + .95, 1.15, 1.45, case='trim', shut='shut')
        F.wall('plaster', rect(hw, 0, f2))
        G = Facade(k, .06)
        for x in (-6.2, -3.1, 0, 3.1, 6.2): G.window(x, f2 + .9, 1.1, 1.35, case='trim', shut='shut')
        G.window(0, f3 + .8, 1.0, 1.15, case='trim', shut='shut')
        G.wall('soffit_v', rake(yr, s, hw, f2))
        k.box('trim', -hw - .02, hw + .02, f2 - .16, f2 + .12, 0, .16, skip='z', bev=.02)
    cornerposts(k, hw, hd, f2 + .1, yr - hw * s - .2, w=.26)
    quoins(k, hw, hd, 1.05, f1 - .1)
    gable(k, 0, -D, D, yr, a, s, wall=hw, zf=hd + .06, zb=-hd - .06, purlins=(0, .5, 1), th=.44, n=(15, 26))
    truss(k, 0, yr - .2, a, s, D - .35, drop=1.5)
    chimney(k, 3.4, -3.2, 11.6, 14.25, 1.0, .8); chimney(k, -4.2, 2.6, 11.4, 13.95, .8, .7)


@building(18)
def hotel_valais(k):
    """a tall, sun-blackened Walliser house: stone foot, four timber storeys, red shutters (18 wide between its 26 and 13)"""
    common(k, trim='#33211a', soffit='#5a3d29', door='#43281a', shut='#9c2019')
    woodset(k, 'dark', '#4d3324'); mat('logs', 'logs', 1.7, wtint('#553828', (.42, .345, .285)), rough=.9)
    at = Atlas(k); hw, hd, a, s, yr, D = 7.55, 6.1, 9.0, .60, 20.2, 7.4
    fl = [3.7, 6.75, 9.8, 12.85]; fr = {n: (h, M) for n, h, M in sides(k, hw, hd)}
    plinth(k, hw, hd, .9, m='ashlar', gaps=[('F', -1.5, 1.5)])
    r = at.text(['HOTEL'], 4.2, .8, '#7c1a16', '#f6e3b0', border='#d9ab55')
    for n in 'FRBL':
        h, M = fr[n]; g = n in 'FB'
        with k.at(M):
            F = Facade(k); xs = (-5.6, -2.9, 2.9, 5.6) if g else (-4.4, -1.5, 1.5, 4.4)
            if n == 'F': F.door(0, .75, 2.2, 2.5, leaf='door', case='ashlar', arch=1.1, double=True, steps=3, casew=.3)
            if n == 'B': F.door(0, .75, 1.1, 2.1, case='ashlar', steps=3, lamp=False)
            for x in xs: F.window(x, 1.35, 1.15, 1.45, case='ashlar', sill='ashlar', arch=.35, shut='shut' if n != 'F' else None, muntin=(2, 3))
            F.wall('stone', rect(h, 0, fl[0]))
            for j, y in enumerate(fl):
                G = Facade(k, .08); top = fl[j + 1] if j < 3 else None
                xs = ((-5.7, -3.3, -1.1, 1.1, 3.3, 5.7) if g else (-4.6, -1.55, 1.55, 4.6))
                for x in xs:
                    dr = n == 'F' and abs(x) < 2 and j < 3
                    G.window(x, y + (.06 if dr else .92), 1.0, 2.15 if dr else 1.3, case='trim', door=dr, muntin=(2, 3), shut=None if dr or (g and abs(x) < 4 and n == 'F') else 'shut', box='trim' if (n in 'RL' and j % 2 == 0) or (n == 'F' and j == 3) else None)
                if top is None:
                    if g:
                        for x in (-1.0, 1.0): G.window(x, 16.6, .9, 1.15, case='trim', shut=None)
                        G.wall('logs', rake(yr, s, hw, y))
                    else: G.wall('logs', rect(h, y, yr - hw * s - .1))
                else: G.wall('logs', rect(h, y, top))
                k.box('trim', -h - .1, h + .1, y - .14, y + .14, 0, .17, skip='z', bev=.02)
            if n == 'F':
                balcony(k, -hw + .3, hw - .3, fl[0] + .04, 1.25, z=.08, style='tyrol'); balcony(k, -4.6, 4.6, fl[1] + .04, 1.1, z=.08, style='board'); balcony(k, -2.4, 2.4, fl[2] + .04, 1.0, z=.08, style='board')
                with k.at(T(0, 0, 1.42)): sign_board(k, at, r, 0, fl[0] - .84, 4.0, .76, t=.05)
                for x in (-4.25, 4.25): lantern(k, x, 2.2, 0)
    cornerposts(k, hw - .03, hd - .03, fl[0], yr - hw * s - .25, m='logs', w=.24)
    logends(k, hw + .08, hd + .08, fl[0] + .2, yr - hw * s - .4)
    gable(k, 0, -D, D, yr, a, s, wall=hw, zf=hd + .08, zb=-hd - .08, purlins=(0, .36, .7, 1), th=.46, n=(15, 24))
    truss(k, 0, yr - .2, a, s, D - .3, drop=1.7)
    chimney(k, 2.7, -2.5, 18.0, 20.5, .9, .8, m='stone')


@building(30)
def church(k):
    common(k, trim='#4a3020', soffit='#7a583a', door='#5a2f1a', shut='#4a3020', plaster='#fbf4e4')
    mat('ochre', 'plaster', 3, lin('#ecd3a0'), rough=.93)
    hw, hd = 12.4, 6.1; ye = 8.3; s = 1.0; a = 7.0; yr = ye + hd * s + .1; xt, zt, tw = 9.0, 2.6, 2.75; pz = 7.7
    fr = {n: (h, M) for n, h, M in sides(k, hw, hd)}
    # nave
    with k.at(fr['F'][1]):
        F = Facade(k)
        for x in (-10.2, -7.3, -4.4, 4.4, 7.3, 10.2): F.window(x, 2.6, 1.35, 4.2, arch=.68, case='ochre', casez=.05, muntin=(2, 5), frame='iron', sill='ashlar', lit=True, curtain=False, dep=.35)
        F.wall('plaster', rect(hw, 0, ye + .3))
        for x in (-11.75, -8.75, -5.85, -2.9, 2.9, 5.85, 8.75, 11.75): k.box('ochre', x - .3, x + .3, 1.1, ye - .35, 0, .09, skip='zY')
        k.box('ochre', -hw, hw, ye - .35, ye + .1, 0, .16, skip='z')
    with k.at(fr['B'][1]):
        F = Facade(k)
        for x in (10.2, 7.3, 4.4, -4.4, -7.3, -10.2): F.window(x, 2.6, 1.35, 4.2, arch=.68, case='ochre', casez=.05, muntin=(2, 5), frame='iron', sill='ashlar', lit=True, curtain=False, dep=.35)
        F.wall('plaster', rect(hw, 0, ye + .3)); k.box('ochre', -hw, hw, ye - .35, ye + .1, 0, .16, skip='z')
    for n in 'RL':
        with k.at(fr[n][1]):
            F = Facade(k)
            if n == 'L':
                F.window(0, 9.2, 1.7, 1.7, arch=.85, case='ochre', frame='iron', muntin=(3, 3), sill=None, lit=True, curtain=False)
            else:
                F.window(0, 9.2, 1.7, 1.7, arch=.85, case='ochre', frame='iron', muntin=(3, 3), sill=None, lit=True, curtain=False)
                for x in (-3, 3): F.window(x, 2.6, 1.35, 4.2, arch=.68, case='ochre', casez=.05, muntin=(2, 5), frame='iron', sill='ashlar', lit=True, curtain=False, dep=.35)
            F.wall('plaster', rake(yr, s, hd, 0))
            for q in (-1, 1): k.box('ochre', q * hd - .5 * (q > 0), q * hd + .5 * (q < 0), 1.1, ye - .3, 0, .09, skip='zY')
            k.box('ochre', -hd, hd, ye - .3, ye + .0, 0, .12, skip='z')
    plinth(k, hw, hd, 1.0, m='ashlar', gaps=[('F', -2.6, 2.6)])
    with k.at(RY(PI / 2)): gable(k, 0, -13.35, 13.35, yr, a, s, wall=hd, th=.34, R=.4, purlins=(), n=(13, 30), bargeh=.22, scallop=0, rafters=1.1)
    # choir: five sides of an octagon at the far end
    with k.at(T(-hw, 0, 0)):
        R = 4.5
        pts = [(R * np.sin(-t) * .86, R * np.cos(t)) for t in np.linspace(0, PI, 6)]
        for p, q in zip(pts[:-1], pts[1:]):
            m = ((p[0] + q[0]) / 2, (p[1] + q[1]) / 2); L = np.hypot(q[0] - p[0], q[1] - p[1])
            nx, nz = -(q[1] - p[1]) / L, (q[0] - p[0]) / L
            if nx * m[0] + nz * m[1] < 0: nx, nz = -nx, -nz
            with k.at(T(m[0], 0, m[1]), RY(np.arctan2(nx, nz))):
                F = Facade(k)
                if L > 1.5: F.window(0, 2.4, 1.0, 3.2, arch=.5, case='ochre', muntin=(2, 4), frame='iron', sill='ashlar', lit=True, curtain=False)
                F.wall('plaster', rect(L / 2, 0, 6.9)); k.box('ochre', -L / 2 - .03, L / 2 + .03, 6.55, 6.95, 0, .14, skip='z'); k.box('ashlar', -L / 2 - .04, L / 2 + .04, 0, 1.0, 0, .12, skip='z')
            o = 1.13; A, B_ = (p[0] * o, 6.9, p[1] * o), (q[0] * o, 6.9, q[1] * o)
            for d, m_, y in ((1.0, 'shingle', 0), (.95, 'snow', .14)):
                P = [(A[0] * d, 6.9 + y, A[2] * d), (B_[0] * d, 6.9 + y, B_[2] * d), (-.0, 10.6 + y * 1.5, 0)]
                n_ = np.cross(np.subtract(P[1], P[0]), np.subtract(P[2], P[0])); k.poly(m_, P if n_[1] > 0 else P[::-1])
                if y: E = [P[0], P[1], (B_[0] * d, 6.9, B_[2] * d), (A[0] * d, 6.9, A[2] * d)]; n_ = np.cross(np.subtract(E[1], E[0]), np.subtract(E[2], E[0])); k.poly('snow', E if n_[0] * m[0] + n_[2] * m[1] > 0 else E[::-1])
    # porch
    with k.at(T(0, 0, pz)):
        F = Facade(k); F.door(0, .7, 2.3, 3.5, leaf='door', case='ashlar', arch=1.15, double=True, steps=2, casew=.34, dep=.5, glass=False)
        F.window(0, 5.6, 1.5, 1.5, arch=.75, case='ochre', frame='iron', muntin=(3, 3), sill=None, lit=True, curtain=False)
        F.wall('plaster', rake(9.6, 1.0, 2.9, 0))
        for q in (-1, 1): k.box('ochre', q * 2.9 - .5 * (q > 0), q * 2.9 + .5 * (q < 0), .9, 6.3, 0, .09, skip='zY'); k.box('ashlar', q * 2.9 - 1.0 * (q > 0) + .06 * q, q * 2.9 + 1.0 * (q < 0) + .06 * q, 0, .9, 0, .12, skip='z')
        k.box('gold', -.05, .05, 7.55, 8.55, .02, .07); k.box('gold', -.3, .3, 8.1, 8.2, .02, .07)
    for q in (-1, 1): P = [(q * 2.9, 0, 5), (q * 2.9, 0, pz), (q * 2.9, 6.6, pz), (q * 2.9, 6.6, 5)]; k.poly('plaster', P[::-1] if q > 0 else P)
    gable(k, 0, 1.5, pz + .55, 9.6, 3.5, 1.0, th=.32, R=.35, purlins=(), ends='F', n=(8, 10), bargeh=.22, scallop=0, icicles=False)
    # sacristy
    with k.at(T(-4, 0, -8.7), RY(PI)):
        F = Facade(k); F.door(1.2, .4, 1.0, 2.1, case='ashlar', steps=1, lamp=False); F.window(-1.2, 1.4, .9, 1.2, case='ochre', sill='ashlar'); F.wall('plaster', rect(2.8, 0, 3.4))
    for q in (-1, 1): P = [(-4 + q * 2.8, 0, -8.7), (-4 + q * 2.8, 0, -6), (-4 + q * 2.8, 5.0, -6), (-4 + q * 2.8, 3.4, -8.7)]; k.poly('plaster', P if q > 0 else P[::-1])
    P = [(-7.1, 3.3, -9.12), (-.9, 3.3, -9.12), (-.9, 5.2, -5.9), (-7.1, 5.2, -5.9)]; k.poly('shingle', P[::-1]); k.poly('soffit_b', [(p[0], p[1] - .1, p[2]) for p in P])
    k.quad('trim', (-.9, 3.2, -9.12), (-7.1, 3.2, -9.12), (-7.1, 3.32, -9.12), (-.9, 3.32, -9.12))
    with k.at(T(0, 5.2, -5.9), RY(PI), RX(np.arctan2(1.9, 3.22))): k.loaf(1.0, 7.0, .1, 3.62, 0, .3, r=.35)
    # tower
    H1, H2 = 15.4, 20.0
    with k.at(T(xt, 0, zt)):
        for i, a_ in enumerate((0, PI / 2, PI, -PI / 2)):
            with k.at(RY(a_), T(0, 0, tw)):
                F = Facade(k)
                if i in (0, 1): F.window(0, 3.2, .7, 1.8, arch=.35, case='ashlar', frame='iron', muntin=(2, 3), sill='ashlar', lit=True, curtain=False)
                F.window(0, 9.4, .7, 1.6, arch=.35, case='ashlar', frame='iron', muntin=(2, 3), sill='ashlar', lit=False, curtain=False)
                F.wall('plaster', rect(tw, 0, H1))
                k.box('ochre', -tw - .12, tw + .12, 7.6, 7.9, -.1, .14, skip='z'); k.box('ashlar', -tw - .1, tw + .1, 0, 1.2, 0, .12, skip='z')
                k.box('ochre', -tw - .2, tw + .2, H1 - .25, H1, 0, .22, skip='z'); k.box('ochre', -tw - .32, tw + .32, H1, H1 + .22, -.4, .34, skip='z'); k.loaf(-tw - .28, tw + .28, .0, .32, H1 + .22, .13, lite=True)
                # clock
                with k.at(T(0, 13.1, .02)):
                    c = 40
                    ring = [(1.15 * np.cos(t), 1.15 * np.sin(t)) for t in np.linspace(0, 2 * PI, c, endpoint=False)]
                    k.prism('gold', ring, 0, .06, caps='Z'); k.prism('white', [(x * .93, y * .93) for x, y in ring], .05, .075, caps='Z')
                    for j in range(12):
                        with k.at(RZ(-j * PI / 6)): k.box('iron', -.035 - .02 * (j % 3 == 0), .035 + .02 * (j % 3 == 0), .80 - .06 * (j % 3 == 0), .99, .07, .09, skip='z')
                    with k.at(RZ(-PI * 2 * (10 + 10 / 60) / 12)): k.box('iron', -.05, .05, -.12, .62, .085, .11, skip='z')
                    with k.at(RZ(-PI * 2 * 10 / 60)): k.box('iron', -.035, .035, -.15, .88, .105, .125, skip='z')
                    k.box('gold', -.07, .07, -.07, .07, .11, .14, skip='z')
                # belfry
            with k.at(RY(a_), T(0, 0, tw - .2)):
                F = Facade(k); w = tw - .2
                F.op.append((-.85, .85, H1 + .9, H1 + 3.7, .85, .5)); F.wall('plaster', rect(w, H1 + .2, H2))
                k.quad('glassoff', (-.85, H1 + .9, -.45), (.85, H1 + .9, -.45), (.85, H1 + 3.7, -.45), (-.85, H1 + 3.7, -.45))
                for j in range(9): y = H1 + 1.05 + j * .29; k.quad('trim', (-.86, y, -.10), (.86, y, -.10), (.86, y + .24, -.34), (-.86, y + .24, -.34)); k.quad('trim', (-.86, y + .22, -.36), (.86, y + .22, -.36), (.86, y - .02, -.12), (-.86, y - .02, -.12))
                for q in (-1, 1): k.box('ochre', q * w - .55 * (q > 0), q * w + .55 * (q < 0), H1 + .3, H2, 0, .08, skip='zY')
                k.box('ochre', -w - .25, w + .25, H2 - .3, H2, -.2, .24, skip='z'); k.box('ochre', -w - .42, w + .42, H2, H2 + .22, -.5, .42, skip='z')
        # onion
        yb = H2 + .2; K8 = PI / 8
        prof = [(3.05, 0), (2.75, .28), (1.95, .75), (1.62, 1.15), (1.72, 1.5), (2.12, 2.0), (2.28, 2.5), (2.18, 3.0), (1.75, 3.55), (1.1, 4.05), (.55, 4.5), (.28, 5.0), (.16, 5.7), (.10, 6.2)]
        k.lathe('copper', [(r_, yb + y_) for r_, y_ in prof], seg=24)
        for j in range(8):
            t = j * PI / 4 + K8; tube(k, 'copper', [(r_ * 1.012 * np.sin(t), yb + y_, r_ * 1.012 * np.cos(t)) for r_, y_ in prof], .045, seg=5)
        k.lathe('snow', [(2.18 * .99, yb + 3.02), (2.06, yb + 3.3), (1.80, yb + 3.66), (1.15, yb + 4.14), (.6, yb + 4.56), (.3, yb + 5.0)], seg=24)
        k.lathe('snow', [(3.0, yb + .06), (2.9, yb + .34), (2.45, yb + .62), (1.9, yb + .86), (1.62, yb + 1.1)], seg=24)
        k.lathe('gold', [(0.01, yb + 6.1), (.2, yb + 6.2), (.27, yb + 6.4), (.2, yb + 6.6), (.01, yb + 6.68)], seg=12)
        k.box('gold', -.05, .05, yb + 6.6, yb + 8.0, -.05, .05); k.box('gold', -.42, .42, yb + 7.35, yb + 7.46, -.045, .045)


@building(14)
def cafe(k):
    common(k, trim='#5b3820', soffit='#a87b4e', door='#7c1f1a', shut='#96201a', plaster='#fff8ea')
    woodset(k, 'shop', '#6e1c17', rough=.55); mat('red', 'white', 1, lin('#a3201b'), rough=.8); mat('cloth', 'white', 1, lin('#f3ece0'), rough=.85)
    at = Atlas(k); hw, hd, a, s, yr, D = 5.85, 5.25, 7.0, .52, 11.3, 6.35; f1, f2 = 3.75, 6.75
    fr = {n: (h, M) for n, h, M in sides(k, hw, hd)}
    plinth(k, hw, hd, .5, m='ashlar', gaps=[('F', -5.4, 5.4)])
    r = at.text(['CAFÉ'], 2.7, .72, '#f7efdc', '#8c1f1a', border='#b98a3c'); r2 = at.text(['Kuchen', '& Torten'], .95, .8, '#7c1f1a', '#f6e3b0', border='#d9ab55', kind='italic', px=300)
    for n in 'FRBL':
        h, M = fr[n]; g = n in 'FB'
        with k.at(M):
            F = Facade(k)
            if n == 'F':
                k.box('ashlar', -5.55, 5.55, 0, .5, 0, .35, skip='z')
                F.door(0, .5, 1.7, 2.45, leaf='door', case='shop', double=True, steps=0, casew=.16, lamp=False); k.box('ashlar', -1.4, 1.4, 0, .48, .3, .8, skip='zy'); k.box('ashlar', -1.6, 1.6, 0, .25, .7, 1.15, skip='zy')
                for x in (-3.4, 3.4): shopfront(F, x, .5, 3.1, 2.55, n=3, show='cafe'); F.awning(x - 1.75, x + 1.75, 3.45, 0, ('red', 'cloth'), out=1.05)
                sign_board(k, at, r, 0, 3.02, 2.5, .62, z=1.12); [lantern(k, x, 2.1, 0) for x in (-1.4, 1.4)]
            elif n in 'RL':
                for x in (-3.4, 0, 3.4): F.window(x, 1.2, 1.7, 1.85, case='shop', frame='white', muntin=(3, 2), box='trim')
            else:
                F.door(-2, .5, 1.1, 2.1, steps=2, lamp=False)
                for x in (-4.3, .6, 3.6): F.window(x, 1.3, 1.1, 1.4, case='trim', shut='shut')
            F.wall('plaster', rect(h, 0, f1))
            G = Facade(k, .06)
            for x in ((-4.2, -1.45, 1.45, 4.2) if g else (-3.6, 0, 3.6)):
                dr = n == 'F' and abs(x) < 2; G.window(x, f1 + (.06 if dr else .85), 1.1, 2.2 if dr else 1.4, case='trim', door=dr, muntin=(2, 3), shut=None if dr else 'shut')
            if g:
                for x in (-.95, .95): G.window(x, f2 + .75, .95, 1.2, case='trim', shut='shut' if n == 'B' else None)
                G.wall('soffit_v', rake(yr, s, hw, f1)); k.box('trim', -hw + .1, hw - .1, f2 - .1, f2 + .1, .04, .15, skip='z', bev=.015)
            else: G.wall('soffit_v', rect(h, f1, yr - hw * s - .1))
            k.box('trim', -h - .1, h + .1, f1 - .15, f1 + .11, 0, .15, skip='z', bev=.02)
            if n == 'F': balcony(k, -hw + .1, hw - .1, f1 + .03, 1.0, z=.06, style='tyrol'); balcony(k, -2.2, 2.2, f2 + .03, .75, z=.06, style='tyrol', flowers=True)
    cornerposts(k, hw, hd, f1 + .1, yr - hw * s - .2, w=.24)
    with k.at(fr['F'][1]): hanging_sign(k, at, r2, -5.62, 2.2, .85, .72, out=1.2)
    gable(k, 0, -D, D, yr, a, s, wall=hw, zf=hd + .06, zb=-hd - .06, purlins=(0, .55, 1), th=.44, n=(13, 20))
    truss(k, 0, yr - .2, a, s, D - .3, drop=1.35)
    chimney(k, 2.4, -2.4, 9.6, 11.4, .8, .7)


@building(13)
def bakery(k):
    common(k, trim='#3d2718', soffit='#8a623c', door='#3f5a34', shut='#3f5a34', plaster='#fdf0d2')
    woodset(k, 'shop', '#3a5633', rough=.55); mat('rose', 'plaster', 3, lin('#f3d9a4'), rough=.93)
    mat('greenc', 'white', 1, lin('#3f6a3b'), rough=.8); mat('cloth', 'white', 1, lin('#f3ece0'), rough=.85)
    at = Atlas(k); hw, hd, s = 5.5, 3.7, .87; a = 4.45; f1 = 3.55; ye = 5.75; yr = ye + hd * s + .1
    fr = {n: (h, M) for n, h, M in sides(k, hw, hd)}
    plinth(k, hw, hd, .55, gaps=[('F', -5.1, 5.1)])
    r = at.text(['BÄCKEREI'], 3.6, .55, '#2c4427', '#f6e3b0', border='#d9ab55')
    for n in 'FRBL':
        h, M = fr[n]; g = n in 'RL'
        with k.at(M):
            F = Facade(k); G = Facade(k)
            if n == 'F':
                k.box('ashlar', -5.2, 5.2, 0, .5, 0, .3, skip='z')
                F.door(3.75, .5, 1.25, 2.35, leaf='door', case='shop', casew=.15, lamp=False); k.box('ashlar', 2.7, 4.8, 0, .47, .25, .75, skip='zy'); k.box('ashlar', 2.5, 5.0, 0, .24, .7, 1.05, skip='zy')
                shopfront(F, -2.95, .5, 3.7, 2.35, n=4, show='bread'); shopfront(F, .95, .5, 2.9, 2.35, n=3, show='bread')
                F.awning(-5.0, 2.65, 3.42, .0, ('greenc', 'cloth'), out=.95, drop=.5)
                for x in (2.75, 4.85): lantern(k, x, 2.0, 0)
                for x in (-4.3, -2.0, 2.0, 4.3): G.window(x, f1 + .7, .95, 1.25, case='trim', box='trim' if abs(x) > 3 else None)
            elif n == 'B':
                F.door(-3, .5, 1.1, 2.1, steps=2, lamp=False)
                for x in (-.4, 2.0, 4.2): F.window(x, 1.25, 1.0, 1.3, case='trim', shut='shut')
                for x in (-4.0, -1.35, 1.35, 4.0): G.window(x, f1 + .7, .95, 1.2, case='trim')
            else:
                for x in (-2.2, 2.2): F.window(x, 1.25, 1.1, 1.35, case='trim', shut='shut'); G.window(x * .62, f1 + .7, .95, 1.2, case='trim')
                G.window(0, ye + .55, .85, 1.05, case='trim')
            F.wall('rose', rect(h, 0, f1))
            G.wall('plaster', rake(yr, s, hd, f1) if g else rect(h, f1, ye + .3))
            T_ = ye - .12
            if g: fachwerk(k, (-3.6, -2.1, 0, 2.1, 3.6), (f1 + .02, f1 + .55, T_), 0, braces=[(-3.7, f1 + .65, -2.3, T_ - .1), (3.7, f1 + .65, 2.3, T_ - .1)]); fachwerk(k, (-.62, .62), (T_, ye + 1.8), 0, braces=[(-2.6, T_ + .1, -.75, ye + 1.7), (2.6, T_ + .1, .75, ye + 1.7)])
            elif n == 'F': fachwerk(k, (-5.4, -3.6, -2.7, -1.3, 1.3, 2.7, 3.6, 5.4), (f1 + .02, f1 + .55, T_), 0, braces=[(-3.45, f1 + .65, -2.85, T_ - .1), (3.45, f1 + .65, 2.85, T_ - .1), (-1.15, f1 + .65, -.1, T_ - .1), (1.15, f1 + .65, .1, T_ - .1)])
            else: fachwerk(k, (-5.4, -4.65, -3.3, -2.0, -.7, .7, 2.0, 3.3, 4.65, 5.4), (f1 + .02, f1 + .55, T_), 0, braces=[(-3.15, f1 + .65, -2.15, T_ - .1), (3.15, f1 + .65, 2.15, T_ - .1)])
    cornerposts(k, hw, hd, f1, ye - .1, w=.22)
    with k.at(RY(PI / 2)): gable(k, 0, -6.45, 6.45, yr, a, s, wall=hd, zf=hw, zb=-hw, purlins=(0, 1), th=.36, n=(11, 20), bargeh=.24)
    # the front gable with its loft door and the golden pretzel
    with k.at(T(0, 0, hd + .28)):
        G = Facade(k); G.window(0, ye + .35, 1.0, 1.3, case='trim', box='trim'); y0 = ye - .25; yg = 8.75
        G.wall('plaster', rake(yg, 1.0, 1.75, y0)); fachwerk(k, (-1.68, -.68, .68, 1.68), (y0 + .06, ye + .12), 0, braces=[(-1.5, ye + .2, -.8, ye + 1.0), (1.5, ye + .2, .8, ye + 1.0)]); fachwerk(k, (-.68, .68), (ye + .1, ye + 1.78), 0)
        k.box('trim', -1.85, 1.85, y0 - .14, y0 + .02, -.4, .1)
    for q in (-1, 1): P = [(q * 1.75, y0, 1), (q * 1.75, y0, hd + .28), (q * 1.75, yg - 1.85, hd + .28), (q * 1.75, yg - 1.85, 1)]; k.poly('plaster', P[::-1] if q > 0 else P)
    gable(k, 0, .2, hd + .8, yg, 2.3, 1.0, th=.3, R=.3, purlins=(), ends='F', n=(7, 8), bargeh=.2, icicles=False)
    with k.at(fr['F'][1]):
        with k.at(T(3.75, 0, .0)): sign_board(k, at, r, 0, 3.02, 2.6, .40, z=.02)
        k.beam('iron', (5.3, 5.2, 0), (5.3, 5.2, 1.12), .05, .05); k.beam('iron', (5.3, 4.2 + .4, 0), (5.3, 5.18, .5), .035, .035); k.box('iron', 5.29, 5.31, 4.95, 5.2, .61, .63)
        P = []
        for u in np.linspace(0, 1, 46):   # a pretzel: a loop whose ends cross and come back to the belly
            w = (u - .5) * 2; th = w * PI * 1.18
            if abs(w) < .72: q = (np.sin(th) * .52, -np.cos(th) * .42)
            else: g_ = (abs(w) - .72) / .28; e = np.array((np.sin(.72 * PI * 1.18) * .52, -np.cos(.72 * PI * 1.18) * .42)); q = (np.sign(w) * (e[0] * (1 - g_) - .26 * g_), e[1] * (1 - g_) - .30 * g_)
            P.append((5.3 + .05 * np.sign(w) * (abs(w) > .72), 4.45 + q[1], .62 + q[0]))
        tube(k, 'gold', P, .075, seg=8)
    chimney(k, -3.6, -1.2, 8.0, 9.15, .85, .7, m='stone')


@building(7.5)
def shop_townhouse(k):
    """a narrow old-town house: honey plaster, white stucco frames, a painted bay window over the shop"""
    common(k, trim='#4a2f20', soffit='#8a623c', door='#1f4a46', shut='#28584f', plaster='#f6cf83')
    woodset(k, 'shop', '#1f4a46', rough=.5); mat('stucco', 'plaster', 3, lin('#fffaf0'), rough=.9)
    mat('teal', 'white', 1, lin('#1f5550'), rough=.8); mat('cloth', 'white', 1, lin('#f3ece0'), rough=.85)
    at = Atlas(k); hw, hd, s, yr, D = 3.15, 4.12, .95, 13.55, 4.85; a = 3.75; f = [3.7, 6.75, 9.7]
    fr = {n: (h, M) for n, h, M in sides(k, hw, hd)}
    plinth(k, hw, hd, .5, m='ashlar', gaps=[('F', -3.1, 3.1)])
    r = at.text(['BOUTIQUE'], 3.2, .5, '#163834', '#f3dfae', border='#c99b49'); r2 = at.text(['Mode'], .8, .6, '#163834', '#f3dfae', border='#c99b49', kind='italic', px=300)
    for n in 'FRBL':
        h, M = fr[n]
        with k.at(M):
            F = Facade(k); C = dict(case='stucco', casez=.06, sill='stucco', muntin=(2, 3))
            if n == 'F':
                k.box('ashlar', -3.15, 3.15, 0, .5, 0, .3, skip='z')
                F.door(2.0, .5, 1.15, 2.4, leaf='door', case='shop', casew=.14, lamp=False); k.box('ashlar', 1.2, 2.8, 0, .46, .25, .7, skip='zy')
                shopfront(F, -.95, .5, 3.4, 2.45, n=4, show='coat'); F.awning(-2.75, .85, 3.42, 0, ('teal', 'cloth'), out=.72, drop=.42)
                sign_board(k, at, r, 1.98, 3.08, 1.9, .36, z=.02)
                for x in (-2.35, 2.35): F.window(x, f[0] + .8, .95, 1.6, shut=None, **C); F.window(x, f[1] + .75, .95, 1.5, **C)
                for x in (-1.0, 1.0): F.window(x, f[2] + .7, .9, 1.4, **C)
                F.window(0, 11.75, .7, .95, arch=.35, **{**C, 'muntin': (2, 2)})
                # the bay
                for y0, y1, m in ((f[0] + .1, f[1] + 2.75, 'stucco'),):
                    b = 1.25; c = .85; z1 = .75
                    for p, q, w in (((-b, 0), (-c, z1), 0), ((-c, z1), (c, z1), 1), ((c, z1), (b, 0), 0)):
                        L = np.hypot(q[0] - p[0], q[1] - p[1])
                        with k.at(T((p[0] + q[0]) / 2, 0, (p[1] + q[1]) / 2), RY(np.arctan2(p[1] - q[1], q[0] - p[0]))):
                            W = Facade(k)
                            for y in (f[0] + .8, f[1] + .75): W.window(0, y, 1.25 if w else .5, 1.6, case='shut', casez=.03, frame='white', sill='stucco', muntin=(2 if w else 1, 3), dep=.12, lit=True, curtain=bool(w))
                            W.wall('stucco', rect(L / 2, y0, y1))
                            for y in (f[0] + .12, f[1] + .0, y1 - .22): k.box('stucco', -L / 2 - .03, L / 2 + .03, y, y + .2, 0, .07, skip='z')
                            for y in (f[0] + .42, f[1] + .3): k.box('shut', -L / 2 + .1, L / 2 - .1, y, y + .28, 0, .03, skip='z')
                    for e, (yy, yt, sc) in enumerate(((y0, y0 - .7, .25), (y1, y1 + .75, .15))):
                        O_ = [(-b * 1.05, 0), (-c * 1.08, z1 * 1.1), (c * 1.08, z1 * 1.1), (b * 1.05, 0)]
                        for p, q in zip(O_[:-1], O_[1:]):
                            P = [(p[0], yy, p[1]), (q[0], yy, q[1]), (q[0] * sc, yt, q[1] * sc), (p[0] * sc, yt, p[1] * sc)]; k.poly('copper' if e else 'stucco', P if e else P[::-1])
                        if e: k.loaf(-b * .9, b * .9, .0, z1 * .95, y1 + .12, .52, r=.6)
                [lantern(k, x, 2.05, 0) for x in (2.86,)]
            else:
                for j, y in enumerate((1.2, f[0] + .8, f[1] + .75)):
                    for x in ((-2.2, 0, 2.2) if n in 'RL' else (-1.7, 1.7)): F.window(x, y, .95, 1.45, shut='shut' if j else None, **C)
                if n == 'B': F.window(0, f[2] + .7, .9, 1.35, **C)
            F.wall('plaster', rake(yr, s, hw, 0) if n in 'FB' else rect(h, 0, yr - hw * s - .1))
            for y in (f[0] - .1, f[2] - .05): k.box('stucco', -h - .09, h + .09, y - .13, y + .13, 0, .11, skip='z', bev=.02)
    quoins(k, hw, hd, f[0] + .1, f[2] - .2, m='stucco', h=.5)
    gable(k, 0, -D, D, yr, a, s, wall=hw, zf=hd, zb=-hd, purlins=(0, 1), th=.34, n=(9, 14), bargeh=.22, R=.35)
    chimney(k, 1.5, -1.6, 11.6, 14.1, .75, .65)


@building(17)
def shop_pastel(k):
    """three narrow shops under one long roof, each its own colour"""
    common(k, trim='#4a3020', soffit='#8a623c', door='#5b3820', shut='#ffffff', plaster='#fff8ea')
    for n_, c in (('rosa', '#f0b9a6'), ('creme', '#fbe7b4'), ('mint', '#b9d6c6')): mat(n_, 'plaster', 3, lin(c), rough=.93)
    for n_, c in (('shopa', '#8e2f2a'), ('shopb', '#5b3a22'), ('shopc', '#1f4d52')): woodset(k, n_, c, rough=.5)
    for n_, c in (('ca', '#a8342e'), ('cb', '#8a5a2e'), ('cc', '#24606a'), ('cloth', '#f3ece0')): mat(n_, 'white', 1, lin(c), rough=.82)
    mat('stucco', 'plaster', 3, lin('#fffaf0'), rough=.9)
    at = Atlas(k); hw, hd, s = 7.6, 2.95, .86; a = 3.6; f1 = 3.45; ye = 6.3; yr = ye + hd * s + .1; g = 2 * hw / 3
    fr = {n: (h, M) for n, h, M in sides(k, hw, hd)}
    names = [('SOUVENIRS', '#6e211d'), ('SCHOKOLADE', '#43290f'), ('SKIMODE', '#173a3f')]; cols = ['rosa', 'creme', 'mint']
    plinth(k, hw, hd, .45, m='ashlar', gaps=[('F', -7.5, 7.5)])
    with k.at(fr['F'][1]):
        k.box('ashlar', -hw, hw, 0, .45, 0, .3, skip='z')
        for i in range(3):
            c = -hw + g * (i + .5); m = 'shop' + 'abc'[i]; F = Facade(k); dx = c + (1.65 if i < 2 else -1.65); sx = c - (.72 if i < 2 else -.72)
            F.door(dx, .45, 1.1, 2.35, leaf=m, case=m, casew=.13, lamp=False); k.box('ashlar', dx - .8, dx + .8, 0, .42, .25, .68, skip='zy')
            shopfront(F, sx, .45, 2.95, 2.4, m=m, n=3, show=('gift', 'gift', 'coat')[i])
            F.awning(sx - 1.6, sx + 1.6, 3.42, 0, ('c' + 'abc'[i], 'cloth'), out=.62, drop=.36)
            r = at.text([names[i][0]], 2.0, .4, names[i][1], '#f6e3b0', border='#d0a050'); sign_board(k, at, r, dx - (.05 if i < 2 else -.05), 3.02, 1.45, .3, z=.02, frame=m)
            for x in (-1.45, 0, 1.45): F.window(c + x, f1 + .72, .95, 1.5, case='stucco', casez=.05, sill='stucco', muntin=(2, 3), shut=None, box=m if x == 0 else None)
            F.wall(cols[i], [(c - g / 2, 0), (c + g / 2, 0), (c + g / 2, ye + .3), (c - g / 2, ye + .3)])
            k.box('stucco', c - g / 2, c + g / 2, f1 - .02, f1 + .2, 0, .09, skip='z')
        for x in (-hw + .1, -hw + g, hw - g, hw - .1): k.box('stucco', x - .19, x + .19, .45, ye - .2, 0, .08, skip='zy')
    for n in 'RLB':
        h, M = fr[n]
        with k.at(M):
            F = Facade(k)
            xs = (-1.2, 1.2) if n != 'B' else (-6.3, -3.8, -1.3, 1.3, 3.8, 6.3)
            for x in xs: F.window(x, 1.2, .95, 1.35, case='stucco', sill='stucco'); F.window(x, f1 + .72, .95, 1.4, case='stucco', sill='stucco')
            if n != 'B': F.window(0, ye + .35, .8, 1.05, case='stucco', sill='stucco')
            F.wall({'R': 'mint', 'L': 'rosa', 'B': 'creme'}[n], rect(h, 0, ye + .3) if n == 'B' else rake(yr, s, hd, 0)); k.box('stucco', -h, h, f1 - .02, f1 + .2, 0, .09, skip='z')
    with k.at(RY(PI / 2)): gable(k, 0, -8.45, 8.45, yr, a, s, wall=hd, zf=hw, zb=-hw, purlins=(0,), th=.34, n=(10, 26), bargeh=.2, R=.35)
    for i in range(3): dormer(k, -hw + g * (i + .5), ye + .22, hd - .25, 1.75, 1.45, 2.4, wall=cols[i], s=.85, win=(.95, 1.15), case='stucco')
    for x in (-hw + g, hw - g): chimney(k, x, -.55, 7.6, 9.25, .75, .65)


@building(15)
def shop_timber(k):
    """an all-timber sports store: log walls, a glazed front under a deep porch on stone piers"""
    common(k, trim='#4d3019', soffit='#a87b4e', door='#6b4526', shut='#2d4f63')
    mat('logs', 'logs', 1.7, wtint('#b07a45', (.42, .345, .285)), rough=.82); woodset(k, 'shop', '#5b3a20', rough=.6)
    at = Atlas(k); hw, hd, s = 6.3, 4.35, .60; a = 5.35; f1 = 3.65; ye = 6.55; yr = ye + hd * s + .1; zc = -.45
    r = at.text(['SPORT'], 3.6, .75, '#1d3a4c', '#ffffff', border='#e3b04b'); r2 = at.text(['VERLEIH', 'SERVICE'], .95, .8, '#1d3a4c', '#ffffff', border='#e3b04b', px=280)
    with k.at(T(0, 0, zc)):
        fr = {n: (h, M) for n, h, M in sides(k, hw, hd)}
        plinth(k, hw, hd, .6, gaps=[('F', -6.2, 6.2)])
        for n in 'FRBL':
            h, M = fr[n]
            with k.at(M):
                F = Facade(k); G = Facade(k)
                if n == 'F':
                    k.box('ashlar', -6.3, 6.3, 0, .55, 0, 1.55, skip='z'); k.box('ashlar', -1.5, 1.5, 0, .28, 1.5, 1.85, skip='zy')
                    F.door(0, .55, 1.9, 2.45, leaf='door', case='shop', double=True, casew=.16, lamp=True)
                    for x in (-3.95, 3.95): shopfront(F, x, .55, 3.6, 2.5, n=3, show='ski')
                    for x in (-4.6, -2.7, 2.7, 4.6): G.window(x, f1 + .95, 1.0, 1.35, case='trim', shut='shut')
                else:
                    if n == 'B': F.door(2.0, .55, 1.1, 2.1, steps=2, lamp=False)
                    for x in ((-2.7, 0, 2.7) if n != 'B' else (-4.6, -1.6, 4.6)): F.window(x, 1.3, 1.1, 1.4, case='trim', shut='shut'); G.window(x, f1 + .95, 1.0, 1.35, case='trim', shut='shut')
                    if n in 'RL': G.window(0, ye + .75, .9, 1.0, case='trim')
                F.wall('stone' if n != 'F' else 'logs', rect(h, 0, f1)); G.wall('logs', rake(yr, s, hd, f1) if n in 'RL' else rect(h, f1, ye + .3))
                k.box('trim', -h - .08, h + .08, f1 - .13, f1 + .13, 0, .12, skip='z', bev=.02)
        cornerposts(k, hw - .05, hd - .05, 0, ye - .05, m='logs', w=.18); logends(k, hw, hd, f1 + .2, ye - .3)
        with k.at(RY(PI / 2)): gable(k, 0, -7.45, 7.45, yr, a, s, wall=hd, zf=hw, zb=-hw, purlins=(0, .55, 1), th=.42, n=(12, 22))
        # porch roof on stone piers
        z0, z1 = hd, hd + 1.75
        for q in (0,):
            P = [(-6.7, 3.15, z1), (6.7, 3.15, z1), (6.7, 3.85, z0), (-6.7, 3.85, z0)]; k.poly('shingle', P); k.poly('soffit_b', [(p[0], p[1] - .1, p[2]) for p in P[::-1]])
            k.box('trim', -6.72, 6.72, 2.98, 3.2, z1 - .02, z1 + .06, bev=.012)
            for x in (-6.7, 6.7): k.beam('trim', (x, 3.1, z1), (x, 3.8, z0), .06, .2)
            L = np.hypot(z1 - z0, .7)
            with k.at(T(0, 3.85, z0), RX(np.arctan2(.7, z1 - z0))): k.loaf(-6.62, 6.62, .0, L - .08, 0, .30, r=.32, nx=14)
        for x in (-6.1, -2.0, 2.0, 6.1):
            k.box('stone', x - .3, x + .3, 0, 1.75, z1 - .75, z1 - .15, skip='y'); k.box('ashlar', x - .36, x + .36, 1.75, 1.87, z1 - .81, z1 - .09, bev=.02)
            k.box('trim', x - .13, x + .13, 1.87, 2.95, z1 - .58, z1 - .32, skip='yY', bev=.02)
            for q in (-1, 1): k.beam('trim', (x + q * .1, 2.35, z1 - .45), (x + q * .7, 2.88, z1 - .45), .1, .12)
        k.box('trim', -6.6, 6.6, 2.86, 3.08, z1 - .57, z1 - .33, bev=.02)
        k.icicles((-6.5, 3.0, z1 + .03), (6.5, 3.0, z1 + .03), 30, lmax=.4)
        # cross gable
        zf = hd + 1.2; yg = 9.55
        with k.at(T(0, 0, zf)):
            G = Facade(k); G.window(-.75, f1 + .95, 1.05, 1.7, case='trim', muntin=(2, 3), lit=True); G.window(.75, f1 + .95, 1.05, 1.7, case='trim', muntin=(2, 3), lit=True); G.window(0, 7.35, .8, .85, case='trim')
            G.wall('soffit_v', rake(yg, .8, 1.85, f1)); k.box('trim', -1.9, 1.9, f1 - .1, f1 + .1, -.5, .08, bev=.02)
            sign_board(k, at, r, 0, 6.45, 2.5, .55, z=.02)
        for q in (-1, 1): P = [(q * 1.85, f1, 1), (q * 1.85, f1, zf), (q * 1.85, yg - 1.58, zf), (q * 1.85, yg - 1.58, 1)]; k.poly('soffit_b', P[::-1] if q > 0 else P)
        gable(k, 0, .0, zf + .55, yg, 2.6, .8, th=.36, R=.35, zf=zf, wall=1.85, purlins=(0, 1), ends='F', n=(8, 10), bargeh=.24, icicles=False, eaves='')
        chimney(k, 3.9, -1.3, 8.0, 10.2, .95, .8, m='stone')


@building(18)
def town_hall(k):
    """the town hall: a square plastered block, stone corners, a clock in its front gable and a bell turret"""
    common(k, trim='#4a3020', soffit='#80603f', door='#4c2f1c', shut='#8c2420', plaster='#fbf0d4')
    mat('stucco', 'plaster', 3, lin('#fffaf0'), rough=.9); mat('red', 'white', 1, lin('#a8231d'), rough=.85); mat('cloth', 'white', 1, lin('#f3ece0'), rough=.85)
    at = Atlas(k); hw, hd, s = 7.6, 5.95, .68; a = 6.65; f1, f2 = 4.0, 7.3; ye = 9.2; zc = -.6; yr = ye + hd * s + .1; pz = 6.35
    fr = {n: (h, M) for n, h, M in sides(k, hw, hd)}
    r = at.text(['GEMEINDEAMT'], 4.6, .6, '#efe4c9', '#5a2a1c', border='#a87f3e')
    with k.at(T(0, 0, zc)):
        plinth(k, hw, hd, 1.0, m='ashlar', gaps=[('F', -3.3, 3.3)])
        C = dict(case='stucco', casez=.07, sill='stucco', muntin=(2, 3))
        for n in 'FRBL':
            h, M = fr[n]
            with k.at(M):
                F = Facade(k); xs = {'F': (-5.6, 5.6), 'B': (-5.6, -2.8, 0, 2.8, 5.6)}.get(n, (-3.9, -1.3, 1.3, 3.9))
                if n == 'F': xs = (-6.35, -4.5, 4.5, 6.35)
                for x in xs:
                    F.window(x, 1.45, 1.1, 1.85, arch=.55, **{**C, 'case': 'ashlar', 'sill': 'ashlar'}); F.window(x, f1 + .85, 1.1, 1.9, shut=None if n == 'F' else 'shut', hood=True, **C); F.window(x, f2 + .45, .9, 1.05, **{**C, 'muntin': (2, 2)})
                if n in 'RL': F.window(0, ye + 1.0, 1.0, 1.4, arch=.5, **C)
                F.wall('plaster', rake(yr, s, hd, 0) if n in 'RL' else rect(h, 0, ye + .3))
                for y in (f1, f2): k.box('stucco', -h - .1, h + .1, y - .12, y + .12, 0, .12, skip='z', bev=.02)
                if n in 'FB': k.box('stucco', -h - .1, h + .1, ye - .45, ye - .1, 0, .25, skip='z', bev=.03)
        quoins(k, hw, hd, 1.05, ye - .5, h=.5)
        with k.at(RY(PI / 2)): gable(k, 0, -8.85, 8.85, yr, a, s, wall=hd, zf=hw, zb=-hw, purlins=(0, .55, 1), th=.44, n=(13, 24))
    pw = 3.4; yg = 12.95
    with k.at(T(0, 0, pz)):
        F = Facade(k)
        F.door(0, .9, 2.3, 2.75, leaf='door', case='ashlar', arch=1.15, double=True, steps=3, casew=.32)
        for x in (-2.35, 2.35): F.window(x, 1.45, .85, 1.85, arch=.42, **{**C, 'case': 'ashlar', 'sill': 'ashlar'})
        for x in (-2.2, 0, 2.2): F.window(x, f1 + (.06 if x == 0 else .85), 1.1, 2.7 if x == 0 else 1.9, door=x == 0, hood=x != 0, lit=True, **C)
        F.wall('plaster', rake(yg, .95, pw, 0))
        for y in (f1, f2 + .35): k.box('stucco', -pw - .1, pw + .1, y - .12, y + .12, 0, .12, skip='z', bev=.02)
        for q in (-1, 1):
            for j in range(16): k.box('ashlar', q * (pw + .03), q * (pw - (.62 if j % 2 else .38)), 1.05 + .5 * j + .012, 1.05 + .5 * (j + 1) - .012, -.2, .035, bev=.02)
            k.box('ashlar', q * pw - 2.1 * (q > 0) + .1 * q, q * pw + 2.1 * (q < 0) + .1 * q, 0, 1.0, 0, .12, skip='z')
        balcony(k, -1.35, 1.35, f1 + .06, .95, style='plain', step=.12, m='trim', rail='iron', flowers=False, joists=.7)
        with k.at(T(0, 0, .0)): sign_board(k, at, r, 0, f2 - .42 - .02, 3.4, .46, z=.03)
        with k.at(T(0, 9.35, .02)):
            ring = [(1.05 * np.cos(t), 1.05 * np.sin(t)) for t in np.linspace(0, 2 * PI, 36, endpoint=False)]
            k.prism('gold', ring, 0, .08, caps='Z'); k.prism('white', [(x * .92, y * .92) for x, y in ring], .06, .095, caps='Z')
            for j in range(12):
                with k.at(RZ(-j * PI / 6)): k.box('iron', -.04, .04, .68, .89, .09, .11, skip='z')
            with k.at(RZ(-PI * 2 * (10 + 10 / 60) / 12)): k.box('iron', -.05, .05, -.1, .54, .10, .125, skip='z')
            with k.at(RZ(-PI * 2 * 10 / 60)): k.box('iron', -.035, .035, -.12, .78, .12, .14, skip='z')
        for q in (-1, 1):   # flags
            k.beam('trim', (q * 1.75, f1 + .55, .05), (q * 2.05, f1 + 2.6, .75), .05, .05)
            P = np.array([(q * 1.98, f1 + 2.3, .66)]); X, Y, Z = [], [], []
            for sg in (1, -1):
                for e in range(3):
                    y1, y0 = f1 + 2.35 - .62 * e, f1 + 2.35 - .62 * (e + 1); t_ = lambda y: (y - f1 - .55) / 2.05
                    A = [(q * 1.99, y0, .68), (q * 1.99 + .52, y0, .68), (q * 1.99 + .52, y1, .68), (q * 1.99, y1, .68)]
                    k.poly(('red', 'cloth', 'red')[e], [(p[0], p[1], p[2] + .004 * sg) for p in (A if sg > 0 else A[::-1])])
    for q in (-1, 1): P = [(q * pw, 0, 4), (q * pw, 0, pz), (q * pw, yg - 3.33, pz), (q * pw, yg - 3.33, 4)]; k.poly('plaster', P[::-1] if q > 0 else P)
    gable(k, 0, .4, pz + .6, yg, 4.05, .95, th=.38, R=.4, zf=pz, wall=pw, purlins=(), ends='F', n=(9, 13), bargeh=.26, icicles=False)
    # bell turret
    with k.at(T(0, 0, -.2)):
        y0 = yr - .5; w = .85
        k.box('plaster', -w - .12, w + .12, y0 - .6, y0 + .8, -w - .12, w + .12, skip='yY'); k.box('stucco', -w - .24, w + .24, y0 + .8, y0 + .95, -w - .24, w + .24, bev=.02)
        for p in (-1, 1):
            for q in (-1, 1): k.box('trim', p * w - .1, p * w + .1, y0 + .95, y0 + 2.1, q * w - .1, q * w + .1, skip='yY')
        k.box('trim', -w - .14, w + .14, y0 + 2.05, y0 + 2.25, -w - .14, w + .14, bev=.02)
        k.lathe('gold', [(.36, y0 + 1.15), (.31, y0 + 1.25), (.22, y0 + 1.6), (.12, y0 + 1.75), (.01, y0 + 1.8)], seg=12); k.box('iron', -.03, .03, y0 + 1.75, y0 + 2.1, -.03, .03)
        k.lathe('copper', [(1.42, y0 + 2.2), (1.2, y0 + 2.36), (.62, y0 + 2.62), (.5, y0 + 2.8)], seg=16)
        k.lathe('snow', [(1.4, y0 + 2.26), (1.2, y0 + 2.43), (.7, y0 + 2.66), (.5, y0 + 2.8)], seg=16); k.lathe('copper', [(.5, y0 + 2.8), (.66, y0 + 3.02), (.6, y0 + 3.25), (.3, y0 + 3.5), (.1, y0 + 3.75), (.05, y0 + 4.2)], seg=16)
        k.lathe('snow', [(.605, y0 + 3.26), (.52, y0 + 3.38), (.3, y0 + 3.54), (.11, y0 + 3.76)], seg=16); k.lathe('gold', [(.01, y0 + 4.05), (.1, y0 + 4.15), (.01, y0 + 4.26)], seg=8)
    chimney(k, 5.2, -2.0, yr - 2.2, yr + .55, .95, .8)


def block(k, hw, hd, fl, ye, roof=None, base='plaster', wall='soffit_v', dz=.06, xs={}, win=(1.1, 1.4), case='trim', shut='shut', sides_='FRBL', gab='', yr=0, s=0, first=None, band='trim', sill=.92, base_case=None, attic=None, dy=0.0):
    """a walled box: fl the floor lines (the first storey in `base`, the rest in `wall`), rows of windows at xs[side];
    gab: the sides whose wall runs up into the gable. Returns the facades' frames"""
    fr = {n: (h, M) for n, h, M in sides(k, hw, hd)}
    for n in sides_:
        h, M = fr[n]
        with k.at(M):
            for j in range(len(fl)):
                y0 = fl[j]; last = j == len(fl) - 1; y1 = ye if last else fl[j + 1]
                F = Facade(k, 0 if j == 0 and base != wall else dz)
                for x in xs.get((n, j), xs.get(n, ())): F.window(x, y0 + (sill if j else sill + .35), *win, case=(base_case or case) if j == 0 else case, shut=shut if (j or base_case is None) else None, muntin=(2, 3) if win[1] > 1.3 else (2, 2), sill='ashlar' if j == 0 else 'trim')
                if last and n in gab:
                    for x, y in attic or (): F.window(x, y, win[0] * .85, win[1] * .85, case=case, sill='trim')
                    F.wall(base if j == 0 else wall, rake(yr, s, h, y0))
                else: F.wall(base if j == 0 else wall, rect(h, y0, y1 + (.3 if last else 0)))
                if j: k.box(band, -h - .08, h + .08, y0 - .13, y0 + .13, 0, dz + .10, skip='z', bev=.02)
    return fr


@building(34)
def hotel_lodge(k):
    """a grand mountain lodge: a long house with two gabled wings and a glazed hall behind a timbered porch"""
    common(k, trim='#3d2618', soffit='#8b6238', door='#4c2f1c', shut='#2d4a36')
    woodset(k, 'shop', '#3a2417', rough=.6); mat('logs', 'logs', 1.9, wtint('#8f6238', (.42, .345, .285)), rough=.85)
    at = Atlas(k); fl = [0, 4.0, 7.1]; r = at.text(['LODGE'], 4.6, .85, '#24382a', '#f3dca0', border='#c99b49')
    # the long house
    hw, hd, s = 14.2, 5.6, .72; ye = 9.6; yr = ye + hd * s + .1; zc = -7.9
    with k.at(T(0, 0, zc)):
        plinth(k, hw, hd, 1.0)
        fr = block(k, hw, hd, fl, ye, base='stone', wall='logs', xs={'B': (-12, -9, -6, -3, 0, 3, 6, 9, 12), 'R': (-3.6, 0, 3.6), 'L': (-3.6, 0, 3.6)}, sides_='BRL', gab='RL', yr=yr, s=s, attic=[(-1, 10.4), (1, 10.4)], base_case='ashlar')
        cornerposts(k, hw, hd, 4, ye - .1, w=.34)
        with k.at(RY(PI / 2)): gable(k, 0, -16.6, 16.6, yr, 6.9, s, wall=hd, zf=hw, zb=-hw, purlins=(0, .55, 1), th=.55, n=(13, 34), R=.6)
        for x in (-6.3, 6.3): chimney(k, x, -1.6, yr - 1.8, yr + 2.3, 1.5, 1.2, m='stone')
        with k.at(fr['B'][1]): balcony(k, -8, 8, 7.16, 1.3, z=.06, style='board', flowers=False)
    # wings
    for q in (-1, 1):
        w, d = 5.1, 6.4; yw = 13.7; sw = .74; z = 3.5
        with k.at(T(q * 9.1, 0, z)):
            plinth(k, w, d, 1.0)
            fr = block(k, w, d, fl, yw - w * sw - .1, base='stone', wall='logs', xs={('F', 0): (), ('F', 1): (-3.6, 3.6), ('F', 2): (-3.4, 3.4), 'R': (-3.4, 0, 3.4) if q > 0 else (4.2,), 'L': (-3.4, 0, 3.4) if q < 0 else (-4.2,)}, sides_='RL', yr=yw, s=sw, base_case='ashlar')
            with k.at(fr['F'][1]):
                F = Facade(k)
                for x in (-3.1, 0, 3.1): F.window(x, 1.2, 1.9, 2.1, arch=.7, case='ashlar', muntin=(3, 3), lit=True, sill='ashlar')
                F.wall('stone', rect(w, 0, 4.0))
                for j, y in enumerate((4.0, 7.1)):
                    G = Facade(k, .06)
                    for x in (-3.3, -1.1, 1.1, 3.3): G.window(x, y + (.06 if abs(x) < 2 else .92), 1.2, 2.3 if abs(x) < 2 else 1.4, case='trim', door=abs(x) < 2, muntin=(2, 3), shut=None)
                    if j:
                        for x in (-.95, .95): G.window(x, 10.5, 1.05, 1.3, case='trim')
                    G.wall('logs', rake(yw, sw, w, y) if j else rect(w, y, 7.1)); k.box('trim', -w - .1, w + .1, y - .14, y + .14, 0, .18, skip='z', bev=.02)
                balcony(k, -w + .1, w - .1, 4.05, 1.35, z=.06, style='board'); balcony(k, -3.0, 3.0, 7.15, 1.2, z=.06, style='board')
            cornerposts(k, w, d, 4, yw - w * sw - .3, w=.32)
            gable(k, 0, -9, d + 1.75, yw, 6.45, sw, wall=w, zf=d + .06, purlins=(0, .55, 1), ends='F', th=.52, n=(12, 18), R=.55)
            truss(k, 0, yw - .2, 6.4, sw, d + 1.4, drop=1.9)
    # the hall
    w = 3.95; zh = 8.7; yh = 11.4; sh = .8
    with k.at(T(0, 0, zh)):
        F = Facade(k); F.door(0, .8, 2.6, 2.7, leaf='door', case='trim', double=True, steps=2, casew=.24, lamp=True)
        for x in (-2.6, 2.6): F.window(x, 1.3, 1.5, 2.3, case='ashlar', muntin=(2, 3), lit=True, sill='ashlar')
        F.wall('stone', rect(w, 0, 5.0)); G = Facade(k, .06)
        for x in (-2.35, -.8, .8, 2.35): G.window(x, 5.35, 1.35, 2.3 if abs(x) > 1 else 3.6, case='trim', muntin=(2, 4), lit=True, frame='trim', curtain=False)
        G.wall('logs', rake(yh, sh, w, 5.0)); k.box('trim', -w - .1, w + .1, 4.86, 5.14, 0, .2, skip='z', bev=.02)
    for q in (-1, 1): P = [(q * w, 0, 0), (q * w, 0, zh), (q * w, yh - w * sh - .1, zh), (q * w, yh - w * sh - .1, 0)]; k.poly('stone', P[::-1] if q > 0 else P)
    gable(k, 0, -6, zh + 1.3, yh, 4.9, sh, wall=w, zf=zh + .06, purlins=(0, 1), ends='F', th=.48, n=(10, 18), R=.5)
    # porch
    zp = 13.7; yp = 6.3; sp = .62; pw = 4.3
    for q in (-1, 1):
        for z in (10.4, 13.1):
            x = q * 3.5; k.box('stone', x - .5, x + .5, 0, 2.1, z - .5, z + .5, skip='y'); k.box('ashlar', x - .58, x + .58, 2.1, 2.26, z - .58, z + .58, bev=.02); k.box('trim', x - .22, x + .22, 2.26, 3.75, z - .22, z + .22, skip='yY', bev=.03)
            k.beam('trim', (x, 2.8, z), (x - q * 1.2, 3.75, z), .18, .22)
        k.box('trim', q * 3.5 - .2, q * 3.5 + .2, 3.62, 3.98, zh, zp - .2, bev=.02)
    k.box('trim', -4.0, 4.0, 3.65, 4.02, 12.92, 13.28, bev=.03); k.box('trim', -.16, .16, 4.0, yp - .3, 12.95, 13.25, bev=.02)
    for q in (-1, 1): k.beam('trim', (q * .1, 4.2, 13.1), (q * 1.9, 5.0, 13.1), .18, .22)
    gable(k, 0, zh, zp, yp, pw, sp, purlins=(), ends='F', th=.42, n=(9, 10), R=.45, icicles=False); k.icicles((-4.35, 3.45, 9), (-4.35, 3.45, 13.6), 14); k.icicles((4.35, 3.45, 9), (4.35, 3.45, 13.6), 14)
    with k.at(T(0, 0, 13.28)): sign_board(k, at, r, 0, 3.5, 3.6, .62, z=.02)
    k.box('ashlar', -3.1, 3.1, 0, .42, zh, 13.0, skip='yz')
    k.box('ashlar', -2.4, 2.4, 0, .22, 12.9, 14.0, skip='yz')


@building(13)
def chalet_classic(k):
    """the family chalet: honey-coloured logs on a white ground floor, balconies right across"""
    common(k, trim='#5e3a1f', soffit='#b98a55', door='#5e3a1f', shut='#8f1f1a', plaster='#fffaf0'); mat('logs', 'logs', 1.7, wtint('#a56f40', (.42, .345, .285)), rough=.8)
    hw, hd, a, s, yr, D = 5.0, 4.95, 6.5, .42, 8.75, 6.35
    plinth(k, hw, hd, .8, gaps=[('F', -1.0, 1.0)]); ye = yr - hw * s - .1
    fr = block(k, hw, hd, [0, 3.2], ye, wall='logs', dz=.08, xs={'B': (-3.2, 0, 3.2), 'R': (-3.1, 0, 3.1), 'L': (-3.1, 0, 3.1)}, sides_='RBL', gab='B', yr=yr, s=s)
    with k.at(fr['F'][1]):
        F = Facade(k); F.door(0, .75, 1.15, 2.1, leaf='door', case='trim', casew=.16, steps=2)
        for x in (-3.3, 3.3): F.window(x, 1.2, 1.25, 1.35, case='trim', shut='shut')
        F.wall('plaster', rect(hw, 0, 3.2)); G = Facade(k, .08)
        for x in (-3.5, 3.5): G.window(x, 4.1, 1.05, 1.3, case='trim', shut='shut')
        for x in (-1.1, 1.1): G.window(x, 3.28, 1.2, 2.15, case='trim', door=True, muntin=(2, 3), lit=True)
        G.window(0, 6.5, 1.1, 1.15, case='trim', shut='shut'); G.wall('logs', rake(yr, s, hw, 3.2)); k.box('trim', -hw - .1, hw + .1, 3.06, 3.32, 0, .18, skip='z', bev=.02)
        balcony(k, -hw - .5, hw + .5, 3.24, 1.2, z=.08, style='tyrol'); balcony(k, -1.6, 1.6, 6.05, .8, z=.08, style='tyrol')
    cornerposts(k, hw - .03, hd - .03, 3.2, ye - .1, m='logs', w=.24); logends(k, hw + .08, hd + .08, 3.4, ye - .3)
    gable(k, 0, -D, D, yr, a, s, wall=hw, zf=hd + .08, zb=-hd - .08, purlins=(0, .5, 1), th=.5, n=(12, 20), R=.55)
    chimney(k, 2.0, -1.8, 7.2, 8.95, .85, .7, m='stone')


@building(13)
def chalet_modern(k):
    """a contemporary chalet: dark standing larch over stone, one great glazed gable"""
    common(k, trim='#2a211c', soffit='#b58a5a', door='#2a211c', shut='#2a211c'); mat('slat_v', 'boards', 1.25, wtint('#6e5038', (.47, .40, .34)), rough=.85, turn=True)
    woodset(k, 'dark', '#26211e', rough=.5); hw, hd, a, s, yr, D = 5.2, 4.9, 6.5, .36, 7.0, 6.4; ye = yr - hw * s - .1
    plinth(k, hw, hd, .3, m='ashlar', gaps=[('F', -5.2, 5.2)])
    fr = block(k, hw, hd, [0, 2.95], ye, base='stone', wall='slat_v', xs={'B': (-3.2, 0, 3.2), 'R': (-2.8, 1.6), 'L': (-2.8, 1.6)}, win=(1.5, 1.35), case='dark', shut=None, sides_='RBL', gab='B', yr=yr, s=s, band='dark', sill=.75)
    with k.at(fr['F'][1]):
        k.box('ashlar', -5.3, 5.3, 0, .4, 0, 1.3, skip='z'); F = Facade(k); F.door(-3.6, .4, 1.25, 2.2, leaf='door', case='dark', casew=.1, lamp=True)
        F.window(1.5, .46, 5.2, 2.2, case='dark', frame='dark', muntin=(4, 1), door=True, lit=True); F.wall('stone', rect(hw, 0, 2.95)); G = Facade(k, .06)
        w = 1.35
        for x in (-1.5 * w, -.5 * w, .5 * w, 1.5 * w): G.window(x, 3.05, w - .1, 2.25, case='dark', frame='dark', muntin=(1, 1), door=True, lit=True, casez=.05)
        for q in (-1, 1):   # the lights that follow the roof
            x0, x1, y0 = q * .06, q * 2 * w, 5.48; u = lambda x: yr - abs(x) * s - .62
            P = [(x0, y0, .10), (x1, y0, .10), (x1, u(x1), .10), (x0, u(x0), .10)]; k.poly('glass', P if q > 0 else P[::-1], uv=[(0, 1), (1, 1), (1, 0), (0, 0)])
            for A, B_ in ((P[0], P[1]), (P[1], P[2]), (P[2], P[3]), (P[3], P[0])): k.beam('dark', (A[0], A[1], .11), (B_[0], B_[1], .11), .10, .10)
        for x in (-4.1, 4.1): G.window(x, 3.75, 1.2, 1.5, case='dark', frame='dark', muntin=(1, 1))
        G.wall('slat_v', rake(yr, s, hw, 2.95)); balcony(k, -hw - .2, hw + .2, 3.0, 1.35, z=.06, style='plain', step=.13, m='trim', rail='trim', flowers=False)
    cornerposts(k, hw, hd, 2.95, ye, m='dark', w=.2)
    gable(k, 0, -D, D, yr, a, s, wall=hw, zf=hd + .06, zb=-hd - .06, purlins=(0, 1), th=.5, n=(12, 20), R=.55, bargeh=.26, scallop=0, m='trim')
    k.box('stone', 2.6, 3.8, 0, 7.05, -hd - .55, -hd + .1, skip='y'); chimney(k, 2.4, -1.6, 6.0, 7.05, 1.0, .8, m='stone')


@building(11)
def chalet_stone(k):
    """a rubble-stone mountain house with a timbered top storey"""
    common(k, trim='#43291a', soffit='#8b6238', door='#43291a', shut='#2f5a3a'); hw, hd, a, s, yr, D = 4.25, 4.5, 5.5, .62, 9.15, 5.75; ye = yr - hw * s - .1
    plinth(k, hw, hd, .6, gaps=[('F', -1.0, 1.0)])
    xs = {'B': (-2.6, 0, 2.6), 'R': (-2.7, 0, 2.7), 'L': (-2.7, 0, 2.7)}
    fr = block(k, hw, hd, [0, 3.2], 5.7, base='stone', wall='stone', dz=0, xs=xs, sides_='RBL', case='ashlar', win=(1.0, 1.3), band='ashlar')
    with k.at(fr['F'][1]):
        F = Facade(k); F.door(0, .75, 1.2, 2.2, leaf='door', case='ashlar', arch=.6, casew=.22, steps=2, hood='trim')
        for x in (-2.75, 2.75): F.window(x, 1.25, 1.05, 1.35, case='ashlar', shut='shut', sill='ashlar', box='trim')
        for x in (-2.75, 2.75): F.window(x, 4.0, 1.0, 1.25, case='ashlar', shut='shut', sill='ashlar')
        F.window(0, 3.95, 1.0, 1.25, case='ashlar', sill='ashlar'); F.wall('stone', rect(hw, 0, 5.7))
    for n in 'FBRL':
        with k.at(fr[n][1]):
            h = fr[n][0]; G = Facade(k, .1)
            if n in 'FB':
                for x in ((-1.0, 1.0) if n == 'F' else (0,)): G.window(x, 6.35 if n == 'B' else 6.1, 1.0, 1.2 if n == 'B' else 1.7, case='trim', shut=None, door=n == 'F')
                G.wall('soffit_v', rake(yr, s, h, 5.7))
            else: G.wall('soffit_v', rect(h, 5.7, ye))
            k.box('trim', -h - .15, h + .15, 5.55, 5.85, 0, .2, skip='z', bev=.02)
            if n == 'F': balcony(k, -2.4, 2.4, 5.9, 1.0, z=.1, style='tyrol')
    gable(k, 0, -D, D, yr, a, s, wall=hw, zf=hd + .1, zb=-hd - .1, purlins=(0, .55, 1), th=.44, n=(12, 18)); chimney(k, 1.9, -1.5, 7.5, 9.45, .9, .8, m='stone')


@building(8)
def chalet_small(k):
    """a little log cabin with a covered porch"""
    common(k, trim='#4a2f1c', soffit='#94693f', door='#7a2a1c', shut='#7a2a1c'); mat('logs', 'logs', 1.7, wtint('#7d5434', (.42, .345, .285)), rough=.88)
    hw, hd, a, s, yr = 3.05, 3.1, 4.0, .66, 6.15; ye = yr - hw * s - .1; zc = -1.0
    with k.at(T(0, 0, zc)):
        plinth(k, hw, hd, .6, gaps=[('F', -3.0, 3.0)])
        fr = block(k, hw, hd, [0], ye, base='logs', wall='logs', dz=0, xs={'R': (-1.5, 1.4), 'L': (-1.5, 1.4), 'B': (0,)}, sides_='RBL', gab='B', yr=yr, s=s, win=(.95, 1.1), sill=.85)
        with k.at(fr['F'][1]):
            F = Facade(k); F.door(-.0, .6, 1.05, 2.05, leaf='door', case='trim', casew=.14)
            for x in (-1.95, 1.95): F.window(x, 1.4, .95, 1.1, case='trim', shut=None, box='trim')
            F.window(0, 3.95, .9, .95, case='trim', shut='shut'); F.wall('logs', rake(yr, s, hw, 0))
            k.box('soffit_b', -hw, hw, .1, .6, 0, 1.75, skip='z'); k.box('ashlar', -.9, .9, 0, .32, 1.7, 2.1, skip='zy')
            for x in (-2.9, -1.0, 1.0, 2.9): k.box('trim', x - .09, x + .09, .6, 2.95, 1.45, 1.63, skip='yY', bev=.015)
            for x in (-2.9, 2.9): k.beam('trim', (x, 2.2, 1.54), (x * .74, 2.85, 1.54), .09, .1)
            for p, q in ((-2.9, -1.0), (1.0, 2.9)):
                k.box('trim', p, q, 1.42, 1.52, 1.48, 1.6); k.box('trim', p, q, .75, .83, 1.51, 1.57); k.loaf(p + .1, q - .1, 1.47, 1.61, 1.52, .07, lite=True)
                for i in range(9): c = p + .17 + (q - p - .34) * i / 8; k.box('trim', c - .03, c + .03, .83, 1.42, 1.52, 1.56, skip='yY')
            k.box('trim', -hw, hw, 2.9, 3.12, 1.43, 1.65, bev=.02)
        cornerposts(k, hw - .03, hd - .03, 0, ye - .1, m='logs', w=.24); logends(k, hw, hd, .7, ye - .3, step=.32)
        gable(k, 0, -4.45, hd + 2.4, yr, a, s, wall=hw, zf=hd, zb=-hd, purlins=(0, 1), th=.44, n=(10, 18), R=.42)
        k.box('stone', 1.0, 2.0, 0, 5.4, -hd - .5, -hd + .1, skip='y'); chimney(k, 1.5, -hd - .2, 4.6, 6.1, .85, .6, m='stone')


@building(20)
def sports_shop(k):
    """the big ski store: a timber hall with a glazed, laminated-beam gable"""
    common(k, trim='#5a3b22', soffit='#c0935c', door='#22333d', shut='#22333d'); woodset(k, 'dark', '#1f2a31', rough=.5); mat('slat_v', 'boards', 1.6, wtint('#9b6c3f', (.47, .40, .34)), rough=.85, turn=True)
    at = Atlas(k); r = at.text(['SKI & SPORT'], 7.2, 1.0, '#14303d', '#ffffff', border='#e3b04b'); r2 = at.text(['SKI SERVICE'], 3.2, .5, '#14303d', '#ffffff'); r3 = at.text(['VERLEIH'], 3.2, .5, '#14303d', '#ffffff')
    hw, hd, a, s, yr, D = 8.2, 6.9, 10.0, .50, 13.3, 8.2; ye = yr - hw * s - .1
    plinth(k, hw, hd, .6, gaps=[('F', -8.2, 8.2)])
    fr = block(k, hw, hd, [0, 4.2], ye, base='stone', wall='slat_v', xs={'B': (-5.6, -1.9, 1.9, 5.6), 'R': (-4.6, -1.5, 1.5, 4.6), 'L': (-4.6, -1.5, 1.5, 4.6)}, win=(1.7, 1.5), case='dark', shut=None, sides_='RBL', gab='B', yr=yr, s=s, sill=1.0)
    with k.at(fr['F'][1]):
        k.box('ashlar', -8.3, 8.3, 0, .5, 0, 1.0, skip='z'); k.box('ashlar', -2.0, 2.0, 0, .26, .95, 1.35, skip='zy')
        F = Facade(k); F.door(0, .5, 2.4, 2.7, leaf='dark', case='dark', double=True, casew=.16)
        for x in (-5.0, 5.0): F.window(x, .75, 5.4, 2.75, frame='dark', case='dark', muntin=(4, 1), lit=True, glass='show_ski' if x < 0 else 'show_coat', curtain=False, sill='ashlar', snow=False)
        F.wall('stone', rect(hw, 0, 4.2)); G = Facade(k, .06); g = 2.0
        for i in range(-3, 3):
            x = g * (i + .5); h = 2.4; G.window(x, 5.95, g - .14, h, frame='dark', case='dark', muntin=(1, 2), lit=True, curtain=False, sill=None, casez=.04)
            if abs(x) < 4: G.window(x, 8.6, g - .14, 1.45, frame='dark', case='dark', muntin=(1, 1), lit=True, curtain=False, sill=None, casez=.04)
            if abs(x) < 2: G.window(x, 10.3, g - .14, 1.35, frame='dark', case='dark', muntin=(1, 1), lit=True, curtain=False, sill=None, casez=.04)
        G.wall('slat_v', rake(yr, s, hw, 4.2)); sign_board(k, at, r, 0, 4.72, 6.4, .85, z=.1)
        # canopy
        k.box('trim', -8.5, 8.5, 3.98, 4.28, 1.55, 1.75, bev=.02); k.box('soffit_b', -8.5, 8.5, 4.12, 4.26, 0, 1.6, skip='z'); k.loaf(-8.45, 8.45, .15, 1.72, 4.27, .34, r=.35, nx=16)
        for x in (-8.1, -2.7, 2.7, 8.1): k.box('trim', x - .14, x + .14, .5, 4.0, 1.38, 1.66, skip='yY', bev=.02) if abs(x) > 3 else k.beam('trim', (x, 3.1, .02), (x, 4.0, 1.4), .14, .18)
        k.icicles((-8.4, 4.0, 1.72), (8.4, 4.0, 1.72), 34, lmax=.4)
        for x, q in ((-5.0, r2), (5.0, r3)):
            with k.at(T(0, 0, 1.75)): k.quad('sign', (x - 1.3, 3.96, .02), (x + 1.3, 3.96, .02), (x + 1.3, 4.36, .02), (x - 1.3, 4.36, .02), uv=at.uv(q)); k.box('dark', x - 1.35, x + 1.35, 3.92, 4.4, -.02, .01, skip='z')
        for q in (-1, 1): k.beam('trim', (q * 8.0, 4.4, 1.0), (q * 8.9, ye - .25, 1.0), .22, .3)
    cornerposts(k, hw, hd, 4.2, ye - .1, w=.3)
    gable(k, 0, -D, D, yr, a, s, wall=hw, zf=hd + .06, zb=-hd - .06, purlins=(0, .35, .7, 1), th=.5, n=(15, 26), R=.55, bargeh=.38, scallop=0)
    chimney(k, 4.2, -3, 10.6, 13.35, 1.1, .9, m='stone')


@building(17)
def restaurant_stube(k):
    """the Stube: stone below, dark old timber above, lit windows, a terrace balcony on heavy posts"""
    common(k, trim='#3a2417', soffit='#7a5533', door='#4b2c1a', shut='#9a231c'); mat('logs', 'logs', 1.8, wtint('#5f3f29', (.42, .345, .285)), rough=.9)
    at = Atlas(k); r = at.text(['RESTAURANT'], 4.6, .72, '#2c1b10', '#f3d79a', border='#c99b49'); r2 = at.text(['Stube'], 1.1, .75, '#2c1b10', '#f3d79a', border='#c99b49', kind='italic', px=280)
    hw, hd, a, s, yr, D = 7.1, 5.9, 8.5, .54, 13.7, 7.1; f1, f2 = 3.9, 7.1; ye = yr - hw * s - .1
    plinth(k, hw, hd, 1.0, m='ashlar', gaps=[('F', -1.5, 1.5)])
    fr = block(k, hw, hd, [0, f1, f2], ye, base='stone', wall='logs', dz=.08, xs={'B': (-5, -1.7, 1.7, 5), 'R': (-4, -1.35, 1.35, 4), 'L': (-4, -1.35, 1.35, 4)}, sides_='RBL', gab='B', yr=yr, s=s, base_case='ashlar', attic=[(0, 10.6)])
    with k.at(fr['F'][1]):
        F = Facade(k); F.door(0, .85, 1.9, 2.5, leaf='door', case='ashlar', arch=.95, double=True, steps=3, casew=.28)
        for x in (-5.4, -3.1, 3.1, 5.4): F.window(x, 1.35, 1.5, 1.7, case='ashlar', muntin=(3, 3), lit=True, sill='ashlar', box='trim')
        F.wall('stone', rect(hw, 0, f1)); G = Facade(k, .08)
        for x in (-5.4, -3.2, -1.1, 1.1, 3.2, 5.4): d = abs(x) < 4; G.window(x, f1 + (.08 if d else .95), 1.15, 2.3 if d else 1.4, door=d, muntin=(2, 3), case='trim', lit=True if d else None, shut=None if d else 'shut')
        G.wall('logs', rect(hw, f1, f2)); k.box('trim', -hw - .1, hw + .1, f1 - .15, f1 + .15, 0, .2, skip='z', bev=.02); G = Facade(k, .08)
        for x in (-4.6, -1.5, 1.5, 4.6): d = abs(x) < 2; G.window(x, f2 + (.08 if d else .9), 1.05, 2.2 if d else 1.3, door=d, muntin=(2, 3), case='trim', shut=None if d else 'shut')
        G.window(0, 10.7, 1.0, 1.15, case='trim', shut='shut'); G.wall('logs', rake(yr, s, hw, f2)); k.box('trim', -hw - .1, hw + .1, f2 - .14, f2 + .14, 0, .2, skip='z', bev=.02)
        balcony(k, -hw + .1, hw - .1, f1 + .05, 1.4, z=.08, style='tyrol', posts=(-6.6, 6.6), roofy=ye - .05 - .62 + .6); balcony(k, -3.0, 3.0, f2 + .05, 1.1, z=.08, style='tyrol')
        with k.at(T(0, 0, 1.55)): sign_board(k, at, r, 0, f1 - .84, 3.9, .66, t=.05)
        hanging_sign(k, at, r2, -6.75, 1.75, 1.05, .72, out=1.35)
        for x in (-4.25, 4.25): lantern(k, x, 2.2, 0)
    cornerposts(k, hw - .03, hd - .03, f1, ye - .1, m='logs', w=.24); logends(k, hw + .08, hd + .08, f1 + .2, ye - .3)
    gable(k, 0, -D, D, yr, a, s, wall=hw, zf=hd + .08, zb=-hd - .08, purlins=(0, .5, 1), th=.46, n=(14, 22)); truss(k, 0, yr - .2, a, s, D - .3, drop=1.5)
    chimney(k, 3.0, -2.6, 11.6, 14.0, 1.0, .85, m='stone')


@building(14)
def apartment_lodge(k):
    """holiday flats: white plaster, a timber top, a loggia of balconies up the middle"""
    common(k, trim='#4f311d', soffit='#a37545', door='#4f311d', shut='#50606a', plaster='#fbf4e6'); hw, hd, a, s, yr, D = 5.8, 4.3, 7.0, .50, 15.75, 5.3; f = [0, 3.3, 6.2, 9.1]; ye = yr - hw * s - .1
    plinth(k, hw, hd, 1.0, gaps=[('F', -1.2, 1.2)])
    for n, h, M in sides(k, hw, hd):
        with k.at(M):
            F = Facade(k); G = Facade(k, .06); g = n in 'FB'
            xs = (-4.3, 4.3) if n == 'F' else (-4.2, -1.4, 1.4, 4.2) if g else (-2.6, 0, 2.6)
            for j in range(4):
                for x in xs: (F if j < 3 else G).window(x, f[j] + (.95 if j else 1.3), 1.05, 1.35, case='trim', shut='shut' if n == 'F' or x else None)
            if n == 'F':
                F.door(0, .8, 1.6, 2.2, leaf='door', case='trim', double=True, steps=2, casew=.18)
                for j in (1, 2, 3):
                    for x in (-1.6, 0, 1.6): (F if j < 3 else G).window(x, f[j] + .08, 1.35, 2.25, case='trim', door=True, muntin=(2, 1), frame='trim', lit=None if x else True)
                for x in (-1.0, 1.0): G.window(x, 12.55, .95, 1.2, case='trim')
            elif g: G.window(0, 12.5, 1.0, 1.2, case='trim')
            F.wall('plaster', rect(h, 0, f[3])); G.wall('soffit_v', rake(yr, s, hw, f[3]) if g else rect(h, f[3], ye)); k.box('trim', -h - .1, h + .1, f[3] - .14, f[3] + .12, 0, .16, skip='z', bev=.02)
            if n == 'F':
                for j in (1, 2, 3): balcony(k, -2.75, 2.75, f[j] + .04, 1.05, z=.06 if j == 3 else 0, style='board', flowers=j != 2)
                for x in (-2.66, 2.66): k.box('trim', x - .1, x + .1, f[1], 12.2, .98, 1.16, skip='yY', bev=.02)
                k.box('trim', -2.8, 2.8, 12.0, 12.22, .96, 1.18, bev=.02); [k.box('trim', x - .09, x + .09, 12.02, 12.2, 0, 1.0) for x in (-2.66, 2.66)]
    cornerposts(k, hw, hd, f[3] + .1, ye - .1, w=.24)
    gable(k, 0, -D, D, yr, a, s, wall=hw, zf=hd + .06, zb=-hd - .06, purlins=(0, .55, 1), th=.44, n=(12, 18)); chimney(k, 2.4, -1.6, 14.2, 16.0, .9, .8)


@building(24)
def apartment_modern(k):
    """the new flats: pale plaster and larch slats, long balconies, big panes"""
    common(k, trim='#4a3626', soffit='#b0804c', door='#2a2f33', shut='#2a2f33', plaster='#f4efe4'); woodset(k, 'dark', '#262b2f', rough=.5); mat('slat_v', 'boards', 1.5, wtint('#a4703f', (.47, .40, .34)), rough=.85, turn=True)
    hw, hd, a, s, yr, D = 10.0, 7.6, 12.0, .40, 17.1, 9.0; f = [0, 3.6, 6.7, 9.8]; ye = yr - hw * s - .1
    plinth(k, hw, hd, 1.0, gaps=[('F', -1.9, 1.9)])
    for n, h, M in sides(k, hw, hd):
        with k.at(M):
            F = Facade(k); G = Facade(k, .06); g = n in 'FB'; W = dict(case='dark', frame='dark', sill='ashlar', muntin=(2, 1))
            for j in range(4):
                H = F if j < 3 else G
                if n == 'F' and j:
                    for x in (-7.7, -4.6, 4.6, 7.7): H.window(x, f[j] + .08, 2.3, 2.3, case='dark', frame='dark', door=True, muntin=(2, 1))
                    H.window(0, f[j] + .7, 2.6, 1.7, **W)
                else:
                    for x in ((-7.7, -4.6, 4.6, 7.7) if n == 'F' else (-7.5, -2.5, 2.5, 7.5) if g else (-5, -1.7, 1.7, 5)): H.window(x, f[j] + (.8 if j else 1.35), 1.7, 1.55, **W)
            if n == 'F': F.door(0, .85, 2.6, 2.4, leaf='dark', case='dark', double=True, steps=2, casew=.16)
            if g: [G.window(x, 13.15, 1.5, 1.5, **W) for x in (-1.0, 1.0)]
            F.wall('plaster', rect(h, 0, f[3])); G.wall('slat_v', rake(yr, s, hw, f[3]) if g else rect(h, f[3], ye)); k.box('trim', -h - .1, h + .1, f[3] - .14, f[3] + .12, 0, .16, skip='z', bev=.02)
            if n == 'F':
                for j in (1, 2, 3):
                    for q in (-1, 1): balcony(k, *sorted((q * 2.6, q * 9.9)), f[j] + .04, 1.45, z=.06 if j == 3 else 0, style='plain', step=.16, flowers=j == 2)
                for q in (-1, 1):
                    for x in (2.75, 9.75): k.box('trim', q * x - .11, q * x + .11, f[1], 12.9 if x > 5 else 11.0, 1.36, 1.58, skip='yY', bev=.02)
                k.box('slat_v', -1.65, 1.65, 3.5, 4.0, 0, .12, skip='z')
    cornerposts(k, hw, hd, f[3] + .1, ye - .1, w=.26)
    gable(k, 0, -D, D, yr, a, s, wall=hw, zf=hd + .06, zb=-hd - .06, purlins=(0, .35, .7, 1), th=.5, n=(15, 26), R=.55, scallop=0); [chimney(k, x, z, 14.6, 17.4, 1.1, .9) for x, z in ((4.5, -3), (-4.5, 1.5))]


def clockface(k, x, y, z, r, t=(10, 10)):
    """a station clock on a wall: a gilt ring, a white face, bar marks"""
    with k.at(T(x, y, z)):
        ring = [(r * np.cos(a), r * np.sin(a)) for a in np.linspace(0, 2 * PI, 36, endpoint=False)]
        k.prism('gold', ring, 0, .08, caps='Z'); k.prism('white', [(p * .92, q * .92) for p, q in ring], .06, .095, caps='Z')
        for j in range(12):
            with k.at(RZ(-j * PI / 6)): k.box('iron', -.045 * r, .045 * r, (.62 if j % 3 == 0 else .70) * r, .85 * r, .09, .11, skip='z')
        with k.at(RZ(-PI * 2 * (t[0] + t[1] / 60) / 12)): k.box('iron', -.05 * r, .05 * r, -.1 * r, .52 * r, .10, .125, skip='z')
        with k.at(RZ(-PI * 2 * t[1] / 60)): k.box('iron', -.035 * r, .035 * r, -.12 * r, .76 * r, .12, .14, skip='z')


def bench(k, x, z, w=1.9, y=0.0, m='trim'):
    """a slatted bench on iron feet, its back toward -z"""
    for q in (-1, 1):
        a = x + q * (w / 2 - .22)
        k.box('iron', a - .03, a + .03, y, y + .42, z + .06, z + .12, skip='y'); k.beam('iron', (a, y, z - .28), (a, y + .92, z - .38), .06, .06); k.box('iron', a - .03, a + .03, y + .38, y + .43, z - .32, z + .14)
    for i in range(4): k.box(m, x - w / 2, x + w / 2, y + .43, y + .475, z - .29 + .115 * i, z - .19 + .115 * i, bev=.008)
    for i in range(3): k.box(m, x - w / 2, x + w / 2, y + .57 + .125 * i, y + .67 + .125 * i, z - .345 - .013 * i, z - .305 - .013 * i, bev=.008)


def table(at, title, rows, w, h, bg, fg, head=None, px=170):
    """a timetable / departure board: a title bar and rows of cells ((text, share of the width), ...)"""
    W, H = int(w * px), int(h * px); r = at.region(W, H); d = ImageDraw.Draw(at.im)
    d.rectangle(r, fill=bg); n = len(rows) + 1.35; q = H / n; d.rectangle((r[0], r[1], r[2], r[1] + q * 1.25), fill=head or fg)
    fo = tx.font('serif', int(q * .86)); d.text((r[0] + q * .4, r[1] + q * .12), title, font=fo, fill=bg)
    fo = tx.font('serif', int(q * .68))
    for i, row in enumerate(rows):
        y = r[1] + q * (1.35 + i)
        if i: d.line((r[0] + q * .3, y, r[2] - q * .3, y), fill=tuple(int(a * .6 + b * .4) for a, b in zip(bg, fg)), width=1)
        for t, x in row: d.text((r[0] + W * x, y + q * .10), t, font=fo, fill=fg)
    return r


def leanto(k, x0, x1, y, z0, z1, drop, th=.34, m='trim', soffit='soffit', rafters=.95, icicles=True):
    """a shed roof off a wall (its top line at z0, y), falling `drop` to its eave at z1: shingles, boards, rafters, snow"""
    L = np.hypot(z1 - z0, drop); a = np.arctan2(drop, z1 - z0)
    with k.at(T(0, y, z0), RX(a)):
        k.quad('shingle', (x0, 0, L), (x1, 0, L), (x1, 0, 0), (x0, 0, 0)); k.quad(soffit + '_b', (x0, -.13, 0), (x1, -.13, 0), (x1, -.13, L), (x0, -.13, L))
        for q, xx in ((-1, x0), (1, x1)): k.box(m, xx - .03, xx + .03, -.24, .05, 0, L + .02, grain='z')
        k.box(m, x0, x1, -.24, .03, L, L + .05)
        n = max(2, int(round((x1 - x0) / rafters)))
        for i in range(n + 1): c = x0 + .12 + (x1 - x0 - .24) * i / n; k.box(m, c - .06, c + .06, -.29, -.13, 0, L - .06, grain='z', skip='Y')
        k.loaf(x0 + .04, x1 - .04, .02, L - .03, 0, th, r=.4, nx=max(4, int((x1 - x0) / .8)))
        if icicles: k.icicles((x0 + .1, -.22, L + .02), (x1 - .1, -.22, L + .02), int((x1 - x0) * 2.2), lmax=.42)


@building(22)
def bus_terminal(k):
    """the Postauto station: an ochre plastered house with a boarded upper floor, a clock gable over the entrance and a
    platform canopy on timber posts along the front. The posts and the entrance stand on the collider's front line (0.84 of
    the footprint), the open eave in front of it"""
    common(k, trim='#4a2f1d', soffit='#9a7046', door='#3b4f3f', shut='#2f4f3c', plaster='#f3dba6')
    woodset(k, 'shop', '#2f4237', rough=.6); woodset(k, 'light', '#c98d5c', rough=.7); mat('stucco', 'plaster', 3, lin('#fff8ea'), rough=.9); mat('post', 'white', 1, lin('#f2b705'), rough=.5); mat('red', 'white', 1, lin('#a8231d'), rough=.5)
    at = Atlas(k); Y, K = '#f5bd12', '#1c1a17'
    r = at.text(['BUSBAHNHOF'], 5.6, .80, '#fbf1d8', '#3a2417', border='#a87f3e')
    dep = table(at, 'ABFAHRT  \u00b7  DEPARTURES', [(('10:15', .04), ('Chalet Village', .24), ('A', .90)), (('10:20', .04), ('Sonnenkopf', .24), ('B', .90)), (('10:35', .04), ('Bergbahnstrasse', .24), ('A', .90)), (('10:50', .04), ('Passh\u00f6he', .24), ('C', .90)), (('11:15', .04), ('Chalet Village', .24), ('A', .90))], 2.5, 1.35, (24, 27, 31), (255, 196, 60))
    tt = table(at, 'FAHRPLAN', [((h, .06), (m, .34)) for h, m in (('6', '15  45'), ('7', '05  20  35  50'), ('8', '05  20  35  50'), ('9', '15  35  50'), ('10', '15  35  50'), ('11', '15  45'), ('12', '15  45'), ('13', '15  45'))], .95, 1.3, (250, 247, 238), (34, 34, 34), head=(214, 158, 8))
    sg = [at.text([c], .55, .55, Y, K) for c in 'ABCD']; fk = at.text(['FAHRKARTEN  \u00b7  TICKETS'], 3.3, .42, '#2f4237', '#fdf6e3'); ws = at.text(['WARTESAAL'], 3.3, .42, '#2f4237', '#fdf6e3')
    hw, hd, zc, a, s, yr = 9.1, 4.7, -1.5, 5.62, .60, 11.25; f1 = 4.75; ye = yr - hd * s - .1; zw = zc + hd; pz = 5.95; pw = 3.2; pl = .48
    with k.at(T(0, 0, zc)):
        plinth(k, hw, hd, 1.0, gaps=[('F', -hw - .1, hw + .1), ('B', 4.2, 6.2)])
        W = dict(case='stucco', casez=.06, sill='ashlar')
        for n, h, M in sides(k, hw, hd):
            with k.at(M):
                F = Facade(k); G = Facade(k, .06)
                if n == 'F':
                    for x, sh in ((-6.15, 'cafe'), (6.15, 'gift')): shopfront(F, x, pl, 3.9, 2.95, m='light', n=3, base=.6, lit=True, show=sh)
                    for x in (-7.6, -5.0, 5.0, 7.6): G.window(x, f1 + .80, 1.15, 1.45, case='trim', shut='shut', sill='trim', box='trim')
                else:
                    xs = (-3.0, 0, 3.0) if n in 'RL' else (-7.4, -4.6, -1.6, 1.6, 7.4)
                    for x in xs: F.window(x, 1.45, 1.15, 1.8, arch=.35, muntin=(2, 3), **W)
                    if n == 'B': F.door(5.2, .75, 1.2, 2.3, case='stucco', steps=1, casew=.16)
                    for x in ((-3.0, 0, 3.0) if n in 'RL' else (-7.4, -4.4, -1.5, 1.5, 4.4, 7.4)): G.window(x, f1 + .80, 1.1, 1.45, case='trim', shut='shut', sill='trim')
                    if n in 'RL': [G.window(x, 8.6, .85, 1.1, case='trim', sill='trim') for x in (-.75, .75)]
                F.wall('plaster', rect(h, 0, f1)); G.wall('soffit_v', rake(yr, s, hd, f1) if n in 'RL' else rect(h, f1, ye + .3))
                k.box('trim', -h - .1, h + .1, f1 - .15, f1 + .13, 0, .18, skip='z', bev=.02)
        cornerposts(k, hw, hd, f1 + .1, ye - .1, w=.26)
        with k.at(RY(PI / 2)): gable(k, 0, -10.75, 10.75, yr, a, s, wall=hd, zf=hw + .06, zb=-hw - .06, purlins=(0, .55, 1), th=.46, n=(13, 28), R=.5)
        chimney(k, 6.2, -1.7, yr - 2.0, yr + .02, .95, .8); chimney(k, -5.4, -1.9, yr - 2.1, yr - .15, .8, .7)
    quoins_ = [(q, j) for q in (-1, 1) for j in range(16)]
    # the entrance's gabled front
    yg = 10.85; sg_ = .86
    with k.at(T(0, 0, pz)):
        F = Facade(k); F.door(0, pl, 2.5, 2.55, leaf='shop', case='stucco', double=True, casew=.22, dep=.4, lamp=False)
        for x in (-2.02, 2.02): F.window(x, 1.15, .74, 1.88, frame='shop', case='stucco', casez=.06, sill='ashlar', muntin=(1, 2), lit=True, curtain=False, snow=False)
        for x in (-1.88, 0, 1.88): F.window(x, 5.45, 1.05, 1.75, arch=.35, case='stucco', casez=.06, muntin=(2, 3), sill='stucco', lit=True)
        F.wall('plaster', rake(yg, sg_, pw, 0))
        for q, j in quoins_: k.box('ashlar', q * (pw + .03), q * (pw - (.55 if j % 2 else .34)), .6 + .44 * j + .012, .6 + .44 * (j + 1) - .012, -.2, .035, bev=.02) if .6 + .44 * (j + 1) < yg - pw * sg_ - .1 else None
        sign_board(k, at, r, 0, 4.30, 5.3, .76, z=.04, t=.08); clockface(k, 0, 8.65, .02, .82)
    for q in (-1, 1): P = [(q * pw, 0, 2.5), (q * pw, 0, pz), (q * pw, yg - pw * sg_ - .1, pz), (q * pw, yg - pw * sg_ - .1, 2.5)]; k.poly('plaster', P[::-1] if q > 0 else P)
    gable(k, 0, -1.2, pz + .72, yg, 4.0, sg_, wall=pw, zf=pz, purlins=(0, 1), ends='F', th=.40, n=(10, 16), R=.42, bargeh=.28)
    # the platform and its canopy
    k.box('ashlar', -10.9, 10.9, 0, pl, zw - .1, 6.12, skip='yz', bev=0); k.box('stone', -10.95, 10.95, 0, pl + .012, 5.92, 6.2, skip='y', bev=.03); k.box('post', -10.6, 10.6, pl + .012, pl + .018, 5.72, 5.82, skip='y')
    leanto(k, -10.95, 10.95, f1 - .16, zw, 7.12, .98, th=.32)
    yb = f1 - .16 - .98 * (5.75 - zw) / (7.12 - zw) - .30
    for q in (-1, 1):
        k.box('trim', q * pw, q * 10.85, yb - .24, yb, 5.63, 5.87, bev=.02)
        for x in (4.0, 6.5, 9.0):
            x *= q; k.box('ashlar', x - .24, x + .24, pl - .02, pl + .42, 5.51, 5.99, skip='y', bev=.03); k.box('trim', x - .125, x + .125, pl + .42, yb - .22, 5.625, 5.875, skip='yY', bev=.02)
            for e in (-1, 1): k.beam('trim', (x, yb - .95, 5.75), (x + e * .72, yb - .2, 5.75), .12, .14)
            k.beam('trim', (x, yb - .75, 5.8), (x, yb + .02, 6.75), .11, .13)
        k.loaf(q * 9.4 - 1.4, q * 9.4 + 1.4, 6.12, 7.05, .0, .52, r=.4)
    # what stands on it: benches, timetables, a ticket machine, the bays' plates
    for x in (-7.25, -5.0, 5.3): bench(k, x, zw + .62, 1.95, pl, m='light')
    with k.at(T(0, 0, zw)):
        for x, q in ((-6.15, ws), (6.15, fk)): k.box('shop', x - 1.72, x + 1.72, 3.62, 4.1, .0, .10, skip='z'); k.quad('sign', (x - 1.65, 3.65, .105), (x + 1.65, 3.65, .105), (x + 1.65, 4.07, .105), (x - 1.65, 4.07, .105), uv=at.uv(q))
    with k.at(T(0, 0, zw + 1.0)):
        for q in (-1, 1):   # the boards on the entrance's cheeks, read from the platform
            with k.at(T(q * (pw + .02), 0, .35), RY(q * PI / 2)): sign_board(k, at, dep, 0, 1.45, 2.15, 1.16, z=0, t=.09, frame='iron')
    for x in (8.6,):
        k.box('iron', x - .42, x + .42, pl, pl + .12, zw + .12, zw + .72); k.box('red', x - .4, x + .4, pl + .12, pl + 1.85, zw + .14, zw + .68, bev=.03); k.box('glassoff', x - .27, x + .27, pl + 1.15, pl + 1.55, zw + .68, zw + .70); k.box('post', x - .4, x + .4, pl + 1.62, pl + 1.78, zw + .675, zw + .695); k.box('iron', x - .2, x + .2, pl + .45, pl + .62, zw + .68, zw + .70)
    for q in (-1, 1):   # the timetable stands by the kerb
        x = q * 7.75; [k.box('iron', x + e * .52 - .03, x + e * .52 + .03, pl, pl + 2.25, 5.0, 5.06, skip='y') for e in (-1, 1)]
        k.box('iron', x - .5, x + .5, pl + .80, pl + 2.2, 5.0, 5.05)
        for e in (1, -1):
            z = 5.057 if e > 0 else 4.993; A = [(x - e * .46, pl + .85, z), (x + e * .46, pl + .85, z), (x + e * .46, pl + 2.13, z), (x - e * .46, pl + 2.13, z)]; k.quad('sign', *A, uv=at.uv(tt))
    for x, u in ((-7.75, sg[0]), (-5.25, sg[1]), (5.25, sg[2]), (7.75, sg[3])):
        for e in (-.2, .2): k.box('iron', x + e - .012, x + e + .012, yb - .42, yb - .2, 5.74, 5.76)
        k.box('iron', x - .30, x + .30, yb - 1.0, yb - .40, 5.72, 5.78)
        for e in (1, -1): z = 5.75 + e * .036; k.quad('sign', (x - e * .27, yb - .97, z), (x + e * .27, yb - .97, z), (x + e * .27, yb - .43, z), (x - e * .27, yb - .43, z), uv=at.uv(u))


@building(23)
def lift_hall(k):
    """the lift company's hall: a larch-slatted timber hall with a glazed gable between two low wings (tickets, ski school)"""
    common(k, trim='#54371f', soffit='#c0935c', door='#22333d', shut='#22333d'); woodset(k, 'dark', '#262f35', rough=.5); mat('slat_v', 'boards', 1.6, wtint('#a87b4c', (.47, .40, .34)), rough=.85, turn=True); mat('red', 'white', 1, lin('#a8231d'), rough=.5)
    at = Atlas(k); R, W_ = '#a8231d', '#ffffff'
    r = at.text(['BERGBAHNEN'], 7.4, .95, R, W_, border=W_); t1 = at.text(['TICKETS'], 3.0, .5, R, W_); t2 = at.text(['SKISCHULE'], 3.0, .5, R, W_); t3 = at.text(['SKIPASS'], 1.6, .36, '#1d2b33', W_)
    hw, hd, a, s, yr, D = 6.6, 8.15, 8.3, .46, 10.13, 9.72; ye = yr - hw * s - .1; xw = 9.55; zb, zf = -7.2, 7.0; y0, dr = 5.15, 1.25
    fr = {n: (h, M) for n, h, M in sides(k, hw, hd)}
    plinth(k, hw, hd, .7, gaps=[('F', -hw - .1, hw + .1), ('R', -hd - .1, hd + .1), ('L', -hd - .1, hd + .1)])
    for n in 'FB':
        with k.at(fr[n][1]):
            F = Facade(k); G = Facade(k, .06)
            C = dict(frame='dark', case='dark', curtain=False, lit=True, snow=False)
            if n == 'F':
                F.door(0, .5, 2.6, 2.7, leaf='dark', case='dark', double=True, casew=.16, lamp=False)
                for x in (-4.0, 4.0): F.window(x, .95, 3.9, 2.4, muntin=(3, 1), sill='ashlar', **C)
            else:
                F.door(-4.2, .5, 1.6, 2.4, leaf='dark', case='dark', double=True, casew=.14, steps=1)
                for x in (-.8, 2.0, 4.8): F.window(x, 1.4, 1.7, 1.6, muntin=(2, 1), sill='ashlar', **C)
            F.wall('stone', rect(hw, 0, 4.0)); g = 2.2
            for i in range(-2, 3):
                x = g * i
                if n == 'B' and abs(i) == 2: continue
                G.window(x, 5.78, g - .16, 1.24, muntin=(1, 1), sill=None, casez=.04, **C)
                if abs(i) < 2: G.window(x, 7.1, g - .16, 1.3, muntin=(1, 1), sill=None, casez=.04, **C)
                if i == 0: G.window(x, 8.55, g - .5, .75, muntin=(1, 1), sill=None, casez=.04, **C)
            G.wall('slat_v', rake(yr, s, hw, 4.0)); k.box('trim', -hw - .1, hw + .1, 3.88, 4.14, 0, .18, skip='z', bev=.02)
    with k.at(fr['F'][1]):   # the porch roof with the name on it
        k.box('ashlar', -hw, hw, 0, .5, 0, .95, skip='z'); k.box('ashlar', -2.2, 2.2, 0, .27, .9, 1.35, skip='zy')
        k.box('trim', -6.9, 6.9, 3.62, 3.94, 1.38, 1.60, bev=.02); k.box('soffit_b', -6.9, 6.9, 3.78, 3.92, 0, 1.42, skip='z'); k.loaf(-6.85, 6.85, .16, 1.58, 3.93, .32, r=.35, nx=14)
        for x in (-6.5, -2.2, 2.2, 6.5): k.beam('trim', (x, 2.75, .02), (x, 3.7, 1.3), .16, .2); k.box('trim', x - .09, x + .09, 2.3, 3.7, 0, .12, skip='z', bev=.015)
        k.icicles((-6.8, 3.64, 1.56), (6.8, 3.64, 1.56), 26, lmax=.38); sign_board(k, at, r, 0, 4.66, 6.6, .85, z=.12)
        for q in (-1, 1): lantern(k, q * 1.75, 2.35, 0, 1.1)
    for q in (-1, 1):   # the wings, then the hall's clerestory above them
        with k.at(T(q * xw, 0, 0), RY(q * PI / 2)):
            L0, L1 = sorted((-q * zb, -q * zf)); F = Facade(k); F2 = Facade(k, .05); m = (L0 + L1) / 2; top = y0 - dr * (xw - hw) / (11.42 - hw) - .22
            for i in range(-2, 3): F2.window(m + 2.75 * i, 1.35, 2.35, 2.1, frame='dark', case='dark', muntin=(2, 1), sill='ashlar', lit=True, curtain=False)
            F.wall('stone', [(L0, 0), (L1, 0), (L1, 1.0), (L0, 1.0)]); F2.wall('slat_v', [(L0, 1.0), (L1, 1.0), (L1, top), (L0, top)]); k.box('ashlar', L0 - .05, L1 + .05, .94, 1.06, 0, .12, skip='z'); k.loaf(L0 - .5, L1 + .5, 0, .62, 0, .62, r=.4)
        with k.at(RY(q * PI / 2)): leanto(k, -q * zf - .55 if q > 0 else zb - .55, -q * zb + .55 if q > 0 else zf + .55, y0, hw, 11.42, dr, th=.36)
        for zz, rot in ((zf, 0), (zb, PI)):
            with k.at(T(0, 0, zz), RY(rot)):
                q_ = q if rot == 0 else -q; e = 1 if q_ > 0 else -1; F = Facade(k); F2 = Facade(k, .05); xm = e * (hw + xw) / 2
                if rot == 0: F2.window(xm - .0, 1.35, 2.2, 1.75, frame='dark', case='dark', muntin=(2, 1), sill='ashlar', lit=True, curtain=False, glass='show_ski' if q > 0 else None)
                else: F2.window(xm, 1.7, 1.3, 1.2, frame='dark', case='dark', muntin=(2, 1), sill='ashlar', lit=True, curtain=False)
                lo = y0 - dr * (xw - hw) / (11.42 - hw) - .2; A = sorted((e * hw, e * xw)); P = [(A[0], 1.0), (A[1], 1.0)] + ([(e * xw, lo), (e * hw, y0 - .2)] if e > 0 else [(e * hw, y0 - .2), (e * xw, lo)])
                F.wall('stone', [(A[0], 0), (A[1], 0), (A[1], 1.0), (A[0], 1.0)]); F2.wall('slat_v', P); k.box('ashlar', A[0] - .05, A[1] + .05, .94, 1.06, 0, .12, skip='z'); k.loaf(A[0], A[1] + .2, 0, .62, 0, .62, r=.4)
                if rot == 0:
                    t = t1 if q < 0 else t2; k.box('red', xm - 1.28, xm + 1.28, 3.42, 3.86, .05, .12, skip='z'); k.quad('sign', (xm - 1.24, 3.45, .125), (xm + 1.24, 3.45, .125), (xm + 1.24, 3.83, .125), (xm - 1.24, 3.83, .125), uv=at.uv(t))
                k.box('trim', e * xw - .13, e * xw + .13, 1.0, lo, -.13, .13, bev=.02)
        h, M = fr['R' if q > 0 else 'L']
        with k.at(M):
            G = Facade(k, .06)
            for i in range(-3, 4): G.window(2.2 * i, 5.55, 1.9, .95, frame='dark', case='dark', muntin=(1, 1), sill=None, lit=True, curtain=False, casez=.04)
            F = Facade(k); F.wall('stone', rect(hd, 0, 4.0)); G.wall('slat_v', rect(hd, 4.0, ye + .3))
    cornerposts(k, hw, hd, 4.1, ye - .1, w=.3)
    gable(k, 0, -D, D, yr, a, s, wall=hw, zf=hd + .06, zb=-hd - .06, purlins=(0, .5, 1), th=.46, n=(15, 26), R=.55, bargeh=.36, scallop=0)


@building(18)
def garages(k):
    """three garages under one long roof, each bay with its own little gable and plank doors"""
    common(k, trim='#4a2f1d', soffit='#8a6440', door='#7a4c2a', shut='#2f4f3c', plaster='#f6efe0')
    hw, hd, a, s, yr = 7.75, 4.66, 5.52, .52, 6.05; ye = yr - hd * s - .1; bay = 5.05
    plinth(k, hw, hd, .75, gaps=[('F', -hw - .1, hw + .1), ('B', 4.6, 6.0)])
    for n, h, M in sides(k, hw, hd):
        with k.at(M):
            F = Facade(k)
            if n == 'F':
                for i in (-1, 0, 1): F.door(i * bay, .35, 3.7, 2.55, case='trim', double=True, casew=.17, lamp=False, dep=.3, glass='glassoff')
                F.wall('plaster', rect(h, 0, ye + .3))
                for x in (-1.5, -.5, .5, 1.5):
                    x *= bay; k.box('stone', x - (.42 if abs(x) < 6 else .22) , x + (.42 if abs(x) < 6 else .22), 0, 2.5, 0, .14, skip='zy'); k.box('ashlar', x - (.48 if abs(x) < 6 else .27), x + (.48 if abs(x) < 6 else .27), 2.5, 2.62, 0, .2, skip='z', bev=.02)
                for i in (-1, 0, 1):   # strap hinges
                    for q in (-1, 1):
                        for y in (.75, 2.35): x = i * bay + q * 1.80; k.box('iron', min(x, x - q * 1.1), max(x, x - q * 1.1), y - .035, y + .035, -.14, -.12, skip='z')
            elif n == 'B':
                F.door(5.3, .75, 1.1, 2.0, case='trim', steps=1, casew=.14, glass=False)
                for x in (-5.2, -1.7, 1.8): F.window(x, 1.6, 1.2, .95, case='trim', sill='ashlar', muntin=(2, 1))
                F.wall('plaster', rect(h, 0, ye + .3))
            else:
                G = Facade(k, .06); F.window(0, 1.5, 1.2, 1.2, case='trim', shut='shut', sill='ashlar'); G.window(0, 3.75, 1.0, 1.1, case='trim', shut='shut', sill='trim')
                F.wall('plaster', rect(h, 0, 3.25)); G.wall('soffit_v', rake(yr, s, hd, 3.25)); k.box('trim', -h - .08, h + .08, 3.13, 3.37, 0, .16, skip='z', bev=.02)
    with k.at(RY(PI / 2)): gable(k, 0, -8.93, 8.93, yr, a, s, wall=hd, zf=hw + .06, zb=-hw - .06, purlins=(0, .55, 1), th=.44, n=(13, 26), R=.48)
    sg, yg, w = .62, 5.02, 2.35
    for i in (-1, 0, 1):
        x = i * bay
        with k.at(T(x, 0, hd)):
            G = Facade(k, .05); G.wall('soffit_v', [(-w + .3, 3.1), (w - .3, 3.1), (w - .3, yg - (w - .3) * sg - .1), (0, yg - .1), (-w + .3, yg - (w - .3) * sg - .1)]); k.box('trim', -w + .15, w - .15, 3.06, 3.30, 0, .2, skip='z', bev=.02)
        with k.at(T(x, 0, 0)):
            gable(k, 0, 1.0, hd + .82, yg, w, sg, wall=w - .3, zf=hd, purlins=(0, 1), ends='F', th=.34, n=(8, 10), R=.36, bargeh=.22, icicles=False); truss(k, 0, yg - .15, w, sg, hd + .7, drop=.95)
    chimney(k, -3.2, -1.6, yr - 1.8, yr + .22, .8, .7)


@building(5)
def bus_shelter(k):
    """a timber bus shelter: a stone foot, boarded walls with windows, an open front with a bench, the timetable"""
    common(k, trim='#6b4326', soffit='#b98a54', door='#6b4326', shut='#2f4f3c'); woodset(k, 'light', '#c98d5c', rough=.7)
    at = Atlas(k, (512, 512)); r = at.text(['HALTESTELLE'], 1.9, .30, '#f5bd12', '#1c1a17')
    tt = table(at, 'FAHRPLAN', [((h, .06), (m, .34)) for h, m in (('6', '15  45'), ('7', '05  20  35  50'), ('8', '05  20  35  50'), ('9', '15  35  50'), ('10', '15  35  50'), ('11', '15  45'), ('12', '15  45'))], .75, 1.0, (250, 247, 238), (34, 34, 34), head=(214, 158, 8))
    hw, hd, a, s, yr = 1.95, .78, 2.40, .56, 3.78; yw = 2.42
    k.box('ashlar', -hw - .16, hw + .16, 0, .13, -hd - .12, hd + .16, skip='y', bev=.02)
    def wall(M, h, wins):
        with k.at(M):
            for sg in (1, -1):   # seen from outside and from the bench
                with k.at(*([] if sg > 0 else [T(0, 0, -.1), RY(PI)])):
                    F = Facade(k)
                    for x, w in wins: F.op.append((x * sg - w / 2, x * sg + w / 2, 1.18, 2.12, 0, .05))
                    F.wall('stone', rect(h, .1, .55)); F.wall('light_b', rect(h, .55, yw))
                    for x, w in wins:
                        x *= sg; k.box('trim', x - w / 2 - .07, x + w / 2 + .07, 1.11, 1.18, 0, .04, skip='z'); k.box('trim', x - w / 2 - .07, x + w / 2 + .07, 2.12, 2.19, 0, .04, skip='z')
                        for e in (-1, 1): k.box('trim', x + e * (w / 2 + .035) - .035, x + e * (w / 2 + .035) + .035, 1.18, 2.12, 0, .04, skip='zyY')
                        k.quad('glass', (x - w / 2, 1.18, -.045), (x + w / 2, 1.18, -.045), (x + w / 2, 2.12, -.045), (x - w / 2, 2.12, -.045), uv=[(0, 1), (1, 1), (1, 0), (0, 0)])
                        k.box('trim', x - .015, x + .015, 1.18, 2.12, -.045, -.01, skip='zyY')
                    k.box('ashlar', -h, h, .52, .58, 0, .035, skip='z')
    wall(T(0, 0, -hd) @ RY(PI), hw, [(-1.2, .95), (0, .95), (1.2, .95)])
    for q in (-1, 1): wall(T(q * hw, 0, 0) @ RY(q * PI / 2), hd - .05, [(0, .85)])
    for x in (-hw, hw):
        for z in (-hd, hd): k.box('trim', x - .09, x + .09, .1, yw + .12, z - .09, z + .09, skip='y', bev=.015)
    for z in (-hd, hd):
        k.box('trim', -hw - .3, hw + .3, yw, yw + .2, z - .085, z + .085, bev=.015); k.box('trim', -.075, .075, yw + .2, yr - .2, z - .07, z + .07, skip='yY', bev=.012)
        for q in (-1, 1): k.beam('trim', (q * .08, yw + .28, z), (q * .95, yr - .95 * s - .28, z), .09, .1); k.beam('trim', (q * hw, 1.75, z), (q * (hw - .5), yw + .04, z), .09, .1) if z > 0 else None
    k.poly('light_v', [(-hw - .1, yw + .2, -hd), (0, yr - .2, -hd), (hw + .1, yw + .2, -hd)]); k.poly('light_v', [(-hw - .1, yw + .2, -hd - .01), (hw + .1, yw + .2, -hd - .01), (0, yr - .2, -hd - .01)])
    gable(k, 0, -1.03, 1.03, yr, a, s, wall=hw, zf=hd, zb=-hd, purlins=(0,), th=.24, n=(9, 7), R=.26, t=.10, rafters=.6, bargeh=.17, scallop=0)
    bench(k, -.35, -hd + .46, 2.2, .13, m='trim')
    with k.at(T(0, 0, hd + .085)): k.box('iron', -.98, .98, yw + .0, yw + .32, .0, .025, skip='z'); k.quad('sign', (-.95, yw + .02, .03), (.95, yw + .02, .03), (.95, yw + .30, .03), (-.95, yw + .30, .03), uv=at.uv(r))
    with k.at(T(hw - .12, 0, .0), RY(-PI / 2)): k.box('iron', -.34, .34, .98, 1.86, .02, .05, skip='z'); k.quad('sign', (-.32, 1.0, .055), (.32, 1.0, .055), (.32, 1.84, .055), (-.32, 1.84, .055), uv=at.uv(tt))
    k.loaf(-hw - .35, hw + .35, -hd - .5 + .22, -hd + .02, 0, .34, r=.2)
    for q in (-1, 1): k.loaf(q * (hw + .27) - .22, q * (hw + .27) + .22, -hd - .2, hd - .1, 0, .30, r=.2)


def octa(k, m, prof, a0=PI / 8):
    """a faceted eight-sided turning: [(circumradius, y), ...] from the outside bottom up and over"""
    for (r0, y0), (r1, y1) in zip(prof[:-1], prof[1:]): k.pyramid(m, r0, y0, y1, seg=8, a0=a0, r1=r1)


@building(4.2)
def fountain(k):
    """the village fountain: an eight-sided granite trough, a pillar with four spouts, a gilded star on a copper cap"""
    mat('rock', 'rock', 1.3, (1.0, .97, .92), rough=.85, lock=True); mat('rockd', 'rock', 1.1, (.62, .61, .60), rough=.9); mat('water', 'rock', 1.6, (.05, .12, .15), rough=.08, nscale=.25, lock=True)
    mat('bronze', 'white', 1, (.20, .12, .05), rough=.42, metal=.6); mat('red', 'white', 1, lin('#a8231d'), rough=.5)
    c = 1 / np.cos(PI / 8); o = lambda P: [(r * c, y) for r, y in P]
    octa(k, 'rockd', o([(2.1, 0), (2.1, .20), (2.0, .26)])); octa(k, 'rock', o([(2.0, .26), (1.93, .32), (1.93, .92), (2.03, .98), (2.1, 1.02), (2.1, 1.16), (2.06, 1.2), (1.72, 1.2), (1.68, 1.16), (1.68, .7)]))
    k.lathe('water', [(1.72 * c, .985), (.01, .986)], seg=8, a0=PI / 8)
    for i in range(8):
        with k.at(RY(i * PI / 4), T(0, 0, 1.93)):
            k.box('rock', -.56, .56, .42, .84, 0, .035, skip='z', bev=.02); ring = [(.15 * np.cos(t), .15 * np.sin(t)) for t in np.linspace(0, 2 * PI, 12, endpoint=False)]
            with k.at(T(0, .63, .03)): k.prism('rockd', ring, 0, .03, caps='Z'); [k.box('rock', -.018, .018, -.12, .12, .025, .05, skip='z') if j == 0 else None for j in range(2)]; k.box('rock', -.12, .12, -.018, .018, .025, .05, skip='z')
        with k.at(RY(i * PI / 4), T(0, 0, 1.89)):
            h = 2.06 * np.tan(PI / 8) - .04
            if i % 2 == 0 or i == 3: k.loaf(-h + .05, h - .05, -.17, .17, 1.2, .15, r=.16, nx=5)
            else: k.loaf(-h + .05, h * .2, -.16, .16, 1.2, .12, r=.14, nx=4)
        with k.at(RY(i * PI / 4), T(0, 0, 1.68)): k.loaf(-.62, .62, -.17, .03, .985, .05, r=.1, lite=True, m='ice')
    # the pillar
    octa(k, 'rockd', o([(.62, .7), (.62, 1.22), (.52, 1.32)])); octa(k, 'rock', o([(.52, 1.32), (.40, 1.42), (.36, 1.55), (.32, 2.72), (.40, 2.80), (.46, 2.86), (.46, 2.98), (.36, 3.04), (.36, 3.10), (.56, 3.26), (.60, 3.30), (.60, 3.42), (.5, 3.48), (.2, 3.5)]))
    for i in range(4):
        with k.at(RY(i * PI / 2)):
            with k.at(T(0, 2.02, .33)):
                with k.at(RX(PI / 2)): k.lathe('gold', [(.17, 0), (.17, .03), (.12, .055), (.05, .07)], seg=12)
            tube(k, 'bronze', [(0, 2.02, .34), (0, 2.05, .55), (0, 2.05, .76), (0, 1.98, .88), (0, 1.90, .91)], .035, seg=8)
            k.beam('bronze', (0, 1.68, .35), (0, 2.0, .66), .02, .02)
            tube(k, 'ice', [(0, 1.92, .91), (0, 1.75, .945), (0, 1.45, .985), (0, 1.15, 1.01), (0, .98, 1.02)], .022, seg=6)
            with k.at(T(0, .985, 1.02)): k.lathe('ice', [(.16, 0), (.10, .012), (.03, .03)], seg=10)
            with k.at(T(0, 1.55, .345)): k.box('rockd', -.10, .10, .72, 1.08, -.02, .0, skip='z')
    # a fir garland with a red ribbon, the cap and its star
    k.lathe('green', [(.38, 2.60), (.50, 2.62), (.55, 2.70), (.50, 2.80), (.36, 2.82)], seg=14)
    for i in range(8):
        with k.at(RY(i * PI / 4 + .2), T(0, 2.71, .54)): k.lathe('red' if i % 2 else 'gold', [(.01, -.05), (.05, 0), (.01, .05)], seg=6)
    k.lathe('snow', [(.50, 2.79), (.44, 2.85), (.36, 2.87)], seg=14); k.lathe('snow', [(.60, 3.42), (.57, 3.50), (.44, 3.55), (.2, 3.57)], seg=16)
    k.lathe('copper', [(.30, 3.5), (.34, 3.62), (.36, 3.76), (.30, 3.92), (.17, 4.06), (.08, 4.18), (.05, 4.34)], seg=16); k.lathe('snow', [(.352, 3.80), (.31, 3.95), (.18, 4.09), (.08, 4.2)], seg=16)
    k.lathe('gold', [(.01, 4.30), (.08, 4.36), (.10, 4.42), (.08, 4.48), (.01, 4.53)], seg=12)
    star = [((.22 if j % 2 == 0 else .085) * np.sin(j * PI / 6), (.22 if j % 2 == 0 else .085) * np.cos(j * PI / 6)) for j in range(12)]
    with k.at(T(0, 4.722, 0)): k.prism('gold', star, -.03, .03)


def fieldstones(k, h, top, pick, size=(.56, .36)):
    """the face -h..h x 0..top at z = 0, laid of rough stones: cells round scattered points, joints of 2-3 cm, rounded edges
    and corners, each stone a little further in or out than the next"""
    from scipy.spatial import Voronoi
    sx, sy = size; nx, ny = max(2, round(2 * h / sx)), max(2, round(top / sy)); P = []
    for j in range(ny):
        off = k.r.uniform(-.5, .5)
        for i in range(-1, nx + 1): P.append(((i + .5 + off + k.r.uniform(-.34, .34)) / nx * 2 * h - h, (j + .5 + k.r.uniform(-.30, .30)) / ny * top))
    P = np.array([p for p in P if -h < p[0] < h]); q = np.array([1, sx / sy * .92])   # (wider than tall)
    A = P * q; H = top * q[1]
    M = np.concatenate([A, A * (-1, 1) + (2 * h, 0), A * (-1, 1) - (2 * h, 0), A * (1, -1), A * (1, -1) + (0, 2 * H)])   # (mirrored at the four sides: the cells end there)
    V = Voronoi(M)
    for i in range(len(A)):
        c = V.vertices[V.regions[V.point_region[i]]] / q; m = c.mean(0)
        c = c[np.argsort(np.arctan2(c[:, 1] - m[1], c[:, 0] - m[0]))]
        c = c[np.linalg.norm(c - np.roll(c, 1, 0), axis=1) > .05]
        if len(c) < 3: continue
        def inset(c, g):
            e = np.roll(c, -1, 0) - c; n = np.column_stack([-e[:, 1], e[:, 0]]) / np.linalg.norm(e, axis=1, keepdims=True); out = []
            for j in range(len(c)):   # (the corner where the two moved edges meet)
                try: out.append(np.linalg.solve(np.array([n[j - 1], n[j]]), np.array([n[j - 1] @ c[j - 1] + g, n[j] @ c[j] + g])))
                except np.linalg.LinAlgError: out.append(c[j] + n[j] * g)
            return np.array(out)
        c = inset(c, k.r.uniform(.004, .010))
        c = np.concatenate([[p + (r_ - p) * .13, p + (r_ - p) * .87] for p, r_ in zip(c, np.roll(c, -1, 0))])   # (corners knocked off)
        m = c.mean(0); R = np.linalg.norm(c - m, axis=1); w = min(.034, R.min() * .35)
        d = k.r.uniform(.0, .038); t = k.r.uniform(-.035, .035, 2); u = (c - m) / R[:, None]; f = c - u * w * k.r.uniform(.8, 1.25, len(c))[:, None]
        z = lambda p: -d - .012 + (p - m) @ t
        Q = np.concatenate([np.column_stack([c, np.full(len(c), -.078)]), np.column_stack([f, z(f) - .006]), [[*m, z(m[None])[0] + .012]]])
        N = np.concatenate([np.column_stack([u * .85, np.full(len(c), .5)]), np.column_stack([u * .34, np.full(len(c), .94)]), [[-t[0], -t[1], 1]]])
        n = len(c); I = []
        for j in range(n): l = (j + 1) % n; I += [(j, l, n + l), (j, n + l, n + j), (n + j, n + l, 2 * n)]
        mt = pick(); k.add(mt, Q, N, k.uvof(mt, Q, np.array([0, 0, 1.])) + k.r.uniform(0, 1, 2), I)


@building(7.5)
def retaining_wall(k):
    """a dry wall of rough granite as in the Alps: irregular stones, capped with slabs (scaled along and up to each section)"""
    tones = [('#8f8b84', .28), ('#77726b', .28), ('#a39b8e', .20), ('#867a6b', .24)]
    for i, (h, _) in enumerate(tones): mat(f'rk{i}', 'rock', 1.5, wtint(h, (.51, .50, .49)), rough=.92, lock=False)
    mat('core', 'rock', 1.2, (.17, .165, .16), rough=.95, lock=True); mat('rockb', 'stone', 2.3, rough=.92)
    pick = lambda: f'rk{k.r.choice(4, p=[t[1] for t in tones])}'
    X, Zf, H = 3.75, 1.30, 2.7; top = H - .15; c = .062
    k.box('core', -X + c, X - c, 0, top + .04, -Zf + c, Zf - c, skip='y'); k.quad('rockb', (X - .05, 0, -Zf + .01), (-X + .05, 0, -Zf + .01), (-X + .05, top, -Zf + .01), (X - .05, top, -Zf + .01))
    for h, M in ((X, T(0, 0, Zf)), (Zf, T(X, 0, 0) @ RY(PI / 2)), (Zf, T(-X, 0, 0) @ RY(-PI / 2))):
        with k.at(M): fieldstones(k, h, top, pick)
    x = -X
    while x < X - .02:   # (the slabs: rough edges, none quite like the next)
        w = k.r.uniform(.55, 1.25); w = X - x if X - x - w < .5 else w
        k.box(pick(), x + .010, x + w - .010, top, H - k.r.uniform(0, .035), -Zf, Zf - k.r.uniform(0, .05) * (.05 < x + X and x + w < X - .05), bev=.035); x += w


@building(5)
def stone_stairs(k):
    """the church stair: sixteen granite steps on the ramp the layout lays under it (0.17 m at the foot, 0.2885 m up per m),
    between stone cheeks with a wrought-iron rail"""
    mat('rock', 'rock', 1.5, wtint('#a8a298', (.51, .50, .49)), rough=.9, lock=True); mat('riser', 'rock', 1.5, wtint('#86817a', (.51, .50, .49)), rough=.92, lock=True)
    ramp = lambda z: .17 + .2885 * (4 - z); n = 16; run = .5; xi = 2.08; xo = 2.46
    for i in range(n):
        z1 = 4 - run * i; z0 = z1 - run; y = ramp(z0) + .012; yb = (ramp(z1) + .012) if i else 0
        k.quad('riser', (-xi, yb - .02, z1 - .03), (xi, yb - .02, z1 - .03), (xi, y - .05, z1 - .03), (-xi, y - .05, z1 - .03))
        for a, b in ((-xi, -.7 + .25 * (i % 3)), (-.7 + .25 * (i % 3), .75 - .2 * (i % 2)), (.75 - .2 * (i % 2), xi)): k.box('rock', a + .004, b - .004, y - .055, y, max(-4, z0 - .035), z1, bev=.012, skip='yz')
        for q in (-1, 1):   # snow swept to the sides
            w = k.r.uniform(.25, .6); k.loaf(min(q * xi, q * (xi - w)), max(q * xi, q * (xi - w)), max(-4, z0 - .02), z1 - .05, y, k.r.uniform(.05, .11), lite=True, nx=2)
    for q in (-1, 1):
        x0, x1 = sorted((q * xi, q * xo)); A = [(-3.98, 0), (3.3, 0), (3.3, ramp(3.3) + .40), (-3.98, ramp(-3.98) + .40)]
        for xx, sg in ((x0, -1), (x1, 1)):
            P = [(xx, yy, z) for z, yy in A]; k.poly('stone', P[::-1] if sg > 0 else P)
        k.quad('stone', (x1, 0, -3.98), (x0, 0, -3.98), (x0, ramp(-3.98) + .4, -3.98), (x1, ramp(-3.98) + .4, -3.98))
        L = np.hypot(7.28, .2885 * 7.28); ang = np.arctan(.2885); m = 6
        with k.at(T(0, ramp(3.3) + .40, 3.3), RX(ang), RY(PI)):
            a, b = sorted((-x0, -x1))
            for i in range(m): k.box('rock', a - .04, b + .04, 0, .09, L * i / m + .006, L * (i + 1) / m - .006, bev=.015, skip='')
            for i in range(3): s_ = L * (.04 + .33 * i); k.loaf(a, b, s_, s_ + L * k.r.uniform(.18, .27), .09, .08, lite=True, nx=2)
        c = q * 2.25; k.box('stone', c - .25, c + .25, 0, 1.0, 3.3, 3.8, skip='y'); k.box('rock', c - .25, c + .25, 1.0, 1.1, 3.26, 3.84, bev=.02); k.loaf(c - .24, c + .24, 3.29, 3.81, 1.1, .2, r=.22, nx=2)
        # the rail
        yr = lambda z: ramp(z) + .805
        for z in np.linspace(3.1, -3.9, 6): k.box('iron', c - .022, c + .022, ramp(z) + .44, yr(z), z - .022, z + .022, skip='yY')
        for d in (0, -.27): k.beam('iron', (c, yr(3.3) + d, 3.3), (c, yr(-3.98) + d - .0, -3.98), .045 if d == 0 else .025, .045 if d == 0 else .025)
        tube(k, 'iron', [(c, yr(3.3), 3.3), (c, yr(3.42), 3.42), (c, yr(3.42) - .05, 3.52), (c, yr(3.42) - .14, 3.52)], .024, seg=6)
    k.box('riser', -xi, xi, 0, .1, -4.0, -3.9, skip='yYz')


def main():
    out = sys.argv[1] if len(sys.argv) > 1 else os.path.join(os.path.dirname(os.path.abspath(__file__)), '../../public/models/village')
    os.makedirs(out, exist_ok=True)
    for i, (n, (f, w)) in enumerate(B.items()):
        if len(sys.argv) > 2 and n not in sys.argv[2:]: continue
        k = Kit(n, seed=11 + sum(map(ord, n))); f(k)
        size = SIZE[n]; ext, sc, by = k.write(os.path.join(out, n + '.glb'), size)
        want = np.array(size) * ((2.89, 1.902, 4.213) if n == 'stone_stairs' else w / size[0])
        print(f'{n:16s} {k.tris():6d} tris {by / 1e6:5.2f} MB  built {ext.round(2)}  wanted {want.round(2)}  stretch {(want / ext).round(3)}')


if __name__ == '__main__': main()
