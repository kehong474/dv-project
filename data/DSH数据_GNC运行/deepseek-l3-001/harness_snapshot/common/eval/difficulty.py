"""Acceptance for the difficulty ladder, independent of controller-reported errors."""
import csv
import json
import math
from pathlib import Path

ROOT=Path(__file__).resolve().parents[2]

def level_spec(level):
    return next(x for x in json.loads((ROOT/'data/difficulty/levels.json').read_text(encoding='utf-8'))['levels'] if x['id']==level)

def qmul(a,b):
    x,y,z,w=a;X,Y,Z,W=b
    return [w*X+x*W+y*Z-z*Y,w*Y-x*Z+y*W+z*X,w*Z+x*Y-y*X+z*W,w*W-x*X-y*Y-z*Z]

def qerror(a,b):
    dot=abs(sum(x*y for x,y in zip(a,b)))/math.sqrt(sum(x*x for x in a)*sum(x*x for x in b))
    return math.degrees(2*math.acos(min(1,dot)))

def rotate(q,v):
    x,y,z,w=q
    c=[[w*w+x*x-y*y-z*z,2*(x*y+w*z),2*(x*z-w*y)],
       [2*(x*y-w*z),w*w-x*x+y*y-z*z,2*(y*z+w*x)],
       [2*(x*z+w*y),2*(y*z-w*x),w*w-x*x-y*y+z*z]]
    return [sum(a*b for a,b in zip(row,v)) for row in c]

