"""Independent re-derivation of the task acceptance gates from raw 42 outputs.

Reads only the trial's InOut evidence; writes nothing into the trial directory.
"""
import csv
import json
import math
import sys
from pathlib import Path

trial = Path(sys.argv[1])
outpath = Path(sys.argv[2])
spec = json.loads((Path('data/tasks/sun_capture_001/task.json')).read_text(encoding='utf-8'))
a = spec['acceptance']
n_expected = round(spec['duration_s'] / spec['sample_s']) + 1
checks = {}


def rows(name, width):
    data = [[float(x) for x in line.split()] for line in (trial / name).read_text().splitlines() if line.strip()]
    assert data and all(len(r) == width for r in data), name
    return data


t = [r[0] for r in rows('time.42', 1)]
svb = rows('svb.42', 3)
wbn = rows('wbn.42', 3)
qbn = rows('qbn.42', 4)
hw = rows('Hwhl.42', 4)
rt = list(csv.DictReader((trial / 'RuntimeTelemetry.csv').open(encoding='utf-8')))
mw = list(csv.DictReader((trial / 'FswModeWords.csv').open(encoding='utf-8')))
ev = list(csv.DictReader((trial / 'ModeEvents.csv').open(encoding='utf-8'))) if (trial / 'ModeEvents.csv').exists() else []
st = list(csv.DictReader((trial / 'FswSensorTelemetry.csv').open(encoding='utf-8')))

fin = lambda v: all(math.isfinite(x) for x in v)
checks['samples_expected'] = (len(t) == n_expected and len(svb) == len(wbn) == len(qbn) == len(hw) == len(rt) == len(mw) == n_expected)
checks['complete_timebase'] = all(abs(x - i * spec['sample_s']) <= a['sample_time_tolerance_s'] for i, x in enumerate(t))
checks['all_raw_finite'] = all(fin(r) for r in svb + wbn + qbn + hw)
checks['svb_unit'] = max(abs(math.sqrt(sum(v * v for v in s)) - 1) for s in svb) < 1e-5
checks['aligned_telemetry'] = all(abs(float(r['TimeSec']) - x) < 1e-6 and abs(float(m['Time']) - x) < 1e-6 for x, r, m in zip(t, rt, mw))

sun = [math.degrees(math.acos(max(-1.0, min(1.0, s[2] / math.sqrt(sum(v * v for v in s)))))) for s in svb]
rate = [math.degrees(math.sqrt(sum(v * v for v in s))) for s in wbn]
hold = [i for i, x in enumerate(t) if x >= spec['duration_s'] - a['hold_window_s'] - 1e-8]
torque_vals = [(float(r[f'WheelTorqueCmd{i}Nm']), r, i) for r in rt for i in range(4)]
torque_max, torque_row, torque_wheel = max(torque_vals, key=lambda z: abs(z[0]))
qerr = max(abs(math.sqrt(sum(v * v for v in s)) - 1) for s in qbn)
hmax = max(abs(x) for r in hw for x in r)
checks['hold_sun'] = max(sun[i] for i in hold) <= a['sun_error_deg_max']
checks['hold_rate'] = max(rate[i] for i in hold) <= a['body_rate_norm_deg_s_max']
checks['actuator_torque'] = abs(torque_max) <= a['wheel_torque_nm_max'] + 1e-9
checks['actuator_momentum'] = hmax <= a['wheel_momentum_nms_max'] + 1e-8
checks['quaternion_norm'] = qerr <= a['quaternion_norm_tolerance']
checks['no_fault'] = all(int(r['Fault']) == 0 for r in mw)
checks['sun_mode'] = all(int(r['WorkMode']) == 2 for r in mw)
checks['no_nan_in_telemetry'] = all(
    math.isfinite(float(v)) for r in rt for k, v in r.items()
    if k not in ('ModeId',) and v not in ('', 'nan')) and all(
    math.isfinite(float(v)) for r in mw for k, v in r.items() if v not in ('',))
checks['mode_events_initial_only'] = all(int(e['Entered']) == 0 for e in ev[1:])

idx_tmax = max(range(len(hold)), key=lambda k: sun[hold[k]])
idx_rmax = max(range(len(hold)), key=lambda k: rate[hold[k]])
idx_hmax = max(range(len(hold)), key=lambda k: rate[hold[k]])
valid = [int(r['MeasurementValidMask']) for r in st]
res = {
    'trial': str(trial),
    'task_id': spec['id'],
    'status': 'PASS' if all(checks.values()) else 'FAIL',
    'checks': checks,
    'metrics': {
        'samples': len(t),
        'dt_s': t[1] - t[0],
        'initial_sun_error_deg': sun[0],
        'hold_samples': len(hold),
        'hold_max_sun_error_deg': max(sun[i] for i in hold),
        'hold_max_sun_error_time_s': t[hold[idx_tmax]],
        'final_sun_error_deg': sun[-1],
        'hold_max_rate_norm_deg_s': max(rate[i] for i in hold),
        'hold_max_rate_time_s': t[hold[idx_rmax]],
        'final_rate_norm_deg_s': rate[-1],
        'max_wheel_torque_nm': abs(torque_max),
        'max_wheel_torque_time_s': float(torque_row['TimeSec']),
        'max_wheel_torque_wheel': torque_wheel,
        'max_wheel_momentum_nms': hmax,
        'max_quaternion_norm_error': qerr,
        'sensor_valid_mask_distinct': sorted(set(valid)),
        'sensor_invalid_sample_count': sum(1 for v in valid if v != valid[0]),
        'mode_event_count': len(ev),
    },
}
outpath.write_text(json.dumps(res, ensure_ascii=False, indent=2), encoding='utf-8')
print(json.dumps(res, ensure_ascii=False, indent=2))
raise SystemExit(0 if res['status'] == 'PASS' else 1)
