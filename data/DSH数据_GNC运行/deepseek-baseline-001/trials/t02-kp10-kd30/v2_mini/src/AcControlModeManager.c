#include "gnc/mode/pose_ctrl_mode_slct.h"

#include <string.h>

static int BinaryFlag(int value)
{
   return value == 0 || value == 1;
}

static int PlanValid(const gnc_pose_control_plan *plan)
{
   return plan->magnetic_mode >= GNC_POSE_MAGNETIC_CONTROL_NONE &&
      plan->magnetic_mode <= GNC_POSE_MAGNETIC_CONTROL_SPEED_DAMPING &&
      plan->wheel_mode >= GNC_POSE_WHEEL_CONTROL_NONE &&
      plan->wheel_mode <= GNC_POSE_WHEEL_CONTROL_ATTITUDE &&
      plan->thruster_mode >= GNC_POSE_THRUSTER_CONTROL_NONE &&
      plan->thruster_mode <= GNC_POSE_THRUSTER_CONTROL_PHASE_PLANE &&
      plan->primary_channel >= GNC_POSE_PRIMARY_CONTROL_NONE &&
      plan->primary_channel <= GNC_POSE_PRIMARY_CONTROL_THRUSTER;
}

static int MagneticControlAvailable(const gnc_pose_ctrl_mode_slct_input *input,
                                    gnc_pose_magnetic_control_mode mode)
{
   uint64_t required = GNC_FSW_MAGNETIC_FIELD_B_VALID;
   if (mode == GNC_POSE_MAGNETIC_CONTROL_SAFE)
      required |= GNC_FSW_RATE_VALID;
   else if (mode == GNC_POSE_MAGNETIC_CONTROL_SPEED_DAMPING)
      required |= GNC_FSW_MAGNETIC_FIELD_DERIVATIVE_B_VALID;
   return (input->valid_mask & required) == required;
}

