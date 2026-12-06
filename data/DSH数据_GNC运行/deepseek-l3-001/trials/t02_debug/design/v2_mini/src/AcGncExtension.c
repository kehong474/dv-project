#include "AcGncExtension.h"
#include "AcL3Mission.h"
#include "AcTaskExtensions.generated.h"

#include <string.h>

/* Optional adapters for small tasks. Larger task designs may introduce their
 * own modules and modify the handwritten stages/managers directly. The marked
 * regions remain useful anchors for existing tooling, not an edit restriction.
 * Coordinate new state initialization/reset and output validation with callers.
 */

int AcGncExtensionInit(AcFswContext *context)
{
   /* BEGIN AIGNC EXTENSION INIT */
   AcL3MissionInit(context);
   /* END AIGNC EXTENSION INIT */
   return 0;
}

int AcGncExtensionSensorAdapt(AcFswContext *context)
{
   (void)context;
   /* BEGIN AIGNC EXTENSION SENSOR */
   /* END AIGNC EXTENSION SENSOR */
   return 0;
}

int AcGncExtensionMissionMode(AcFswContext *context)
{
   /* BEGIN AIGNC EXTENSION MISSION */
   /* END AIGNC EXTENSION MISSION */
   /* Declared task extensions (condition producers and mode actions) are
    * generated into one dispatch, so wiring a mission never edits this file. */
   return AcTaskExtensionsMissionMode(context) == 0 ? 0 : -1;
}

int AcGncExtensionActuatorMap(AcFswContext *context)
{
   (void)context;
   /* BEGIN AIGNC EXTENSION ACTUATOR */
   /* END AIGNC EXTENSION ACTUATOR */
   return 0;
}
