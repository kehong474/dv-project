#ifndef AC_FSW_MANAGER_H
#define AC_FSW_MANAGER_H

#include "AcFswTelemetry.h"
#include "AcFswTypes.h"

#ifdef __cplusplus
extern "C" {
#endif

const AcFswConfig *AcFswDefaultConfig(void);

int AcFswManagerInit(const AcFswConfig *config,
                     const AcFswPlatformConfig *platform);
int AcFswManagerSetSample(const AcFswPlatformSample *sample);
int AcFswManagerStep(void);
int AcFswManagerSetRequestedMode(long requested_mode);
int AcFswManagerSetMomentumUnloadRequest(int enabled, int force);
int AcFswManagerSetPredicate(unsigned int bit, int active);
int AcFswManagerSetSignal(unsigned int index, double value, int valid);
int AcFswManagerRequestManeuver(const double axis_reference_unit[3],
                                double angle_deg);
int AcFswManagerGetStatus(AcFswStatus *status);
int AcFswManagerGetTelemetry(AcFswTelemetry *telemetry);
int AcFswManagerGetFinalCommand(AcActuatorCommand *command);

#ifdef __cplusplus
}
#endif

#endif /* AC_FSW_MANAGER_H */