int gnc_pose_ctrl_mode_slct_step(
   const gnc_pose_ctrl_mode_slct_input *input,
   const gnc_pose_ctrl_mode_slct_params *params,
   gnc_pose_ctrl_mode_slct_output *output)
{
   gnc_pose_ctrl_mode_slct_output candidate;
   const gnc_pose_control_plan *desired = NULL;
   int primary_inhibited = 0;
   int magnetic_startup_wait = 0;
   size_t i;

   if (input == NULL || params == NULL || output == NULL ||
       params->mode_map == NULL || params->mode_map_count == 0u ||
       !BinaryFlag(params->enable_magnetic_safe_fallback) ||
       !BinaryFlag(input->force_safe))
      return GNC_STATUS_BAD_ARGUMENT;
   for (i = 0u; i < params->mode_map_count; ++i) {
      size_t j;
      if (!PlanValid(&params->mode_map[i].desired_plan))
         return GNC_STATUS_BAD_ARGUMENT;
      for (j = 0u; j < i; ++j)
         if (params->mode_map[j].work_mode == params->mode_map[i].work_mode)
            return GNC_STATUS_BAD_ARGUMENT;
      if (params->mode_map[i].work_mode == input->work_mode && desired == NULL)
         desired = &params->mode_map[i].desired_plan;
   }

   memset(&candidate, 0, sizeof(candidate));
   if (desired == NULL) {
      candidate.inhibit_mask |= GNC_POSE_CONTROL_INHIBIT_UNMAPPED_MODE;
      primary_inhibited = 1;
   }
   else {
      candidate.desired_plan = *desired;
      candidate.selected_plan = *desired;
   }

   if (input->force_safe) {
      memset(&candidate.selected_plan, 0, sizeof(candidate.selected_plan));
      candidate.inhibit_mask |= GNC_POSE_CONTROL_INHIBIT_FORCED_SAFE;
      primary_inhibited = 1;
   }
   else {
      if (candidate.selected_plan.magnetic_mode !=
             GNC_POSE_MAGNETIC_CONTROL_NONE &&
          !MagneticControlAvailable(input,
                                    candidate.selected_plan.magnetic_mode)) {
         const gnc_pose_magnetic_control_mode desired_magnetic_mode =
            candidate.selected_plan.magnetic_mode;
         candidate.selected_plan.magnetic_mode = GNC_POSE_MAGNETIC_CONTROL_NONE;
         if (desired_magnetic_mode == GNC_POSE_MAGNETIC_CONTROL_SAFE &&
             (input->valid_mask & GNC_FSW_RATE_VALID) == 0u)
            candidate.inhibit_mask |= GNC_POSE_CONTROL_INHIBIT_RATE;
         if (desired_magnetic_mode ==
                GNC_POSE_MAGNETIC_CONTROL_SPEED_DAMPING &&
             (input->valid_mask &
              GNC_FSW_MAGNETIC_FIELD_DERIVATIVE_B_VALID) == 0u) {
            candidate.inhibit_mask |=
               GNC_POSE_CONTROL_INHIBIT_MAGNETIC_FIELD_DERIVATIVE;
            magnetic_startup_wait =
               (input->valid_mask & GNC_FSW_MAGNETIC_FIELD_B_VALID) != 0u;
         }
         if ((input->valid_mask & GNC_FSW_MAGNETIC_FIELD_B_VALID) == 0u)
            candidate.inhibit_mask |= GNC_POSE_CONTROL_INHIBIT_MAGNETIC_FIELD;
         if (candidate.desired_plan.primary_channel ==
             GNC_POSE_PRIMARY_CONTROL_MAGNETIC) primary_inhibited = 1;
      }
      if (candidate.selected_plan.wheel_mode != GNC_POSE_WHEEL_CONTROL_NONE) {
         size_t minimum = candidate.selected_plan.wheel_mode ==
            GNC_POSE_WHEEL_CONTROL_SPEED ? params->minimum_speed_wheels :
            params->minimum_attitude_wheels;
         if ((input->valid_mask & GNC_FSW_WHEEL_FEEDBACK_VALID) == 0u) {
            candidate.selected_plan.wheel_mode = GNC_POSE_WHEEL_CONTROL_NONE;
            candidate.inhibit_mask |=
               GNC_POSE_CONTROL_INHIBIT_WHEEL_FEEDBACK;
         }
         if (input->wheel_count < minimum) {
            candidate.selected_plan.wheel_mode = GNC_POSE_WHEEL_CONTROL_NONE;
            candidate.inhibit_mask |= GNC_POSE_CONTROL_INHIBIT_WHEEL_COUNT;
         }
         if (candidate.desired_plan.wheel_mode ==
             GNC_POSE_WHEEL_CONTROL_ATTITUDE) {
            if ((input->valid_mask & GNC_FSW_ATTITUDE_VALID) == 0u) {
               candidate.selected_plan.wheel_mode = GNC_POSE_WHEEL_CONTROL_NONE;
               candidate.inhibit_mask |= GNC_POSE_CONTROL_INHIBIT_ATTITUDE;
            }
            if ((input->valid_mask & GNC_FSW_RATE_VALID) == 0u) {
               candidate.selected_plan.wheel_mode = GNC_POSE_WHEEL_CONTROL_NONE;
               candidate.inhibit_mask |= GNC_POSE_CONTROL_INHIBIT_RATE;
            }
         }
         if (candidate.selected_plan.wheel_mode == GNC_POSE_WHEEL_CONTROL_NONE &&
             candidate.desired_plan.primary_channel ==
             GNC_POSE_PRIMARY_CONTROL_WHEEL) primary_inhibited = 1;
      }
      if (candidate.selected_plan.thruster_mode !=
          GNC_POSE_THRUSTER_CONTROL_NONE) {
         if ((input->valid_mask & GNC_FSW_RATE_VALID) == 0u) {
            candidate.selected_plan.thruster_mode =
               GNC_POSE_THRUSTER_CONTROL_NONE;
            candidate.inhibit_mask |= GNC_POSE_CONTROL_INHIBIT_RATE;
         }
         if (candidate.desired_plan.thruster_mode ==
                GNC_POSE_THRUSTER_CONTROL_PHASE_PLANE &&
             (input->valid_mask & GNC_FSW_ATTITUDE_VALID) == 0u) {
            candidate.selected_plan.thruster_mode =
               GNC_POSE_THRUSTER_CONTROL_NONE;
            candidate.inhibit_mask |= GNC_POSE_CONTROL_INHIBIT_ATTITUDE;
         }
         if (input->thruster_count < params->minimum_thrusters) {
            candidate.selected_plan.thruster_mode =
               GNC_POSE_THRUSTER_CONTROL_NONE;
            candidate.inhibit_mask |= GNC_POSE_CONTROL_INHIBIT_THRUSTER_COUNT;
         }
         if (candidate.selected_plan.thruster_mode ==
                GNC_POSE_THRUSTER_CONTROL_NONE &&
             candidate.desired_plan.primary_channel ==
                GNC_POSE_PRIMARY_CONTROL_THRUSTER) primary_inhibited = 1;
      }
   }

   if (primary_inhibited && !magnetic_startup_wait &&
       params->enable_magnetic_safe_fallback &&
       MagneticControlAvailable(input,GNC_POSE_MAGNETIC_CONTROL_SAFE)) {
      memset(&candidate.selected_plan, 0, sizeof(candidate.selected_plan));
      candidate.selected_plan.magnetic_mode = GNC_POSE_MAGNETIC_CONTROL_SAFE;
      candidate.selected_plan.primary_channel =
         GNC_POSE_PRIMARY_CONTROL_MAGNETIC;
      candidate.fallback_active = 1;
   }
   *output = candidate;
   return GNC_STATUS_OK;
}

int AcControlModeManagerStep(
   const gnc_pose_ctrl_mode_slct_input *input,
   const gnc_pose_ctrl_mode_slct_params *params,
   gnc_pose_ctrl_mode_slct_output *output)
{
   return gnc_pose_ctrl_mode_slct_step(input, params, output);
}
