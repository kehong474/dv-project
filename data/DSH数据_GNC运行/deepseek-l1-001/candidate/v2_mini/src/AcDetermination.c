#include "AcFswStages.h"

#include "AcDeterminationPolicy.h"

int AcDetermination(AcFswContext *context)
{
   if (context == NULL) return -1;
   return AcDeterminationPolicyStep(context);
}
