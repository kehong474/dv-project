import csv, math
import numpy as np
p='runs/deepseek-l1-001/trials/trial01_baseline/InOut/'
t=np.loadtxt(p+'time.42'); q=np.loadtxt(p+'qbn.42'); w=np.loadtxt(p+'wbn.42')
rows=list(csv.DictReader(open(p+'RuntimeTelemetry.csv')))
tr=np.array([float(r['TimeSec']) for r in rows])
qr=np.array([[float(r['ExpectedQbnX']),float(r['ExpectedQbnY']),float(r['ExpectedQbnZ']),float(r['ExpectedQbnS'])] for r in rows])
qt=np.array([[float(r['TruthQbnX']),float(r['TruthQbnY']),float(r['TruthQbnZ']),float(r['TruthQbnS'])] for r in rows])
print('max abs qref-qtruth', np.max(np.abs(qr-qt)))
def qmul(a,b):
    x,y,z,s=a; X,Y,Z,S=b
    return np.array([s*X+x*S+y*Z-z*Y, s*Y-x*Z+y*S+z*X, s*Z+x*Y-y*X+z*S, s*S-x*X-y*Y-z*Z])
def qconj(a): return np.array([-a[0],-a[1],-a[2],a[3]])
def qerr_deg(a,b):
    d=abs(np.dot(a,b)); return 2*math.degrees(math.acos(min(1,d)))
dt=tr[1]-tr[0]
for idx in [400,800,1200,1600,2000,2400,2800,3200,3600,4000,4400,4780]:
    dq=(qr[idx+1]-qr[idx-1])/(2*dt)
    om=2*qmul(qconj(qr[idx]),dq)[:3]
    print(f"t={tr[idx]:7.1f} qref_rate={np.round(np.degrees(om),4)} err_truth_ref={qerr_deg(qt[idx],qr[idx]):.5f} w={np.round(np.degrees(w[idx]),4)}")
