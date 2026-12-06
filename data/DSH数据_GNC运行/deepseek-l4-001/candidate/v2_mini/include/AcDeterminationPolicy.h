#ifndef AC_DETERMINATION_POLICY_H
#define AC_DETERMINATION_POLICY_H

#include "AcFswTypes.h"

#ifdef __cplusplus
extern "C" {
#endif

void AcDeterminationPolicyInit(AcDeterminationPolicyState *state);
int AcDeterminationPolicyStep(AcFswContext *context);

#ifdef __cplusplus
}
#endif

#endif /* AC_DETERMINATION_POLICY_H */
