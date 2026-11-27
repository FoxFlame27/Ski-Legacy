#!/usr/bin/env python3
# The animator's clips (Morro Motion, Nov 2026: one .glb on the Mixamo skeleton) -> public/models/ski_anims.bin, the
# skeleton-independent pose tracks the native game retargets onto its own characters (native/src/player/ski_clips.cpp).
#
#   python3 tools/build-ski-anims.py <Ski_Anims_01_Morro_GLB_v01.glb> [public/models/ski_anims.bin]
#
# Per frame and body bone: D = Ry(-skiYaw) * W(t) * W(rest)^-1, the bone's turn from the reference (T-) pose in model
# space, seen from the skis' heading (so a clip that turns on the spot, the carve and the 360, is a pose over the skis);
# where the hips ride over the feet; where the knees point. The game puts D on its own rest pose (bone directions
# aligned), the hips over its own skis and solves the legs.
import sys, os, struct, math
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from skianim_lib import *

BONES = ['Hips', 'Spine', 'Spine1', 'Spine2', 'Neck', 'Head', 'LeftShoulder', 'RightShoulder', 'LeftArm', 'LeftForeArm', 'LeftHand',
         'RightArm', 'RightForeArm', 'RightHand', 'LeftUpLeg', 'LeftLeg', 'LeftFoot', 'RightUpLeg', 'RightLeg', 'RightFoot']   # RigModel::B
CHILD = {'Hips': 'Spine', 'Spine': 'Spine1', 'Spine1': 'Spine2', 'Spine2': 'Neck', 'Neck': 'Head', 'Head': None,
         'LeftShoulder': 'LeftArm', 'LeftArm': 'LeftForeArm', 'LeftForeArm': 'LeftHand', 'LeftHand': 'LeftHandMiddle1',
         'RightShoulder': 'RightArm', 'RightArm': 'RightForeArm', 'RightForeArm': 'RightHand', 'RightHand': 'RightHandMiddle1',
         'LeftUpLeg': 'LeftLeg', 'LeftLeg': 'LeftFoot', 'LeftFoot': 'LeftToeBase', 'RightUpLeg': 'RightLeg', 'RightLeg': 'RightFoot', 'RightFoot': 'RightToeBase'}
CLIPS = [('ski_idle', 15), ('ski_turn_left', 30), ('ski_turn_right', 30), ('ski_jump', 30), ('ski_trick_360', 30), ('walk', 30), ('run', 30)]
CM = 0.01

def main():
    src = sys.argv[1]
    out = sys.argv[2] if len(sys.argv) > 2 else os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'public', 'models', 'ski_anims.bin')
    g = Glb(src)
    N = g.node
    bi = [N(b) for b in BONES]
    P0, Q0 = g.world(*g.sample(None, 0))
    buf = bytearray()
    buf += b'SKA1' + struct.pack('<II', len(BONES), len(CLIPS))
    for b in BONES:
        c = CHILD[b]
        d = vnorm(vsub(P0[N(c)], P0[N(b)])) if c else (0, 1, 0)
        nrm = (0, -1, 0) if b.endswith('Hand') else (0, 0, 1)   # the palms face down in the T-pose
        buf += struct.pack('<6f', *d, *nrm)
    leg = vlen(vsub(P0[N('LeftLeg')], P0[N('LeftUpLeg')])) + vlen(vsub(P0[N('LeftFoot')], P0[N('LeftLeg')]))
    buf += struct.pack('<2f', leg*CM, P0[N('Hips')][1]*CM)
    print('reference: leg %.1f cm, hips %.1f cm' % (leg, P0[N('Hips')][1]))
    for name, fps in CLIPS:
        dur = g.duration(name)
        n = int(round(dur*fps)) + 1
        skis = name.startswith('ski_')
        frames = []
        for k in range(n):
            t = min(dur, k/fps)
            P, Q = g.world(*g.sample(name, t))
            yaw = 0.0
            if skis:
                f = vadd(qrot(Q[N('Left_Ski_Bone')], (0, 0, 1)), qrot(Q[N('Right_Ski_Bone')], (0, 0, 1)))
                yaw = math.atan2(f[0], f[2])
            qy = (0, math.sin(-yaw/2), 0, math.cos(-yaw/2))
            row = []
            for i in bi: row += list(qnorm(qmul(qy, qmul(Q[i], qconj(Q0[i])))))
            ank = vscale(vadd(P[N('LeftFoot')], P[N('RightFoot')]), .5)
            hj = vscale(vadd(P[N('LeftUpLeg')], P[N('RightUpLeg')]), .5)
            row += list(vscale(qrot(qy, vsub(hj, ank)), CM))                      # the hip joints' middle over the ankles' middle
            row += [P[N('Hips')][0]*CM, P[N('Hips')][1]*CM, P[N('Hips')][2]*CM]   # the hips bone (the clips on foot)
            for s in ('Left', 'Right'):                                           # the knee: off the hip-ankle line
                a, kn, c = P[N(s + 'UpLeg')], P[N(s + 'Leg')], P[N(s + 'Foot')]
                ax = vnorm(vsub(c, a)); v = vsub(kn, a); d = sum(x*y for x, y in zip(v, ax))
                row += list(vnorm(qrot(qy, vsub(v, vscale(ax, d)))))
            frames.append((row, yaw, P))
        # the ground speed a cycle on foot walks at: how fast the standing foot slides back
        speed = 0.0
        if not skis:
            sl = []
            for s in ('LeftFoot', 'RightFoot'):
                ys = [f[2][N(s)][1] for f in frames]; lo = min(ys)
                for k in range(1, n):
                    if ys[k] < lo + 2.0 and ys[k - 1] < lo + 2.0: sl.append(-(frames[k][2][N(s)][2] - frames[k - 1][2][N(s)][2])*fps*CM)
            sl = [v for v in sl if v > 0]
            sl.sort(); speed = sl[len(sl)//2] if sl else 0
        nm = name.encode()[:23]
        buf += nm + b'\0'*(24 - len(nm)) + struct.pack('<fIf', fps, n, speed)
        for row, _, _ in frames: buf += struct.pack('<%df' % len(row), *row)
        yaws = [math.degrees(f[1]) for f in frames]
        print('%-15s %3d frames at %d fps (%.2f s), ski yaw %.0f .. %.0f deg, ground speed %.2f m/s' % (name, n, fps, dur, min(yaws), max(yaws), speed))
    open(out, 'wb').write(buf)
    print('wrote', os.path.normpath(out), len(buf), 'bytes')
main()
