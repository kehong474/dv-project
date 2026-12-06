#include "AcGuidanceTaskTemplate.h"

int AcGuidanceTaskTemplateStep(AcFswContext *context)
{
   if (context == NULL) return -1;

   /* BEGIN AIGNC GUIDANCE TASK TEMPLATE */
   /*
    * Optional task implementation example; task-specific C modules may also
    * replace this function or be called directly from AcGuidance.
    *
    * Use the current mission mode, navigation solution, target definition and
    * task parameters to populate:
    *   context->guidance_request.direct_guidance
    *   context->guidance_request.direct_guidance_valid
    *
    * The default inertial-pointing mode receives a DIRECT reference from
    * HOLD_MANEUVER_TARGET. Keep that reference when no custom task is needed.
    * For tracking, update it every tick from current navigation. Mark
    * direct_guidance_valid = 0 when required task inputs disappear. AcGuidance
    * validates quaternion/rate semantics after this function returns.
    */
   /* END AIGNC GUIDANCE TASK TEMPLATE */
   return 0;
}
