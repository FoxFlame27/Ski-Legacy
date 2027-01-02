"""Every car's light signature as the real one shows it, laid on the surface of its model's lamps.

  python3 light_signs.py <folder with the unpacked car_*.glb> <native/data/transport.json.zst> <out native/tools/cars/car_lights.json.zst>

The strokes are drawn by hand over flat pictures of the car's left half (carview, views lf and lr): cm from the middle of the car
and cm above the road, seen from in front or from behind; the other side is laid on the other lamp the same way. Out come the
two edges of each stroke in mm, a few mm before the glass. The build copies the file into native/data (CMakeLists.txt), where
game/car_lamps.cpp reads it.
"""
import json, struct, sys
import numpy as np
import zstandard

LINE, LEDS, LENS, PANEL = 0, 1, 2, 3


def bars(list_, w=1.0):
    return [(LINE, w, 0, p) for p in list_]


# role: [(style, breadth in cm, rounding, [(x, y), ...]), ...]; old: how bright the lamps the model brings with it stay
SIGNS = {
    # Model 3: the light guide along the lower rim of the lamp and up round its outer end; behind the C-shaped arch,
    # the brake light the whole of it, the indicator the bar in its middle
    'car_tesla_m3': {
        'old': {'head': 0.06, 'high': 0, 'drl': 0, 'tail': 0.12, 'third': 1, 'brake': 0.1, 'rev': 0.3, 'ind': 0.2, 'lensF': 0.22, 'lensR': 0.5},
        'drl': [(LINE, 1.7, 2, [(51.2, 69.7), (54.5, 68.7), (60.5, 68.2), (67, 68.2), (73, 70.1), (77.4, 72.6), (79.7, 76.2), (79.6, 80.5), (78.9, 83.6)])],
        'low': [(LENS, 4.6, 0, [(64.3, 73.0), (68.9, 73.0)]), (LENS, 4.2, 0, [(70.9, 75.9), (75.1, 75.9)])],
        'tail': [(LINE, 2.3, 2, [(37.8, 90.3), (41.2, 94.6), (44.2, 97.5), (52, 98.9), (60, 100.0), (67.5, 100.5), (71.6, 99.2), (73.6, 95.5), (73.4, 91.8), (70.6, 89.2), (64, 88.5), (56.6, 88.4)])],
        'brake': [(LINE, 2.7, 2, [(37.8, 90.3), (41.2, 94.6), (44.2, 97.5), (52, 98.9), (60, 100.0), (67.5, 100.5), (71.6, 99.2), (73.6, 95.5), (73.4, 91.8), (70.6, 89.2), (64, 88.5), (56.6, 88.4)])],
        'indr': [(LINE, 1.7, 0, [(46.5, 94.9), (69.5, 95.6)])],
        'rev': [(PANEL, 2.0, 0, [(47, 91.9), (55.5, 91.7)])],
        'indf': [(LINE, 1.4, 1, [(53.5, 72.6), (60, 76.1), (68, 80.2), (74.5, 83.2)])],
    },
    # RS 6: the slanted bars of the daytime light, the low beam's row of lenses below them; behind the thin line and the
    # upright segments that grow towards the outside
    'car_audi_rs6': {
        'old': {'head': 0.06, 'high': 0, 'drl': 0, 'tail': 0.12, 'third': 1, 'brake': 0.1, 'rev': 0.3, 'ind': 0.2, 'lensF': 0.22, 'lensR': 0.5},
        'drl': bars([[(52.2, 70.0), (53.7, 71.7)], [(55.1, 68.7), (57.1, 71.9)], [(57.8, 68.6), (59.9, 72.0)], [(60.9, 68.8), (62.7, 71.8)], [(64.0, 69.1), (65.3, 71.3)],
                     [(66.6, 69.4), (67.8, 70.9)], [(69.5, 69.5), (70.8, 71.2)], [(72.1, 69.9), (73.5, 71.6)], [(74.7, 70.3), (76.3, 71.9)], [(77.2, 70.6), (79.0, 72.3)]], 1.25)
               + bars([[(80.0, 71.0), (82.6, 75.5)], [(82.7, 71.2), (85.0, 76.0)]], 1.5),
        'low': [(LENS, 2.5, 0, [(x - 1.25, 67.0 + (x - 62) * 0.035), (x + 1.25, 67.0 + (x - 62) * 0.035)]) for x in (62.5, 66.5, 70.5, 74.5, 78.5)],
        'indf': [(LINE, 1.1, 0, [(50.5, 69.3), (60, 65.6), (70, 65.5), (84, 66.3)])],
        'tail': [(LINE, 1.0, 0, [(33.5, 91.0), (60.9, 90.7)]), (LINE, 1.0, 0, [(63.0, 90.7), (77.5, 90.2)])]
                + bars([[(x, 84.4), (x + 0.5, 84.4 + h)] for x, h in ((44.0, 3.2), (46.8, 3.6), (49.6, 4.0), (52.4, 4.3), (55.2, 4.5), (58.0, 4.6), (65.0, 4.6), (67.8, 4.6), (70.6, 4.6), (73.4, 4.5), (76.2, 4.3))], 1.5),
        'brake': [(PANEL, 2.0, 0, [(36.5, 93.0), (61.2, 94.2)]), (PANEL, 2.2, 0, [(63.2, 94.3), (77.5, 95.0)])],
        'indr': [(LINE, 1.2, 0, [(40, 92.3), (61, 92.6)]), (LINE, 1.2, 0, [(63.2, 92.6), (78, 92.8)])],
    },
    # e-tron GT: what its model brings with it is right; only its glass shines less
    'car_audi_etron_gt': {
        'old': {'lensF': 0.2},
        'indr': [(LINE, 1.5, 0, [(73.7, 89.4), (71.3, 84.3), (74.2, 82.2)]), (LINE, 1.5, 0, [(66.5, 88.6), (63.3, 84.3), (66.2, 82.3)]), (LINE, 1.4, 0, [(57.4, 87.6), (55.6, 84.4), (57.2, 82.4)]), (LINE, 1.4, 0, [(51.2, 87.0), (47.2, 84.4), (50.2, 82.5)])],
    },
    # X3: the two open L's; behind the claw round the lamp's rim and the bar across its middle
    'car_bmw_x3': {
        'old': {'head': 0.25, 'drl': 0, 'lensF': 0.2, 'lensR': 0.6},
        'drl': [(LINE, 1.7, 2, [(53.6, 81.2), (57.5, 80.8), (64, 81.2), (67.0, 82.6), (68.2, 85.6), (68.8, 87.4)]), (LINE, 1.5, 0, [(66.2, 89.4), (68.3, 87.7)]),
                (LINE, 1.7, 2, [(71.2, 82.0), (75, 81.7), (79.2, 82.3), (81.8, 84.2), (82.8, 87.2), (83.5, 89.0)]), (LINE, 1.5, 0, [(80.3, 91.2), (82.8, 89.5)])],
        'low': [(LENS, 4.8, 0, [(58.2, 86.1), (63.0, 86.1)]), (LENS, 5.0, 0, [(73.0, 87.9), (78.0, 87.9)])],
        'tail': [(LINE, 2.0, 0, [(35.6, 106.1), (49, 107.6), (63.2, 108.5)]), (LINE, 2.0, 0, [(38.6, 100.9), (50, 100.9), (63.2, 101.0)]),
                 (LINE, 2.3, 2, [(64.2, 108.8), (66.8, 110.2), (70, 112.8), (73.5, 113.3), (77.6, 111.3), (79.9, 107.5), (80.1, 102.2), (78.8, 98.2), (75.5, 97.2), (71, 97.7), (67.6, 99.9), (64.2, 101.0)])],
        'brake': [(LINE, 2.4, 0, [(35.6, 106.1), (49, 107.6), (63.2, 108.5)]), (LINE, 2.4, 0, [(38.6, 100.9), (50, 100.9), (63.2, 101.0)]),
                  (LINE, 2.7, 2, [(64.2, 108.8), (66.8, 110.2), (70, 112.8), (73.5, 113.3), (77.6, 111.3), (79.9, 107.5), (80.1, 102.2), (78.8, 98.2), (75.5, 97.2), (71, 97.7), (67.6, 99.9), (64.2, 101.0)])],
        'indr': [(LINE, 1.6, 0, [(36.8, 103.9), (63.2, 105.0)]), (LINE, 1.6, 0, [(64.2, 105.1), (75.4, 105.3)])],
    },
    # Huracan: the two Y's; behind the same again, lying on its side
    'car_lamborghini_huracan': {
        'old': {'head': 0.1, 'lensF': 0.12},
        'drl': [(LINE, 1.3, 0, [(53.0, 57.6), (55.9, 53.8)]), (LINE, 1.3, 0, [(58.7, 53.6), (62.9, 58.0), (64.9, 62.1)]), (LINE, 1.3, 0, [(65.2, 60.1), (67.6, 57.0), (65.5, 55.1)]), (LINE, 1.3, 0, [(70.3, 56.2), (74.0, 60.2), (78.4, 66.2)])],
        'low': [(LENS, 4.4, 0, [(56.0, 58.3), (60.4, 58.3)]), (LENS, 4.8, 0, [(68.0, 62.0), (72.8, 62.0)])],
        'tail': [(LINE, 1.5, 0, [(43.0, 86.6), (52.6, 85.9)]), (LINE, 1.5, 0, [(53.6, 85.8), (61.8, 85.1)]), (LINE, 1.5, 0, [(63.0, 85.0), (70.6, 84.2)]), (LINE, 1.5, 0, [(74.6, 83.0), (82.6, 75.3)]), (LINE, 1.3, 0, [(74.6, 83.0), (73.0, 79.6), (76.4, 75.0)])],
        'brake': [(PANEL, 2.3, 0, [(43.0, 86.6), (52.6, 85.9)]), (PANEL, 2.3, 0, [(53.6, 85.8), (61.8, 85.1)]), (PANEL, 2.3, 0, [(63.0, 85.0), (70.6, 84.2)]), (LINE, 2.3, 0, [(74.6, 83.0), (82.6, 75.3)])],
        'indr': [(LINE, 2.2, 0, [(75.8, 82.4), (83.0, 75.4)])],
    },
    # GLS: the three light elements beside the lenses; behind the two rings
    'car_mercedes_gls': {
        'old': {'head': 0.22, 'lensF': 0.2, 'lensR': 0.5},
        'drl': [(LINE, 1.2, 2, [(61.0, 99.4), (59.6, 98.0), (59.1, 95.0), (59.2, 92.9)]), (LINE, 1.3, 0, [(65.2, 99.4), (65.2, 93.9)]), (LINE, 1.3, 0, [(71.4, 101.0), (71.4, 94.7)])],
        'low': [(LENS, 7.0, 0, [(75.3, 96.7), (82.3, 96.7)]), (LENS, 3.0, 0, [(61.0, 95.4), (64.0, 95.4)]), (LENS, 3.0, 0, [(67.2, 96.2), (70.2, 96.2)])],
        'indf': [(LINE, 1.3, 1, [(59.0, 102.5), (69, 104.5), (79.5, 105.0), (84.8, 101.6)])],
        'tail': [(LINE, 1.5, 2, [(83.8, 118.0), (83.8, 114.9), (82.6, 113.6), (76, 113.6), (74.3, 114.9), (74.3, 119.2), (75.5, 120.4), (82.0, 120.4), (83.8, 119.0), (83.8, 117.0)]),
                 (LINE, 1.3, 1, [(66.6, 117.0), (66.6, 114.9), (64.5, 114.8), (48.2, 118.2), (48.0, 119.3), (50, 119.5), (65.6, 119.5), (66.6, 118.6), (66.6, 116.0)])],
        'brake': [(LINE, 2.2, 2, [(83.8, 118.0), (83.8, 114.9), (82.6, 113.6), (76, 113.6), (74.3, 114.9), (74.3, 119.2), (75.5, 120.4), (82.0, 120.4), (83.8, 119.0), (83.8, 117.0)]),
                  (LINE, 1.9, 1, [(66.6, 117.0), (66.6, 114.9), (64.5, 114.8), (48.2, 118.2), (48.0, 119.3), (50, 119.5), (65.6, 119.5), (66.6, 118.6), (66.6, 116.0)])],
        'indr': [(LEDS, 1.9, 0, [(74.2, 111.2), (86.2, 111.2)])],
    },
    # SLS: the low beam's lens between two wings of LEDs, the indicator above, the daytime light below; behind the ring
    'car_mercedes_sls': {
        'old': {'head': 0.6, 'lensF': 0.2},
        'drl': [(PANEL, 2.1, 0, [(70.4 + 2.15 * i, 57.3 + 0.16 * i), (72.1 + 2.15 * i, 57.4 + 0.16 * i)]) for i in range(6)],
        'low': [(LENS, 7.4, 0, [(71.4, 65.0), (78.8, 65.0)])],
        'indf': [(LEDS, 1.2, 0, [(71.5, 72.4), (84.6, 74.9)]), (LEDS, 1.2, 0, [(69.8, 70.2), (84.0, 72.6)])],
        'tail': [(LINE, 1.7, 2, [(86.9, 75.0), (86.3, 77.9), (83.2, 79.0), (75, 79.4), (67, 78.7), (61.8, 76.5), (57.2, 72.4), (53.3, 69.0), (52.3, 67.7), (57, 67.5), (67, 67.9), (76, 68.8), (84, 70.5), (86.9, 72.9), (86.9, 75.4)])],
        'brake': [(PANEL, 2.0, 0, [(58.2, 72.9), (70, 73.7), (85.3, 74.3)]), (LINE, 2.0, 2, [(86.9, 75.0), (86.3, 77.9), (83.2, 79.0), (75, 79.4), (67, 78.7), (61.8, 76.5), (57.2, 72.4), (53.3, 69.0), (52.3, 67.7), (57, 67.5), (67, 67.9), (76, 68.8), (84, 70.5), (86.9, 72.9), (86.9, 75.4)])],
        'indr': [(LEDS, 1.2, 0, [(65, 76.0), (85, 77.0)]), (LEDS, 1.2, 0, [(56.5, 69.8), (82.5, 71.5)])],
    },
    # Taycan: the four points round the lens; behind the one thin line over the whole breadth
    'car_porsche_taycan': {
        'old': {'head': 0.25, 'lensF': 0.25},
        'drl': [(PANEL, 1.5, 0, [(63.7, 71.5), (68.6, 72.5)]), (PANEL, 1.5, 0, [(79.3, 73.2), (85.3, 73.4)]), (PANEL, 1.8, 0, [(60.6, 65.6), (69.2, 65.6)]), (PANEL, 1.8, 0, [(78.6, 65.7), (86.0, 67.0)])],
        'low': [(LENS, 4.6, 0, [(71.5, 69.7), (76.1, 69.7)])],
        'tail': [(LINE, 1.2, 0, [(-57.5, 90.4), (-40, 90.9), (-20, 91.3), (0, 91.4), (20, 91.3), (40, 90.9), (57.5, 90.4)]), (LINE, 1.2, 1, [(58.4, 90.3), (70, 89.2), (78, 87.7), (82.6, 86.5)])],
        'brake': [(LINE, 2.2, 0, [(42.0, 89.1), (57.5, 88.7)]), (LINE, 2.2, 1, [(58.4, 88.7), (70, 87.9), (81.8, 85.9)])],
        'indr': [(LINE, 1.5, 1, [(59.8, 86.6), (70.6, 85.4), (80.4, 83.9)])],
    },
    # GR Yaris: the light guide along the lower rim and up the outer end, three lenses; behind the two C's one in the other
    'car_toyota_gr_yaris': {
        'old': {'head': 0.14, 'lensF': 0.2},
        'drl': [(LINE, 1.9, 2, [(51.5, 69.3), (60, 70.1), (69, 71.7), (72.0, 74.0), (73.1, 78.0), (73.0, 82.6)])],
        'low': [(LENS, 4.4, 0, [(49.2, 74.6), (53.6, 74.6)]), (LENS, 4.8, 0, [(56.2, 76.4), (61.0, 76.4)]), (LENS, 4.8, 0, [(63.6, 78.2), (68.4, 78.2)])],
        'indf': [(LINE, 1.5, 0, [(44, 75.8), (57, 80.9), (72, 86.0)])],
        'tail': [(LINE, 1.6, 2, [(53.4, 103.3), (62, 103.3), (67.0, 102.6), (68.0, 99.5), (67.6, 95.0), (65.4, 91.4), (61.5, 89.6), (54.6, 88.7)])],
        'brake': [(LINE, 1.6, 2, [(53.6, 101.7), (60, 101.9), (63.8, 101.0), (64.6, 97.6), (62.6, 94.2), (58.6, 92.2), (53.0, 91.0)])],
        'indr': [(PANEL, 2.4, 0, [(53.9, 95.7), (61.0, 95.7)])],
    },
    # Golf GTI: the light guides under the two lenses, the lit line in the grille between the lamps, the fog lights in the
    # honeycomb; behind the bent bars
    'car_vw_golf_gti': {
        'old': {'head': 0.06, 'high': 0, 'drl': 0, 'tail': 0.12, 'third': 1, 'brake': 0.1, 'rev': 0.3, 'ind': 0.2, 'lensF': 0.22, 'lensR': 0.5},
        'drl': [(LINE, 1.3, 1, [(44.8, 67.0), (53, 65.0), (61.2, 65.1), (63.0, 67.4), (64.6, 69.9)]), (LINE, 1.3, 1, [(62.8, 65.2), (70, 63.9), (77.2, 64.8), (79.0, 67.6), (80.9, 73.7)]),
                (LINE, 0.9, 0, [(6.5, 70.9), (26, 71.1), (46.3, 71.3)])],
        'low': [(LENS, 5.2, 0, [(53.0, 69.0), (58.2, 69.0)]), (LENS, 5.4, 0, [(68.6, 70.3), (74.0, 70.3)]), (LENS, 2.8, 0, [(56.6, 43.5), (59.4, 43.5)]), (LENS, 2.8, 0, [(69.1, 43.6), (71.9, 43.6)])],
        'tail': [(LINE, 1.2, 0, [(37.8, 97.0), (57.5, 97.2)]), (LINE, 1.5, 1, [(59.2, 97.4), (67.0, 97.6), (71.0, 96.6), (73.0, 92.6), (74.4, 88.4)]), (LINE, 1.2, 0, [(45.0, 91.7), (57.5, 92.0)]), (LINE, 1.5, 0, [(59.2, 90.2), (63.5, 89.0), (71.5, 89.0)])],
        'brake': [(LEDS, 1.9, 0, [(60.5, 95.4), (69.5, 95.4)]), (LEDS, 1.9, 0, [(60.5, 93.0), (69.5, 93.0)]), (PANEL, 2.2, 0, [(42.5, 94.4), (57.5, 94.6)]), (LINE, 1.9, 0, [(59.2, 90.2), (63.5, 89.0), (71.5, 89.0)])],
        'indr': [(LINE, 1.3, 0, [(60.0, 86.6), (73.5, 86.4)])],
    },
}

