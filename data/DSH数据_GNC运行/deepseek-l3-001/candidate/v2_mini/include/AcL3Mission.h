#ifndef AC_L3_MISSION_H
#define AC_L3_MISSION_H

#include "AcFswTypes.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Task-owned mission layer for the L3 nominal chain:
 * magnetic detumble, wheel spin-up, sun capture/hold, commanded 45 deg slew,
 * precise inertial hold, and an independent magnetic safe mode.
 *
 * The module only consumes template navigation/measurement data and publishes
 * mode-condition bits plus guidance requests. It never reads truth files. */
void AcL3MissionInit(AcFswContext *context);
int AcL3MissionMissionMode(AcFswContext *context);
int AcL3MissionWorkMode(AcFswContext *context);

#ifdef __cplusplus
}
#endif

#endif /* AC_L3_MISSION_H */
