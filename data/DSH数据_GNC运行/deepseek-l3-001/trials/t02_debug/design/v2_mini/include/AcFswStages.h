#ifndef AC_FSW_STAGES_H
#define AC_FSW_STAGES_H

#include "AcFswTelemetry.h"
#include "AcFswTypes.h"

#ifdef __cplusplus
extern "C" {
#endif

int AcSensorIngest(AcFswContext *context);
int AcMissionMode(AcFswContext *context);
int AcWorkMode(AcFswContext *context);
int AcDetermination(AcFswContext *context);
int AcGuidance(AcFswContext *context);
int AcControlMode(AcFswContext *context);
int AcControlCalc(AcFswContext *context);
int AcActuatorAllocate(AcFswContext *context);
int AcActuatorCommit(AcFswContext *context);
int AcTelemetryPublish(AcFswContext *context);

void AcFswContextZeroCommand(AcFswContext *context);
void AcFswContextRaiseFault(AcFswContext *context, AcFswFault fault,
                            int last_stage, int core_status, int fatal);
int AcFswWorkModeActivate(AcFswContext *context);

#ifdef __cplusplus
}
#endif

#endif /* AC_FSW_STAGES_H */