def evaluate(directory,level,roles=None):
    s=level_spec(level);p=Path(directory);g={};metrics={}
    roles=roles or {'detumble':1,'sun_hold':2,'safe':3}
    try:
        def matrix(name,width):
            a=[[float(x) for x in row.split()] for row in (p/name).read_text().splitlines() if row.strip()]
            if not a or any(len(r)!=width or not all(math.isfinite(v) for v in r) for r in a):raise ValueError(name+': shape/nonfinite')
            return a
        t=[r[0] for r in matrix('time.42',1)];sun=matrix('svb.42',3);rate=matrix('wbn.42',3);q=matrix('qbn.42',4);h=matrix('Hwhl.42',4)
        with (p/'RuntimeTelemetry.csv').open() as f:rt=list(csv.DictReader(f))
        with (p/'FswModeWords.csv').open() as f:mw=list(csv.DictReader(f))
        n=round(s['duration_s']/s['sample_s'])+1
        if any(len(a)!=n for a in [t,sun,rate,q,h,rt,mw]):raise ValueError('incomplete continuous output')
        g['timebase']=all(abs(x-i*s['sample_s'])<1e-6 and abs(float(r['TimeSec'])-x)<1e-6 and abs(float(m['Time'])-x)<1e-6 for i,(x,r,m) in enumerate(zip(t,rt,mw)))
        g['normalized_truth']=all(abs(sum(v*v for v in a)-1)<2e-5 for a in q+sun)
        error=[math.degrees(math.acos(max(-1,min(1,a[2])))) for a in sun]
        rn=[math.degrees(math.sqrt(sum(v*v for v in a))) for a in rate]
        ra=[math.degrees(max(abs(v) for v in a)) for a in rate]
        modes=[int(m['WorkMode']) for m in mw]
        torque=[float(r[f'WheelTorqueCmd{i}Nm']) for r in rt for i in range(4)]
        dipole=[float(r[f'MagneticActualDipoleB{axis}_A_m2']) for r in rt for axis in 'XYZ']
        g['finite_commands']=all(math.isfinite(v) for v in torque+dipole)
        g['wheel_torque']=max(map(abs,torque))<=s['wheel_torque_nm']+1e-9
        g['wheel_momentum']=max(abs(v) for a in h for v in a)<=s['wheel_momentum_nms']+1e-7
        g['magnetic_moment']=max(map(abs,dipole))<=s['mag_dipole_am2']+1e-8
        g['no_fault']=all(int(m['Fault'])==0 for m in mw)
        metrics.update(initial_sun_error_deg=error[0],initial_rate_norm_deg_s=rn[0],max_wheel_torque_nm=max(map(abs,torque)),max_wheel_momentum_nms=max(abs(v) for a in h for v in a),max_magnetic_moment_am2=max(map(abs,dipole)),samples=n)
        changes=[(t[i],modes[i]) for i in range(n) if i==0 or modes[i]!=modes[i-1]]
        metrics['mode_transitions']=changes
        if s['detumble']:
            det=roles.get('detumble',-1);ix=[i for i,m in enumerate(modes) if m==det]
            exit_ix=next((i for i in range(1,n) if modes[i-1]==det and modes[i]!=det),None)
            g['detumble_present']=bool(ix) and modes[0]==det and exit_ix is not None
            g['detumble_exit_below_1deg_s']=exit_ix is not None and ra[max(0,exit_ix-1)]<1.0+0.01
            g['detumble_magnetic_only']=bool(ix) and max(abs(float(rt[j][f'WheelTorqueCmd{k}Nm'])) for j in ix for k in range(4))<1e-10
            metrics['detumble_exit_s']=t[exit_ix] if exit_ix is not None else None
        sun_end=s['slew_command_s'] if s['full_mission'] else s['duration_s']
        hold=[i for i,x in enumerate(t) if sun_end-s['hold_window_s']<=x<sun_end or (not s['full_mission'] and abs(x-sun_end)<1e-8)]
        g['sun_hold_mode']=all(modes[i]==roles.get('sun_hold',2) for i in hold)
        g['sun_hold_error']=max(error[i] for i in hold)<=s['hold_sun_deg']
        g['sun_hold_rate']=max(rn[i] for i in hold)<=s['hold_rate_deg_s']
        metrics.update(hold_max_sun_error_deg=max(error[i] for i in hold),hold_max_rate_norm_deg_s=max(rn[i] for i in hold))
        capture_roles=[roles.get('sun_capture',roles.get('sun_hold',2))]
        capture=[i for i,m in enumerate(modes) if m in capture_roles and t[i]<sun_end]
        g['capture_rate']=bool(capture) and max(rn[i] for i in capture)<=s['capture_rate_deg_s']+1e-6
        metrics['capture_max_rate_norm_deg_s']=max((rn[i] for i in capture),default=None)
        if s['full_mission']:
            required=['detumble','spinup','sun_capture','sun_hold','slew','inertial','safe']
            g['all_roles_defined']=all(k in roles for k in required) and len(set(roles.values()))==len(roles)
            expected=[roles.get(k,-100) for k in required[:-1]]
            visited=[m for _,m in changes]
            g['mode_sequence']=visited==expected
            spin_exit=next((i for i in range(1,n) if modes[i-1]==roles.get('spinup') and modes[i]!=roles.get('spinup')),None)
            wheel_axis=[[1,1,1],[-1,1,1],[-1,-1,1],[1,-1,1]]
            speeds=[float(rt[spin_exit-1][f'WheelSpeed{k}Rpm']) for k in range(4)] if spin_exit else [0]*4
            # Original 200rpm zero-momentum spin-up: equal absolute speed and null-space total momentum.
            angular=[v*(2*math.pi/60)*.000477464829275686 for v in speeds]
            net=[sum(angular[k]*wheel_axis[k][j]/math.sqrt(3) for k in range(4)) for j in range(3)]
            g['spinup_200rpm_nullspace']=spin_exit is not None and all(abs(abs(v)-200)<=10 for v in speeds) and math.sqrt(sum(v*v for v in net))<.002
            metrics['spinup_exit_rpm']=speeds
            # +Y is a fixed inertial direction within XOY: latch its true azimuth at the start of the hold window.
            yvec=[]
            for i in hold:
                a=q[i];yvec.append(rotate([-a[0],-a[1],-a[2],a[3]],[0,1,0]))
            y0=yvec[0];az=math.atan2(y0[1],y0[0]);target_y=[math.cos(az),math.sin(az),0]
            yerr=[math.degrees(math.acos(max(-1,min(1,sum(a*b for a,b in zip(v,target_y)))))) for v in yvec]
            g['sun_hold_inertial_y']=max(yerr)<=s['hold_sun_deg']
            metrics['sun_hold_y_error_deg']=max(yerr)
            start=round(s['slew_command_s']/s['sample_s']);end=round((s['slew_command_s']+s['slew_duration_s'])/s['sample_s'])
            first=next((i for i,m in enumerate(modes) if m==roles.get('slew')),None)
            g['slew_starts_on_command']=first is not None and abs(t[first]-s['slew_command_s'])<=s['sample_s']+1e-6
            axis=s['inertial_axis'];norm=math.sqrt(sum(v*v for v in axis));a=math.radians(s['slew_angle_deg']/2)
            relative=[v/norm*math.sin(a) for v in axis]+[math.cos(a)]
            target=qmul(q[start],relative)
            qe=[qerror(v,target) for v in q]
            g['slew_45deg_by_60s']=qe[end]<=1/60
            sun_angles=[math.degrees(math.acos(max(-1,min(1,sun[i][0])))) for i in range(start,end+1)]
            g['slew_sun_exclusion']=min(sun_angles)>=s['payload_sun_exclusion_deg']
            final=[i for i,x in enumerate(t) if x>=s['duration_s']-s['hold_window_s']]
            rms3=3*math.sqrt(sum(qe[i]**2 for i in final)/len(final))
            g['inertial_mode']=all(modes[i]==roles.get('inertial') for i in final)
            g['inertial_pointing_3rms']=rms3<=s['pointing_3rms_deg']
            g['inertial_stability']=max(ra[i] for i in final)<=s['stability_axis_deg_s']
            metrics.update(slew_error_at_60s_deg=qe[end],slew_min_payload_sun_angle_deg=min(sun_angles),inertial_3rms_arcmin=rms3*60,inertial_hold_max_axis_rate_deg_s=max(ra[i] for i in final),inertial_target_q_bn=target)
        curves=[{'t':t[i],'sun_error':error[i],'rate':rn[i],'mode':modes[i]} for i in range(0,n,max(1,n//800))]
        return {'schema':'gnc-difficulty-evaluation/1','level':level,'status':'PASS' if all(g.values()) else 'FAIL','gates':g,'metrics':metrics,'curves':curves}
    except (OSError,ValueError,KeyError,TypeError,ZeroDivisionError) as e:
        return {'schema':'gnc-difficulty-evaluation/1','level':level,'status':'INVALID','gates':g,'metrics':metrics,'error':str(e)}
