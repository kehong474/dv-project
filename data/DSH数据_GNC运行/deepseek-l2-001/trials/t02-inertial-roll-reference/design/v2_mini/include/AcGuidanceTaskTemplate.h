#ifndef AC_GUIDANCE_TASK_TEMPLATE_H
#define AC_GUIDANCE_TASK_TEMPLATE_H

#include "AcFswTypes.h"

#ifdef __cplusplus
extern "C" {
#endif

/*
 * Mission-specific guidance template.
 *
 * This function is called only for guidance profiles marked with
 * AC_GUIDANCE_FLAG_TASK_TEMPLATE. A task agent should populate the direct
 * guidance request or return a failure when the requested guidance is invalid.
 */
int AcGuidanceTaskTemplateStep(AcFswContext *context);

#ifdef __cplusplus
}
#endif

#endif /* AC_GUIDANCE_TASK_TEMPLATE_H */
