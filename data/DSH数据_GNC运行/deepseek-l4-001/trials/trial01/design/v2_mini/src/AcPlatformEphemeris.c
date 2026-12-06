#include "AcPlatformEphemeris.h"
#include "AcTypes.h"
#include "AcFswMath.h"
#include <string.h>

static int Usable(const double p[3], const double v[3])
{
   return AcFswFiniteVector(p, 3u) && AcFswFiniteVector(v, 3u) &&
          AcFswDot3(p, p) > 0.0;
}

int AcPlatformEphemeris(const struct AcType *ac, double p[3], double v[3])
{
   long i;
   const double *source_p = NULL, *source_v = NULL;
   memset(p, 0, 3u * sizeof(double));
   memset(v, 0, 3u * sizeof(double));
   if (ac == NULL) return 0;
   if (ac->Ngps > 0) {
      if (ac->GPS == NULL) return 0;
      for (i = 0; i < ac->Ngps; ++i) {
         if (ac->GPS[i].Valid && Usable(ac->GPS[i].PosN, ac->GPS[i].VelN)) {
            source_p = ac->GPS[i].PosN;
            source_v = ac->GPS[i].VelN;
            break;
         }
      }
   }
   else if (ac->Ngps == 0 && ac->EphValid && Usable(ac->PosN, ac->VelN)) {
      /* 42 explicitly supplies the ephemeris model when no GPS is configured. */
      source_p = ac->PosN;
      source_v = ac->VelN;
   }
   if (source_p == NULL) return 0;
   memcpy(p, source_p, 3u * sizeof(double));
   memcpy(v, source_v, 3u * sizeof(double));
   return 1;
}
