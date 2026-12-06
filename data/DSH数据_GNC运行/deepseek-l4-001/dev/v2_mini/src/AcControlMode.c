#include "AcFswStages.h"

#include "AcModeTables.h"

#include <string.h>

static AcControlPlan FromGncPlan(const gnc_pose_control_plan *plan)
{
   AcControlPlan result;

   result.magnetic_mode = plan->magnetic_mode;
   result.wheel_mode = plan->wheel_mode;
   result.thruster_mode = plan->thruster_mode;
   result.primary_channel = plan->primary_channel;
   return result;
}

static int AcControlModeTaskExtension(AcFswContext *context)
{
   (void)context;
   /* BEGIN AIGNC CORELIB TASK EXTENSION: control-channel arbitration
    *
    * Corelib provides leaf control laws, not task-level channel arbitration,
    * degraded-mode policy, or mission-specific fallback logic. Add that logic
    * here after the built-in control-mode selector has populated
    * context->desired_plan and context->selected_plan. Return nonzero to abort
    * this stage.
    */
   /* END AIGNC CORELIB TASK EXTENSION: control-channel arbitration */
   return 0;
}

int AcControlMode(AcFswContext *context)
{
   gnc_pose_ctrl_mode_map_entry map_entry;
   gnc_pose_ctrl_mode_slct_params params;
   gnc_pose_ctrl_mode_slct_input input;
   gnc_pose_ctrl_mode_slct_output output;
   const AcControlPlanDefinition *definition;
   gnc_magnetic_control_base_params magnetic_params;
   int hold_magnetic;
   int rc;

   if (context == NULL || context->control_definition == NULL) return -1;
   definition = context->control_definition;

   memset(&map_entry, 0, sizeof(map_entry));
   map_entry.work_mode = context->status.work_mode_id;
   map_entry.desired_plan.magnetic_mode =
      definition->plan.magnetic_mode;
   map_entry.desired_plan.wheel_mode = definition->plan.wheel_mode;
   map_entry.desired_plan.thruster_mode = definition->plan.thruster_mode;
   map_entry.desired_plan.primary_channel = definition->plan.primary_channel;

   memset(&magnetic_params, 0, sizeof(magnetic_params));
   magnetic_params.control_period_s = context->measurements.sample_time_s;
   memcpy(magnetic_params.maximum_dipole_b_a_m2,
          context->platform.maximum_dipole_b_a_m2,
          sizeof(magnetic_params.maximum_dipole_b_a_m2));
   hold_magnetic = !context->force_safe &&
      context->selected_plan.magnetic_mode == definition->plan.magnetic_mode &&
      definition->plan.magnetic_mode != GNC_POSE_MAGNETIC_CONTROL_NONE &&
      context->control_state.held_magnetic_dipole_valid &&
      context->magnetic_state.held_magnetic_field_valid &&
      (context->magnetic_state.phase == GNC_MAGNETIC_CONTROL_CONTROL ||
       context->magnetic_state.phase == GNC_MAGNETIC_CONTROL_DEMAGNETIZE) &&
      !AcMagneticCycleManagerMagnetometerAllowed(&context->magnetic_state,
         &magnetic_params, context->status.cycle_index);
   /* A cycle already owns its dipole and field. Continue its channel without
    * pretending a gated magnetometer sample is a valid current observation. */
   if (hold_magnetic)
      map_entry.desired_plan.magnetic_mode = GNC_POSE_MAGNETIC_CONTROL_NONE;

   memset(&params, 0, sizeof(params));
   params.mode_map = &map_entry;
   params.mode_map_count = 1u;
   params.minimum_speed_wheels =
      definition->minimum_speed_wheels > 0u ?
         definition->minimum_speed_wheels : 1u;
   params.minimum_attitude_wheels =
      definition->minimum_attitude_wheels > 0u ?
         definition->minimum_attitude_wheels : 1u;
   params.minimum_thrusters =
      definition->minimum_thrusters > 0u ?
         definition->minimum_thrusters : 1u;
   params.enable_magnetic_safe_fallback =
      definition->enable_magnetic_safe_fallback ? 1 : 0;

   memset(&input, 0, sizeof(input));
   input.work_mode = context->status.work_mode_id;
   input.valid_mask = context->determination.valid_mask |
      (context->measurements.valid_mask & GNC_FSW_WHEEL_FEEDBACK_VALID);
   /* This manager has one attitude bit: publish it only when both the estimate
    * and reference are available. A valid reference never validates an estimate.
    * Rate validity remains estimator-owned for magnetic/rate-only fallback. */
   if ((context->guidance.valid_mask &
        (GNC_FSW_ATTITUDE_VALID | GNC_FSW_RATE_VALID)) !=
       (GNC_FSW_ATTITUDE_VALID | GNC_FSW_RATE_VALID) ||
       (context->determination.navigation.valid_mask & GNC_FSW_ATTITUDE_VALID) == 0u)
      input.valid_mask &= ~GNC_FSW_ATTITUDE_VALID;
   if ((context->determination.navigation.valid_mask & GNC_FSW_RATE_VALID) == 0u)
      input.valid_mask &= ~GNC_FSW_RATE_VALID;
   input.wheel_count = context->wheel_count;
   input.thruster_count = context->platform.thruster_count;
   input.force_safe = context->force_safe;

   memset(&output, 0, sizeof(output));
   rc = AcControlModeManagerStep(&input, &params, &output);
   if (rc != 0) return -1;
   if (hold_magnetic) {
      output.desired_plan.magnetic_mode = definition->plan.magnetic_mode;
      output.selected_plan.magnetic_mode = definition->plan.magnetic_mode;
      if (definition->plan.primary_channel == GNC_POSE_PRIMARY_CONTROL_MAGNETIC)
         output.selected_plan.primary_channel = GNC_POSE_PRIMARY_CONTROL_MAGNETIC;
   }
   context->desired_plan = output.desired_plan;
   context->selected_plan = output.selected_plan;
   context->status.control_inhibit_mask = output.inhibit_mask;
   context->status.control_fallback_active = output.fallback_active;
   if (AcControlModeTaskExtension(context) != 0) return -1;
   {
      const AcControlPlan ac_plan = FromGncPlan(&context->selected_plan);
      context->status.control_word = AcModePackControlWord(&ac_plan);
   }
   return 0;
}
