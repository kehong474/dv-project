"""Summary metrics for the report (read-only)."""
import csv, json, math
from pathlib import Path

for tag in ['t01-starter', 't02-kp10-kd30']:
    d = Path('runs/deepseek-baseline-001/trials') / tag / 'InOut'
    t = [float(x) for x in (d / 'time.42').read_text().split()]
    svb = [[float(x) for x in l.split()] for l in (d / 'svb.42').read_text().splitlines() if l.strip()]
    wbn = [[float(x) for x in l.split()] for l in (d / 'wbn.42').read_text().splitlines() if l.strip()]
    hw = [[float(x) for x in l.split()] for l in (d / 'Hwhl.42').read_text().splitlines() if l.strip()]
    rt = list(csv.DictReader((d / 'RuntimeTelemetry.csv').open()))
    err = [math.degrees(math.acos(max(-1, min(1, s[2])))) for s in svb]
    rate = [math.degrees(math.sqrt(sum(v * v for v in s))) for s in wbn]
    tq = [max(abs(float(r[f'WheelTorqueCmd{i}Nm'])) for i in range(4)) for r in rt]
    hold = [i for i, x in enumerate(t) if x >= 1080 - 1e-9]
    # first time inside 2 deg and never leaves afterwards
    inside = [i for i in range(len(t)) if err[i] <= 2.0]
    last_out = max([i for i in range(len(t)) if err[i] > 2.0], default=-1)
    settle2 = t[last_out + 1] if last_out + 1 < len(t) else None
    last_out01 = max([i for i in range(len(t)) if err[i] > 0.1], default=-1)
    settle01 = t[last_out01 + 1] if last_out01 + 1 < len(t) else None
    hmax = max(abs(x) for r in hw for x in r)
    hi = max(range(len(hw)), key=lambda i: max(abs(x) for x in hw[i]))
    print(f'== {tag} ==')
    print('tau max', max(tq), 'n_at_limit', sum(1 for x in tq if x >= 0.14 - 1e-12),
          'first_limit_t', next((t[i] for i, x in enumerate(tq) if x >= 0.14 - 1e-12), None),
          'last_limit_t', max((t[i] for i, x in enumerate(tq) if x >= 0.14 - 1e-12), default=None))
    print('Hmax', hmax, 'at t', t[hi], 'wheel', max(range(4), key=lambda k: abs(hw[hi][k])))
    print('settle<=2deg at', settle2, 'settle<=0.1deg at', settle01)
    print('hold sun max', max(err[i] for i in hold), 'hold rate max', max(rate[i] for i in hold))
    print('err at 200/300/400/600/900', [round(err[int(tt / 0.2)], 4) for tt in (200, 300, 400, 600, 900)])
    print('rate at 200/300/400/600/900', [round(rate[int(tt / 0.2)], 4) for tt in (200, 300, 400, 600, 900)])
