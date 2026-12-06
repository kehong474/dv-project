import csv, math, sys
from pathlib import Path

trial = Path(sys.argv[1])

def mat(name, w):
    return [[float(x) for x in row.split()] for row in (trial/'InOut'/name).read_text().splitlines() if row.strip()]

t = [r[0] for r in mat('time.42',1)]
sun = mat('svb.42',3)
w = mat('wbn.42',3)
q = mat('qbn.42',4)
h = mat('Hwhl.42',4)
with (trial/'InOut'/'RuntimeTelemetry.csv').open() as f:
    rt = list(csv.DictReader(f))

def rate(r):
    return math.degrees(math.sqrt(sum(v*v for v in r)))
def axisrate(r):
    return math.degrees(max(abs(v) for v in r))
def sunerr(a):
    return math.degrees(math.acos(max(-1,min(1,a[2]))))

# global max rate in hold
hold=[i for i,x in enumerate(t) if 1080<=x<1200]
mx=max(hold, key=lambda i: rate(w[i]))
print('hold max rate at t=',t[mx],'rate=',rate(w[mx]),'axis=',[math.degrees(v) for v in w[mx]],'sunerr=',sunerr(sun[mx]))
print('hold rate percentiles:', sorted(rate(w[i]) for i in hold)[::48])
# print rows around max
for i in range(max(0,mx-16), min(len(t),mx+17)):
    print(f"t={t[i]:8.2f} rate={rate(w[i]):.5f} axis={axisrate(w[i]):.5f} sun={sunerr(sun[i]):.5f} w={[round(math.degrees(v),5) for v in w[i]]} H={[round(v,5) for v in h[i]]}")
print('--- telemetry around max')
for r in rt:
    tt=float(r['TimeSec'])
    if t[mx]-4 <= tt <= t[mx]+4:
        print(tt, 'rate_est', r['BodyRateMaxDegS'], 'sun', r['SunErrorDeg'], 'att', r['AttitudeValid'], 'sunv', r['SunVectorValid'], 'wtorque', [r[f'WheelTorqueCmd{k}Nm'] for k in range(4)], 'wrpm',[r[f'WheelSpeed{k}Rpm'] for k in range(4)])
# find top 10 spikes
tops=sorted(hold,key=lambda i:rate(w[i]),reverse=True)[:12]
print('--- top spikes')
for i in sorted(tops):
    print(f"t={t[i]:.2f} rate={rate(w[i]):.5f} sunerr={sunerr(sun[i]):.5f} axis={axisrate(w[i]):.5f}")
# rate around whole mission max
print('--- whole mission rate profile every 50 samples, plus sun error')
for i in range(0,len(t),50):
    print(f"t={t[i]:7.2f} rate={rate(w[i]):.4f} sun={sunerr(sun[i]):.4f}")
