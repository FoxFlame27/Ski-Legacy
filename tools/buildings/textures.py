"""Tileable textures for the hand-modelled village buildings (tools/buildings/village.py): numpy only, seeded, so every
run writes the same pixels. Wood, plaster and stone are kept near neutral: the materials tint them (baseColorFactor), and
nothing but the window panes is warm and bright enough for the engine's night glow (shaders.h addNightGlow: red - 0.8 x
blue of the raw texel)."""
import io
import numpy as np
from PIL import Image, ImageDraw, ImageFont

N = 512
_cache = {}


def rng(k):
    return np.random.default_rng(1000 + k)


def noise(k, n=N, fx=4.0, fy=4.0, p=2.0, m=None):
    """periodic filtered noise, 0 mean, unit variance; fx / fy: the lowest cycles per tile along x / y"""
    m = m or n
    w = np.fft.rfft2(rng(k).standard_normal((m, n)))
    ky = np.fft.fftfreq(m)[:, None] * m / fy
    kx = np.fft.rfftfreq(n)[None] * n / fx
    r = np.sqrt(kx * kx + ky * ky)
    f = np.where(r > 0, 1 / (1 + r ** p), 0)
    o = np.fft.irfft2(w * f, s=(m, n))
    return (o - o.mean()) / o.std()


def srgb(a):
    a = np.clip(a, 0, 1)
    return np.where(a <= .0031308, a * 12.92, 1.055 * a ** (1 / 2.4) - .055)


def img(lin):
    return Image.fromarray((srgb(lin) * 255 + .5).astype(np.uint8), 'RGB')


def normal(h, strength):
    """height (in texels) -> tangent-space normal map (v runs down the image, glTF: green up)"""
    gx = (np.roll(h, -1, 1) - np.roll(h, 1, 1)) * .5 * strength
    gy = (np.roll(h, -1, 0) - np.roll(h, 1, 0)) * .5 * strength
    n = np.stack([-gx, gy, np.ones_like(h)], -1)
    n /= np.linalg.norm(n, axis=-1, keepdims=True)
    return Image.fromarray(((n * .5 + .5) * 255 + .5).astype(np.uint8), 'RGB')


def tone(v, a, b):
    v = np.clip(v, 0, 1)[..., None]
    return np.asarray(a) * (1 - v) + np.asarray(b) * v


def plaster():
    big, mid, fine = noise(1, fx=2, fy=2, p=2.4), noise(2, fx=14, fy=10, p=2.2), noise(3, fx=70, fy=70, p=2)
    v = .5 + .10 * big + .07 * mid + .05 * fine
    c = tone(v, (.70, .68, .64), (.93, .92, .885))
    return img(c), normal(.9 * mid + .5 * fine, .55)


def grain(k, m, n=N):
    g = noise(k, n, fx=1.2, fy=26, p=1.7, m=m) * .65 + noise(k + 1, n, fx=5, fy=70, p=1.9, m=m) * .45
    return g


