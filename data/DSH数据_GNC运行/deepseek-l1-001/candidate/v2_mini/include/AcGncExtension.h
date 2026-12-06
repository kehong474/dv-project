#ifndef AC_GNC_EXTENSION_H
#define AC_GNC_EXTENSION_H

#include "AcFswTypes.h"

#ifdef __cplusplus
extern "C" {
#endif

/*
 * Optional lightweight task adaptation points.
 *
 * These are conveniences, not the only permitted modification boundary.
 * Handwritten managers/stages may be edited or call independent task modules;
 * see docs/DEVELOPMENT.md for timing, ownership and build integration. Keep
 * generated outputs derived from their source configuration/generator.
 * Return zero on success; a nonzero return propagates through the calling
 * stage's error policy. Init runs after initial profile activation; sensor and
 * mission adapters run in their respective stages. ActuatorMap runs in Commit
 * before the final command is exposed to the bridge.
 */
int AcGncExtensionInit(AcFswContext *context);
int AcGncExtensionSensorAdapt(AcFswContext *context);
int AcGncExtensionMissionMode(AcFswContext *context);
int AcGncExtensionActuatorMap(AcFswContext *context);

#ifdef __cplusplus
}
#endif

#endif /* AC_GNC_EXTENSION_H */
