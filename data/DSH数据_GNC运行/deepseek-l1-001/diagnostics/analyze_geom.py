import numpy as np, math
p='runs/deepseek-l1-001/trials/trial01_baseline/InOut/'
t=np.loadtxt(p+'time.42'); r=np.loadtxt(p+'PosN.42')[:,:3]; v=np.loadtxt(p+'VelN.42')[:,:3]; svn=np.loadtxt(p+'svn.42')
for i in range(0,len(t),400):
    n=np.cross(r[i],v[i]); n/=np.linalg.norm(n); s=svn[i]/np.linalg.norm(svn[i])
    print(f"t={t[i]:7.1f} sun.n={np.dot(s,n): .4f} angle={math.degrees(math.acos(abs(np.dot(s,n)))):.2f} proj_norm={np.linalg.norm(s-(s@n)*n):.4f}")