def boards(rows=10, k=20):
    """horizontal boards along u, each with its own tone, grain, knots and a dark joint"""
    h = np.zeros((N, N)); v = np.zeros((N, N)); dark = np.zeros((N, N))
    edges = np.round(np.linspace(0, N, rows + 1)).astype(int)
    r = rng(k)
    X = np.arange(N)
    for i in range(rows):
        y0, y1 = edges[i], edges[i + 1]
        m = y1 - y0
        g = np.roll(grain(k + 3 + i * 2, 128), int(r.integers(N)), 1)[8:8 + m]
        t = np.linspace(0, 1, m, endpoint=False)[:, None]
        tn = r.normal(0, .11)
        row = .5 + tn + .15 * g
        # knots
        for _ in range(int(r.integers(0, 3))):
            kx, ky, kr = r.integers(N), r.uniform(.25, .75) * m, r.uniform(2.5, 5)
            dx = (X - kx + N // 2) % N - N // 2
            d = np.sqrt((dx[None] / 1.9) ** 2 + ((np.arange(m)[:, None] - ky)) ** 2) / kr
            row = row - .33 * np.exp(-d ** 2) + .05 * np.sin(d * 5) * np.exp(-d / 2.2)
        joint = int(r.integers(N))
        jd = np.abs((X - joint + N // 2) % N - N // 2)
        ed = np.minimum(t * m, m - t * m)
        prof = np.clip(ed / 3.2, 0, 1) ** .6 * np.clip(jd / 1.6, 0, 1)[None]
        v[y0:y1] = row; h[y0:y1] = prof * 5 + .5 * g
        dark[y0:y1] = 1 - np.clip(ed / 2.0, 0, 1) * np.clip(jd / 1.2, 0, 1)[None]
    c = tone(v, (.30, .245, .20), (.70, .61, .52)) * (1 - .80 * dark[..., None])
    return img(c), normal(h, .55)


def logs():
    """round logs lying along u"""
    rows = 6; m = N / rows; r = rng(70)
    Y = (np.arange(N) % m)[:, None] / m; row = (np.arange(N) // m).astype(int)
    p = np.sqrt(np.clip(1 - (2 * Y - 1) ** 2, 0, 1))
    g = np.concatenate([np.roll(grain(71 + i, 128), int(r.integers(N)), 1)[:int((row == i).sum())] for i in range(rows)])
    v = .5 + r.normal(0, .06, rows)[row][:, None] + .13 * g
    cr = np.clip(noise(78, fx=1.2, fy=30, p=2.2) - 1.7, 0, 1)
    c = tone(v, (.33, .27, .22), (.72, .63, .53)) * (.25 + .75 * np.clip(p * 1.25, 0, 1) ** .8)[..., None] * (1 - .5 * cr[..., None])
    return img(c), normal(np.repeat(p, N, 1) * m * .55 + .5 * g - 2 * cr, .6)


def wood():
    """plain sawn wood, the grain along u: beams, frames, rails, painted boards"""
    g = grain(60, N)
    v = .55 + .14 * g + .05 * noise(63, fx=2, fy=2)
    cr = np.clip(noise(64, fx=1.5, fy=34, p=2.2) - 1.9, 0, 1)   # drying cracks
    c = tone(v, (.36, .30, .25), (.72, .64, .55)) * (1 - .55 * cr[..., None])
    return img(c), normal(.7 * g - 3 * cr, .5)


def cells(k, count, asp=1.0, jitter=.42):
    """jittered-grid Voronoi, periodic: (cell id, distance to the border in texels)"""
    ny = int(round(np.sqrt(count * asp))); nx = int(round(count / ny))
    r = rng(k)
    px, py, ids = [], [], []
    for j in range(ny):
        for i in range(nx):
            x = (i + .5 + (.5 if j % 2 else 0) + r.uniform(-jitter, jitter)) / nx * N
            y = (j + .5 + r.uniform(-jitter * .7, jitter * .7)) / ny * N
            for ox in (-N, 0, N):
                for oy in (-N, 0, N):
                    px.append(x + ox); py.append(y + oy); ids.append(j * nx + i)
    px, py, ids = np.array(px), np.array(py), np.array(ids)
    keep = (px > -110) & (px < N + 110) & (py > -110) & (py < N + 110)
    px, py, ids = px[keep], py[keep], ids[keep]
    wx, wy = noise(k + 1, fx=9, fy=9) * 2.2, noise(k + 2, fx=9, fy=9) * 2.2
    Y, X = np.mgrid[0:N, 0:N].astype(float)
    X += wx; Y += wy
    a = np.sqrt(asp)
    d1 = np.full((N, N), 1e9); i1 = np.zeros((N, N), int)
    for q in range(len(px)):
        d = ((X - px[q]) / a) ** 2 + ((Y - py[q]) * a) ** 2
        m = d < d1
        d1[m] = d[m]; i1[m] = q
    bd = np.full((N, N), 1e9)
    for q in range(len(px)):
        ex, ey = (px[q] - px[i1]) / a, (py[q] - py[i1]) * a
        L = np.hypot(ex, ey)
        ok = L > 1e-6
        mx, my = (px[q] + px[i1]) / 2, (py[q] + py[i1]) / 2
        dd = np.where(ok, ((mx - X) / a * ex + (my - Y) * a * ey) / np.maximum(L, 1e-6), 1e9)
        bd = np.minimum(bd, dd)
    return ids[i1], np.maximum(bd, 0)


def stone():
    idc, bd = cells(80, 46, asp=1.7)
    r = rng(83)
    n = idc.max() + 1
    base = np.array([(.36, .355, .345), (.46, .44, .41), (.29, .295, .30), (.52, .49, .44), (.41, .385, .345), (.33, .325, .31)])
    col = base[r.integers(0, len(base), n)] * r.uniform(.85, 1.15, (n, 1))
    f, m = noise(84, fx=30, fy=30, p=1.6), noise(85, fx=8, fy=8)
    c = col[idc] * (1 + .10 * f + .08 * m)[..., None]
    mort = np.clip(1 - (bd - 3.4) / 2.2, 0, 1)
    c = c * (1 - mort[..., None]) + np.array((.55, .53, .49)) * (1 + .07 * f)[..., None] * mort[..., None]
    c *= (1 - .32 * np.exp(-((bd - 5.0) / 1.8) ** 2))[..., None]
    h = np.clip((bd - 3) / 11, 0, 1) ** .5 * 7 + .55 * f + .8 * m
    return img(c), normal(h, .62)


def ashlar():
    """dressed blocks in courses (the church tower's corners, the town hall's base)"""
    h = np.zeros((N, N)); c = np.zeros((N, N, 3)); r = rng(90)
    f, m = noise(91, fx=40, fy=40, p=1.6), noise(92, fx=6, fy=6)
    rows = 6; H = N / rows
    Y, X = np.mgrid[0:N, 0:N].astype(float)
    row = (Y // H).astype(int)
    per = 3
    off = np.where(row % 2, .5, 0) * N / per
    col = (((X + off) % N) // (N / per)).astype(int)
    fx, fy = ((X + off) % (N / per)), Y % H
    e = np.minimum(np.minimum(fx, N / per - fx), np.minimum(fy, H - fy))
    t = r.uniform(.82, 1.12, (rows, per))[row, col]
    c = np.array((.55, .53, .495)) * (t * (1 + .06 * f + .06 * m))[..., None]
    c *= (1 - .45 * np.clip(1 - e / 2.6, 0, 1))[..., None]
    h = np.clip(e / 5, 0, 1) * 4 + .5 * f
    return img(c), normal(h, .5)


def shingle():
    """larch shingles, the courses across u, laid down the slope along +v"""
    r = rng(100); rows = 9; H = N / rows
    c = np.zeros((N, N)); h = np.zeros((N, N))
    g = grain(101, N).T
    for j in range(rows + 1):
        xs = [0]
        while xs[-1] < N - 26: xs.append(xs[-1] + int(r.integers(26, 52)))
        xs[-1] = N
        if j == rows: break
        for a, b in zip(xs[:-1], xs[1:]):
            y0, y1 = int(j * H), int((j + 1) * H)
            drop = int(r.integers(-3, 4))
            t = np.linspace(0, 1, y1 - y0)[:, None]
            x = np.arange(b - a)[None]
            e = np.minimum(x, b - a - 1 - x)
            c[y0:y1, a:b] = r.normal(.5, .13) + .10 * g[y0:y1, a:b] - .55 * np.clip(1 - e / 1.5, 0, 1) - .5 * np.clip(1 - t * H / (5 + drop), 0, 1)
            h[y0:y1, a:b] = t * 6 + np.clip(e / 2, 0, 1) * 2
    col = tone(c, (.16, .145, .13), (.46, .42, .38))
    return img(col), normal(h, .5)


def snow():
    a, b, f = noise(110, fx=3, fy=3, p=2.6), noise(111, fx=16, fy=16, p=2.4), noise(112, fx=110, fy=110, p=1.5)
    v = .6 + .12 * a + .08 * b + .05 * f
    return img(tone(v, (.80, .83, .88), (.93, .945, .965))), normal(1.8 * a + 1.4 * b + .35 * f, .35)


def green():
    """a tuft of fir twigs with red berries (the winter window boxes, wreaths, garlands)"""
    r = rng(120); im = Image.new('RGB', (N, N), (16, 34, 18)); d = ImageDraw.Draw(im)
    for q in range(5200):
        x, y = r.uniform(0, N, 2); a = r.uniform(0, np.pi * 2); L = r.uniform(9, 24)
        s = r.uniform(.5, 1.35) * (q / 5200 * .6 + .5)
        col = (int(34 * s), int(74 * s), int(36 * s))
        for ox in (-N, 0, N):
            for oy in (-N, 0, N):
                if -30 < x + ox < N + 30 and -30 < y + oy < N + 30:
                    d.line((x + ox, y + oy, x + ox + np.cos(a) * L, y + oy + np.sin(a) * L), fill=col, width=2)
    for q in range(110):
        x, y = r.uniform(0, N, 2); rad = r.uniform(5, 8.5)
        for ox in (-N, 0, N):
            for oy in (-N, 0, N):
                X, Y = x + ox, y + oy
                d.ellipse((X - rad, Y - rad, X + rad, Y + rad), fill=(120, 14, 14)); d.ellipse((X - rad * .6, Y - rad * .7, X + rad * .3, Y + rad * .2), fill=(190, 34, 28))
    a = np.asarray(im).astype(float).mean(-1)
    return im, normal(a / 14, .5)


def pane():
    """a lit pane as the engine's night glow wants it; by day the material's dark blue factor makes it glass"""
    Y = np.linspace(0, 1, 64)[:, None]
    X = np.linspace(-1, 1, 64)[None]
    k = np.clip(1.0 - .16 * X ** 2 - .22 * Y, 0, 1)
    return img(np.stack([.98 * k, .74 * k, .15 * k], -1)), None


def curtain():
    X = np.linspace(0, 1, 128, endpoint=False)[None]
    f = .5 + .5 * np.sin(X * np.pi * 2 * 7 + .8 * np.sin(X * np.pi * 4))
    k = np.repeat(.62 + .34 * f, 128, 0)
    return img(np.stack([.95 * k, .84 * k, .50 * k], -1)), None


def display(kind):
    """what stands behind a shop's glass: a warm-lit room with shelves of goods (the lit wall is what glows at night)"""
    W, H = 512, 384; r = rng({'bread': 200, 'ski': 210, 'gift': 220, 'coat': 230, 'cafe': 240}[kind]); S = 2
    im = Image.new('RGB', (W * S, H * S)); d = ImageDraw.Draw(im)
    for y in range(H * S):
        k = 1 - .42 * y / (H * S); d.line((0, y, W * S, y), fill=(int(255 * k), int(214 * k), int(122 * k)))
    R = lambda x0, y0, x1, y1, c, rad=0: d.rounded_rectangle((x0 * S, y0 * S, x1 * S, y1 * S), rad * S, fill=c)
    wood, dark = (92, 56, 30), (52, 30, 17)
    for x in np.linspace(40, W - 40, 5): d.polygon([((x - 9) * S, 26 * S), ((x + 9) * S, 26 * S), ((x + 4) * S, 14 * S), ((x - 4) * S, 14 * S)], fill=dark); d.line((x * S, 0, x * S, 14 * S), fill=dark, width=S); d.ellipse(((x - 6) * S, 22 * S, (x + 6) * S, 33 * S), fill=(255, 238, 170))
    pick = lambda c: c[int(r.integers(len(c)))]
    if kind in ('bread', 'gift'):
        for yy in (130, 215, 300):
            R(0, yy, W, yy + 9, wood); R(0, yy + 9, W, yy + 14, dark); x = 8
            while x < W - 40:
                if kind == 'bread':
                    w = r.uniform(26, 58); h = r.uniform(17, 27); c = pick([(176, 106, 44), (150, 84, 32), (198, 134, 66), (120, 66, 28)])
                    d.ellipse((x * S, (yy - h) * S, (x + w) * S, (yy + h * .5) * S), fill=c); R(x, yy, x + w, yy + 9, wood)
                    for q in range(3): a = x + w * (.28 + .2 * q); d.line((a * S, (yy - h * .72) * S, (a + 5) * S, (yy - h * .3) * S), fill=(236, 196, 132), width=2 * S)
                else:
                    w = r.uniform(18, 40); h = r.uniform(24, 56); c = pick([(150, 30, 28), (34, 78, 62), (222, 206, 172), (44, 66, 96), (164, 112, 48)])
                    R(x, yy - h, x + w, yy, c, 2); q = pick([(230, 190, 96), (240, 232, 214), (150, 30, 28)]); R(x + w * .42, yy - h, x + w * .58, yy, q); R(x, yy - h * .55, x + w, yy - h * .43, q)
                x += w + r.uniform(5, 13)
        R(0, 330, W, H, wood); R(0, 330, W, 337, (140, 92, 52))
    elif kind == 'ski':
        R(0, 300, W, H, wood); R(0, 300, W, 307, (140, 92, 52)); R(0, 92, W, 99, dark)
        for i in range(17):
            x = 14 + i * 30; c = pick([(170, 32, 30), (28, 70, 120), (30, 30, 34), (226, 226, 222), (36, 110, 96), (214, 140, 34)]); e = pick([(240, 240, 236), (30, 30, 34), (214, 140, 34)])
            for q in (0, 11): R(x + q, 56 + (i % 3) * 7, x + q + 8, 300, c, 4); R(x + q, 170, x + q + 8, 200, (26, 26, 28)); R(x + q + 2, 84, x + q + 6, 150, e)
        for i in range(8):
            x = 20 + i * 62; c = pick([(170, 32, 30), (28, 70, 120), (34, 34, 38), (226, 226, 222)]); R(x, 318, x + 17, 362, c, 4); R(x, 348, x + 34, 366, c, 5); R(x, 330, x + 19, 334, (20, 20, 22))
    elif kind == 'coat':
        R(0, 340, W, H, wood); R(0, 86, W, 91, dark)
        for i in range(8):
            x = 34 + i * 63; c = pick([(150, 30, 28), (28, 66, 74), (212, 196, 162), (40, 56, 88), (120, 74, 40), (52, 86, 62)]); k = tuple(int(v * .72) for v in c)
            d.polygon([((x - 13) * S, 104 * S), ((x + 13) * S, 104 * S), ((x + 25) * S, 122 * S), ((x + 22) * S, 262 * S), ((x - 22) * S, 262 * S), ((x - 25) * S, 122 * S)], fill=c); d.line((x * S, 104 * S, x * S, 262 * S), fill=k, width=2 * S)
            for q in range(3): d.line(((x - 23) * S, (150 + q * 34) * S, (x + 23) * S, (150 + q * 34) * S), fill=k, width=2 * S)
            R(x - 15, 96, x + 15, 108, k, 5)
    else:
        for yy in (96, 150):
            R(20, yy, W - 20, yy + 6, wood)
            for x in np.arange(30, W - 40, 21): c = pick([(236, 228, 210), (150, 40, 32), (70, 96, 74), (188, 126, 60)]); R(x, yy - r.uniform(14, 34), x + 12, yy, c, 3)
        for i in range(3):   # tables with cups, people-high chairs
            x = 90 + i * 166; R(x - 46, 270, x + 46, 277, wood, 3); R(x - 4, 277, x + 4, H, dark)
            for q in (-68, 68): R(x + q - 4, 222, x + q + 4, H, dark, 2); R(x + min(q, q * .55), 300, x + max(q, q * .55), 307, dark)
            for q in (-22, 14): R(x + q, 259, x + q + 13, 270, (244, 238, 224), 3)
            R(x - 3, 252, x + 3, 270, (150, 30, 28)); d.ellipse(((x - 9) * S, 240 * S, (x + 9) * S, 256 * S), fill=(168, 40, 34))
        R(0, 366, W, H, dark)
    return im.resize((W, H), Image.LANCZOS), None


def rock():
    """one dressed granite face: speckled, faintly pitted (single stones, steps, basins), near neutral"""
    a, b, f = noise(130, fx=3, fy=3, p=2.3), noise(131, fx=18, fy=18, p=2.0), noise(132, fx=120, fy=120, p=1.3)
    v = .52 + .10 * a + .07 * b + .10 * f
    return img(tone(v, (.36, .355, .35), (.66, .65, .63))), normal(1.6 * a + 1.5 * b + .5 * f, .6)


def white():
    return Image.new('RGB', (8, 8), (255, 255, 255)), None


FONTS = {'serif': '/usr/share/fonts/truetype/crosextra/Caladea-Bold.ttf', 'italic': '/usr/share/fonts/truetype/crosextra/Caladea-BoldItalic.ttf'}


def font(kind, size):
    return ImageFont.truetype(FONTS[kind], size)


def get(name):
    if name not in _cache:
        if name.startswith('show_'): _cache[name] = display(name[5:]); return _cache[name]
        _cache[name] = {'plaster': plaster, 'boards': boards, 'logs': logs, 'wood': wood, 'stone': stone, 'ashlar': ashlar, 'shingle': shingle, 'snow': snow,
                        'green': green, 'pane': pane, 'curtain': curtain, 'white': white, 'rock': rock}[name]()
    return _cache[name]


def webp(im, q=88):
    b = io.BytesIO(); im.save(b, 'WEBP', quality=q, method=4); return b.getvalue()


if __name__ == '__main__':
    import sys
    S = Image.new('RGB', (N * 5, N * 4))
    for i, n in enumerate(['plaster', 'boards', 'wood', 'stone', 'ashlar', 'shingle', 'snow', 'green']):
        c, nm = get(n)
        S.paste(c, (i % 5 * N, i // 5 * 2 * N)); S.paste(nm, (i % 5 * N, (i // 5 * 2 + 1) * N))
    S.resize((N * 5 * 3 // 4, N * 3)).save(sys.argv[1])
