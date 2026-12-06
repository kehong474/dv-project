import csv, math
base = r'runs/deepseek-baseline-001/trials/t02-kp10-kd30/InOut'
rt = list(csv.DictReader(open(base + '/RuntimeTelemetry.csv')))
q = [[float(x) for x in l.split()] for l in open(base + '/qbn.42').read().splitlines() if l.strip()]
print('t     estErrArcmin  refang_deg  err_vec(x,y,z)          Tcmd(w0..w3)                 Tbody_from_wheels')
axes = [[1, 1, 1], [-1, 1, 1], [-1, -1, 1], [1, -1, 1]]
n = math.sqrt(3)
for i in range(0, len(rt), 500):
    r = rt[i]
    ref = [float(r['ExpectedQbn' + c]) for c in 'XYZS']
    e = [0, 0, 0, 0]
    # error = q_meas^-1 * q_ref  (body frame), then component vector
    qm = q[i]
    inv = [-qm[0], -qm[1], -qm[2], qm[3]]
    # quaternion multiply inv*ref
    w1, x1, y1, z1 = inv[3], inv[0], inv[1], inv[2]
    w2, x2, y2, z2 = ref[3], ref[0], ref[1], ref[2]
    e = [w1*x2 + x1*w2 + y1*z2 - z1*y2,
         w1*y2 - x1*z2 + y1*w2 + z1*x2,
         w1*z2 + x1*y2 - y1*x2 + z1*w2,
         w1*w2 - x1*x2 - y1*y2 - z1*z2]
    ang = math.degrees(2 * math.atan2(math.sqrt(sum(v*v for v in e[:3])), abs(e[3])))
    tq = [float(r['WheelTorqueCmd%dNm' % k]) for k in range(4)]
    tb = [sum(axes[k][j] * tq[k] / n for k in range(4)) for j in range(3)]
    print('%5.0f %10.3f %10.4f  (%+.2e,%+.2e,%+.2e)  (%+.4f,%+.4f,%+.4f,%+.4f)  (%+.2e,%+.2e,%+.2e)' % (
        float(r['TimeSec']), float(r['EstimatedAttitudeErrorArcmin']), ang,
        e[0], e[1], e[2], tq[0], tq[1], tq[2], tq[3], tb[0], tb[1], tb[2]))
