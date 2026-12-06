#include "AcTypes.h"
#include "AcPlatformEphemeris.h"
#include "AcFswMath.h"
#include <assert.h>
#include <math.h>
#include <string.h>

static void near(double a, double b) { assert(fabs(a-b)<1.e-12); }
int main(void)
{
   struct AcType ac;
   struct AcGpsType receivers[2];
   double p[3], v[3], c[9], q2[4], result[3];
   double q[4]={0,0,0.7071067811865475244,0.7071067811865475244};
   double x[3]={1,0,0}, error;
   int i;
   memset(&ac,0,sizeof(ac)); memset(receivers,0,sizeof(receivers));
   ac.EphValid=1; ac.PosN[0]=7000000; ac.VelN[1]=7500;
   assert(AcPlatformEphemeris(&ac,p,v)); near(p[0],7000000);
   ac.Ngps=2; ac.GPS=receivers;
   assert(!AcPlatformEphemeris(&ac,p,v)); near(p[0],0);
   receivers[1].Valid=1; receivers[1].PosN[1]=-7000000; receivers[1].VelN[0]=-7500;
   assert(AcPlatformEphemeris(&ac,p,v)); near(p[1],-7000000); near(v[0],-7500);
   receivers[0].Valid=1; receivers[0].PosN[0]=NAN;
   assert(AcPlatformEphemeris(&ac,p,v)); near(p[1],-7000000);
   receivers[0].PosN[0]=6000000;
   assert(AcPlatformEphemeris(&ac,p,v)); near(p[0],6000000);
   receivers[0].VelN[0]=NAN; receivers[1].Valid=0;
   assert(!AcPlatformEphemeris(&ac,p,v));
   ac.GPS=0; assert(!AcPlatformEphemeris(&ac,p,v));
   assert(AcFswRotateNToB(q,x,result)); near(result[0],0); near(result[1],-1);
   assert(AcFswQuaternionToDcm(q,c)); assert(AcFswDcmToQuaternion(c,q2));
   assert(AcFswPrincipalQuaternionError(q,q2,&error)); near(error,0);
   for(i=0;i<4;++i) q2[i]=-q[i];
   assert(AcFswRotateNToB(q2,x,result)); near(result[1],-1);
   q2[2]=-q[2]; q2[3]=q[3];
   assert(AcFswRotateNToB(q2,x,result)); near(result[1],1);
   for(i=0;i<3;++i) {
      memset(q,0,sizeof(q)); q[i]=1;
      assert(AcFswQuaternionToDcm(q,c)); assert(AcFswDcmToQuaternion(c,q2));
      assert(AcFswPrincipalQuaternionError(q,q2,&error)); near(error,0);
   }
   return 0;
}
