import csv
base = r'runs/deepseek-baseline-001/trials/t02-kp10-kd30/InOut'
rows = list(csv.DictReader(open(base + '/TaskTelemetry.csv')))
rt = list(csv.DictReader(open(base + '/RuntimeTelemetry.csv')))
print('t      unload Hmax   dip(x,y,z)                           magT(x,y,z)')
for i in range(0, len(rows), 1000):
    r, g = rows[i], rt[i]
    dip = [float(g['MagneticActualDipoleB%s_A_m2' % c]) for c in 'XYZ']
    magt = [float(g['MagneticTorqueB%s_Nm' % c]) for c in 'XYZ']
    print('%7.1f %s %6.3f  (%9.2e,%9.2e,%9.2e)  (%9.2e,%9.2e,%9.2e)' % (
        float(r['Time']), r['unload_active'], float(r['wheel_momentum_max_nms']),
        dip[0], dip[1], dip[2], magt[0], magt[1], magt[2]))
