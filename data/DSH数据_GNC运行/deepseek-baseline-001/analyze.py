"""Offline analysis of one trial's raw 42 outputs (read-only evidence helper)."""
import csv
import json
import math
import sys
from pathlib import Path

d = Path(sys.argv[1])
t = [float(x) for x in (d/'time.42').read_text().split()]
svb = [[float(x) for x in l.split()] for l in (d/'svb.42').read_text().splitlines() if l.strip()]
wbn = [[float(x) for x in l.split()] for l in (d/'wbn.42').read_text().splitlines() if l.strip()]
qbn = [[float(x) for x in l.split()] for l in (d/'qbn.42').read_text().splitlines() if l.strip()]
H = [[float(x) for x in l.split()] for l in (d/'Hwhl.42').read_text().splitlines() if l.strip()]
rt = list(csv.DictReader((d/'RuntimeTelemetry.csv').open()))
err = [math.degrees(math.acos(max(-1, min(1, s[2])))) for s in svb]
rate = [math.degrees(math.sqrt(sum(v*v for v in s))) for s in wbn]
torque = [max(abs(float(r[f'WheelTorqueCmd{i}Nm'])) for i in range(4)) for r in rt]
print('n', len(t), 'dt', t[1]-t[0])
print('first sun err', err[0], 'last', err[-1])
print('max err', max(err), 'max rate', max(rate), 'max torque', max(torque), 'max H', max(max(abs(x) for x in r) for r in H))
# quaternion tracking error relative to ExpectedQbn (published reference)
ref = [[float(r[f'ExpectedQbn{x}']) for x in 'XYZS'] for r in rt]
ang = []
for q, r in zip(qbn, ref):
    dot = sum(a*b for a, b in zip(q, r))
    ang.append(math.degrees(2*math.acos(min(1.0, abs(dot)))))
print('ref tracking angle max', max(ang))
step = int(round(20/0.2))
for i in range(0, len(t), step):
    print(f'{t[i]:7.1f} sun {err[i]:7.3f} rate {rate[i]:7.4f} refang {ang[i]:8.3f} H {max(abs(x) for x in H[i]):7.3f} Tq {torque[i]:.4f}')
# final window extremes
hold = [i for i, x in enumerate(t) if x >= 1080-1e-9]
print('hold: sun max', max(err[i] for i in hold), 'rate max', max(rate[i] for i in hold))