CT = {5120: np.int8, 5121: np.uint8, 5122: np.int16, 5123: np.uint16, 5125: np.uint32, 5126: np.float32}
NC = {'SCALAR': 1, 'VEC2': 2, 'VEC3': 3, 'VEC4': 4, 'MAT4': 16}


def triangles(path, fit):
    b = open(path, 'rb').read()
    n = struct.unpack('<I', b[12:16])[0]
    j, bin_ = json.loads(b[20:20 + n]), b[28 + n:]

    def acc(i):
        a = j['accessors'][i]; v = j['bufferViews'][a['bufferView']]; t = np.dtype(CT[a['componentType']]); c = NC[a['type']]
        st = v.get('byteStride') or t.itemsize * c
        raw = np.frombuffer(bin_, np.uint8, offset=v.get('byteOffset', 0) + a.get('byteOffset', 0), count=(a['count'] - 1) * st + t.itemsize * c)
        return np.ndarray((a['count'], c), t, raw, strides=(st, t.itemsize))

    out = []

    def walk(k, M):
        nd = j['nodes'][k]
        if 'matrix' in nd:
            L = np.array(nd['matrix'], float).reshape(4, 4).T
        else:
            L = np.eye(4); x, y, z, w = nd.get('rotation', [0, 0, 0, 1])
            R = np.array([[1 - 2 * (y * y + z * z), 2 * (x * y - z * w), 2 * (x * z + y * w)], [2 * (x * y + z * w), 1 - 2 * (x * x + z * z), 2 * (y * z - x * w)], [2 * (x * z - y * w), 2 * (y * z + x * w), 1 - 2 * (x * x + y * y)]])
            L[:3, :3] = R * np.array(nd.get('scale', [1, 1, 1]))[None, :]; L[:3, 3] = nd.get('translation', [0, 0, 0])
        M = M @ L
        if 'mesh' in nd:
            for p in j['meshes'][nd['mesh']]['primitives']:
                P = acc(p['attributes']['POSITION']).astype(float)
                P = (np.c_[P, np.ones(len(P))] @ (fit @ M).T)[:, :3]
                I = acc(p['indices']).ravel().astype(int) if 'indices' in p else np.arange(len(P))
                out.append(P[I[:len(I) // 3 * 3]].reshape(-1, 3, 3))
        for c in nd.get('children', []):
            walk(c, M)

    for r in j['scenes'][j.get('scene', 0)]['nodes']:
        walk(r, np.eye(4))
    return np.concatenate(out)


def surface(T, xy, front):
    """z of the outermost surface at each (x, y), nan where there is none"""
    s = 1 if front else -1
    m = T[:, :, 2].max(1) * s > 0.6 if front else T[:, :, 2].min(1) * s > 0.6
    T = T[m]
    a, b, c = T[:, 0], T[:, 1], T[:, 2]
    lo, hi = T[:, :, :2].min(1), T[:, :, :2].max(1)
    out = np.full(len(xy), np.nan)
    d = (b[:, 1] - c[:, 1]) * (a[:, 0] - c[:, 0]) + (c[:, 0] - b[:, 0]) * (a[:, 1] - c[:, 1])
    for k, (x, y) in enumerate(xy):
        h = np.nonzero((lo[:, 0] <= x) & (hi[:, 0] >= x) & (lo[:, 1] <= y) & (hi[:, 1] >= y) & (np.abs(d) > 1e-12))[0]
        if not len(h): continue
        u = ((b[h, 1] - c[h, 1]) * (x - c[h, 0]) + (c[h, 0] - b[h, 0]) * (y - c[h, 1])) / d[h]
        v = ((c[h, 1] - a[h, 1]) * (x - c[h, 0]) + (a[h, 0] - c[h, 0]) * (y - c[h, 1])) / d[h]
        q = (u >= -1e-6) & (v >= -1e-6) & (u + v <= 1 + 1e-6)
        if q.any():
            z = (u * a[h, 2] + v * b[h, 2] + (1 - u - v) * c[h, 2])[q]
            out[k] = (z * s).max() * s
    return out


def even(z, s):
    """without the dips into the gaps between two panels"""
    z = np.array(z) * s; n = len(z); ok = ~np.isnan(z)
    if not ok.any(): return None
    z = np.interp(np.arange(n), np.nonzero(ok)[0], z[ok])
    med = np.array([np.median(z[max(0, i - 3):i + 4]) for i in range(n)])
    z = np.where(z < med - 0.006, med, z)
    k = np.array([1, 2, 1.]) / 4
    for _ in range(2):
        z = np.maximum(z, np.convolve(np.pad(z, 1, 'edge'), k, 'valid'))
    return z * s


def path(pts, rounds, step=0.9):
    p = np.array(pts, float)
    for _ in range(rounds):
        q = [p[0]]
        for a, b in zip(p[:-1], p[1:]): q += [a * 0.75 + b * 0.25, a * 0.25 + b * 0.75]
        q.append(p[-1]); p = np.array(q)
    out = [p[0]]
    for a, b in zip(p[:-1], p[1:]):
        n = max(1, int(np.ceil(np.linalg.norm(b - a) / step)))
        out += [a + (b - a) * i / n for i in range(1, n + 1)]
    return np.array(out)


KINDS = ('head', 'high', 'drl', 'tail', 'third', 'brake', 'rev', 'ind', 'lensF', 'lensR')
DRAWN_UP = 2.0   # (carview stands the cars 2 cm above its floor, and the pictures were measured from the floor)


def main(folder, transport, dest):
    net = json.loads(zstandard.ZstdDecompressor().decompress(open(transport, 'rb').read(), max_output_size=1 << 30))['net']
    fit = {c['name']: np.array(c['fit'], float).reshape(4, 4).T for c in net['cars'] + net['carsFull']}
    out = {}
    for name in fit:
        roles = SIGNS.get(name.replace('_full', ''))
        if not roles: continue
        T = triangles(f'{folder}/{name}.glb', fit[name]); lost = 0; L = []
        for role, strokes in roles.items():
            if role == 'old': continue
            front = role in ('drl', 'low', 'indf')
            s = 1 if front else -1
            for style, w, rounds, pts in strokes:
                p = path(pts, rounds, 1.3 if style == LENS else 0.9) - [0, DRAWN_UP]
                t = np.gradient(p, axis=0); t /= np.maximum(np.linalg.norm(t, axis=1, keepdims=True), 1e-9)
                nrm = np.c_[-t[:, 1], t[:, 0]]
                A, B = p + nrm * w / 2, p - nrm * w / 2
                for side in ((1,) if p[:, 0].min() < 0 else (1, -1)):
                    E = []
                    for e in (A, B):
                        xy = np.c_[e[:, 0] * side, e[:, 1]] / 100
                        z = even(surface(T, xy, front), s)
                        if z is None: lost += 1; break
                        E.append(np.c_[xy, z + s * 0.004])
                    if len(E) < 2: continue
                    # (both edges about as deep: no edge hangs down into a gap)
                    for a, b in zip(*E):
                        d = (a[2] - b[2]) * s
                        if abs(d) > 0.05: (b if d > 0 else a)[2] = (a if d > 0 else b)[2] - s * 0.05
                    L.append({'role': role, 'style': style, 'e': [int(round(v * 1000)) for a, b in zip(*E) for v in (*a, *b)]})
        out[name] = {'strokes': L}
        if 'old' in roles: out[name]['old'] = [roles['old'].get(k, 1) for k in KINDS]
        print(name, len(T), 'triangles,', len(L), 'strokes, off the car:', lost)
    open(dest, 'wb').write(zstandard.ZstdCompressor(level=19).compress(json.dumps(out, separators=(',', ':')).encode()))


main(*sys.argv[1:4])
