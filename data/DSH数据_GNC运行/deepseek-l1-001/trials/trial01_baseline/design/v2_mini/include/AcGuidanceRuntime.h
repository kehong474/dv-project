#ifndef AC_GUIDANCE_RUNTIME_H
#define AC_GUIDANCE_RUNTIME_H

#include <stdint.h>
#include "gnc/guidance/vector_frame_guidance.h"

/* Per-context reference ownership. External requests remain separate from
 * internally generated references; an automatically generated vector must
 * never silently become a persistent external request. */
typedef struct AcGuidanceRuntimeState {
   uint32_t pending_entry_actions;
   double held_q_bn_scalar_last[4];
   int held_attitude_valid;
   double maneuver_target_q_bn_scalar_last[4];
   int maneuver_target_valid;
   gnc_vector_frame_guidance_input captured_vector_frame;
   int captured_vector_frame_valid;
} AcGuidanceRuntimeState;

#endif
