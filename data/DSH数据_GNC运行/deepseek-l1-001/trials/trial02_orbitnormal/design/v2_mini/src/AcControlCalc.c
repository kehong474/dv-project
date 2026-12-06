#include "AcFswStages.h"

#include "AcFswMath.h"
#include <math.h>
#include <string.h>

/* Numeric defaults live in the generated or handwritten profile. Only runtime
 * scheduling inputs are set here; literal zero gains remain literal zero. */
static void ApplyRuntimeControlInputs(AcFswContext *context,
                                     gnc_pose_ctrl_mode_calc_params *params)
{
   params->magnetic_safe.sample_time_s = context->measurements.sample_time_s;
   params->thruster_rate_damping.enabled = context->selected_plan.thruster_mode ==
      GNC_POSE_THRUSTER_CONTROL_RATE_DAMPING;
   params->thruster_phase_plane.enabled = context->selected_plan.thruster_mode ==
      GNC_POSE_THRUSTER_CONTROL_PHASE_PLANE;
}

static int BuildControlInput(const AcFswContext *context,
                             gnc_fsw_control_input *input)
{
   double measured[4], target[4], conjugate[4], error[4], vector_norm;
   size_t axis;

   if (context == NULL || input == NULL) return 0;
   memset(input, 0, sizeof(*input));
   input->valid_mask = context->determination.valid_mask |
      (context->measurements.valid_mask & GNC_FSW_WHEEL_FEEDBACK_VALID);
   input->sample_time_s = context->measurements.sample_time_s;
   input->navigation = context->determination.navigation;
   input->guidance = context->guidance;
   memcpy(input->magnetic_field_b_t,
          context->determination.magnetic_field_b_t,
          sizeof(input->magnetic_field_b_t));
   memcpy(input->magnetic_field_derivative_b_t_s,
          context->determination.magnetic_field_derivative_b_t_s,
          sizeof(input->magnetic_field_derivative_b_t_s));
   memcpy(input->sun_vector_b_unit,
          context->determination.sun_vector_b_unit,
          sizeof(input->sun_vector_b_unit));
   input->magnetic_field_b_source =
      context->determination.magnetic_field_b_source;
   input->sun_vector_b_source = context->determination.sun_vector_b_source;
   input->angular_rate_b_source =
      context->determination.angular_rate_b_source;
   /* Phase-plane input is measured-minus-reference, whereas wheel PD forms
    * reference-minus-measured internally. Preserve all three error axes. */
   if ((context->determination.valid_mask & GNC_FSW_ATTITUDE_VALID) &&
       (context->guidance.valid_mask & GNC_FSW_ATTITUDE_VALID) &&
       AcFswNormalizeQuaternion(context->determination.navigation.q_bn_scalar_last, measured) &&
       AcFswNormalizeQuaternion(context->guidance.reference_q_bn_scalar_last, target)) {
      for (axis = 0; axis < 3; ++axis) conjugate[axis] = -measured[axis];
      conjugate[3] = measured[3];
      AcFswQuaternionMultiply(conjugate, target, error);
      if (error[3] < 0) for (axis = 0; axis < 4; ++axis) error[axis] = -error[axis];
      vector_norm = sqrt(AcFswDot3(error, error));
      for (axis = 0; axis < 3; ++axis)
         input->attitude_error_rotvec_b_rad[axis] = vector_norm > 1e-12 ?
            -error[axis] * (2.0 * atan2(vector_norm, error[3]) / vector_norm) : -2.0 * error[axis];
      input->attitude_error_rotvec_b_valid = 1;
   }
   input->wheels = context->wheel_feedback;
   input->wheel_count = context->wheel_count;
   return 1;
}

int AcControlCalc(AcFswContext *context)
{
   gnc_pose_ctrl_mode_calc_input input;
   gnc_pose_ctrl_mode_calc_params params;
   gnc_pose_ctrl_mode_calc_output output;
   AcMomentumUnloadInput unload_input;
   AcMomentumUnloadParams unload_params;
   AcMomentumUnloadOutput unload_output;
   int rc;
   size_t i;

   if (context == NULL || context->control_definition == NULL) return -1;
   if (!BuildControlInput(context, &input.control)) return -1;
   input.plan = context->selected_plan;
   if (input.plan.magnetic_mode ==
          GNC_POSE_MAGNETIC_CONTROL_SPEED_DAMPING &&
       (input.control.valid_mask &
        GNC_FSW_MAGNETIC_FIELD_DERIVATIVE_B_VALID) != 0u)
      input.control.angular_rate_b_source =
         GNC_FSW_ANGULAR_RATE_SOURCE_B_DOT;
   input.wheel_speed_reference_rpm = context->wheel_speed_reference_rpm;
   input.wheel_speed_reference_count = context->wheel_speed_reference_count;
   if (context->selected_plan.wheel_mode == GNC_POSE_WHEEL_CONTROL_SPEED &&
       input.wheel_speed_reference_count == 0u) {
      input.wheel_speed_reference_count = context->wheel_count;
   }
   input.hold_magnetic_control_command =
      (context->magnetic_state.phase == GNC_MAGNETIC_CONTROL_CONTROL ||
       context->magnetic_state.phase == GNC_MAGNETIC_CONTROL_DEMAGNETIZE) &&
      !context->magnetic_output.raw_magnetometer_read_allowed &&
      (context->measurements.valid_mask & GNC_FSW_MAGNETIC_FIELD_B_VALID) == 0u &&
      context->control_state.held_magnetic_dipole_valid;
   params = context->control_definition->calc_params;
   ApplyRuntimeControlInputs(context, &params);
   memset(&output, 0, sizeof(output));
   rc = AcControlLawManagerStep(&input, &params,
                                &context->control_state, &output);
   if (rc != 0) return -1;

   memset(&unload_input, 0, sizeof(unload_input));
   unload_input.control_tick = context->status.cycle_index;
   unload_input.enabled_by_mode =
      (context->control_definition->momentum_unload_enabled ||
       context->momentum_unload_enable_command) ? 1 : 0;
   unload_input.force_requested = context->momentum_unload_force_command;
   unload_input.magnetic_field_valid =
      (context->determination.valid_mask & GNC_FSW_MAGNETIC_FIELD_B_VALID) != 0u;
   unload_input.magnetic_protocol_settled =
      context->magnetic_state.phase != GNC_MAGNETIC_CONTROL_FAULT_SETTLE;
   if (!unload_input.magnetic_field_valid &&
       context->magnetic_state.held_magnetic_field_valid) {
      unload_input.magnetic_field_valid = 1;
   }
   memcpy(unload_input.magnetic_field_b_t,
          context->determination.magnetic_field_b_t,
          sizeof(unload_input.magnetic_field_b_t));
   if ((context->determination.valid_mask & GNC_FSW_MAGNETIC_FIELD_B_VALID) == 0u &&
       context->magnetic_state.held_magnetic_field_valid)
      memcpy(unload_input.magnetic_field_b_t,
             context->magnetic_state.held_magnetic_field_b_t,
             sizeof(unload_input.magnetic_field_b_t));
   unload_input.wheel_count = context->wheel_count;
   unload_input.wheels = context->wheel_feedback;
   unload_input.center_speed_rpm = context->wheel_speed_reference_rpm;
   unload_input.center_speed_count = context->wheel_speed_reference_count;

   unload_params = context->control_definition->momentum_unload;
   unload_params.configured =
      context->control_definition->momentum_unload_enabled ||
      context->momentum_unload_enable_command ||
      context->momentum_unload_force_command;
   unload_params.control_period_s = context->measurements.sample_time_s;
   for (i = 0u; i < 3u; ++i)
      unload_params.dipole_limit_a_m2[i] =
         context->platform.maximum_dipole_b_a_m2[i];

   memset(&unload_output, 0, sizeof(unload_output));
   rc = AcMomentumUnloadManagerStep(&unload_input, &unload_params,
                                    &context->momentum_unload_state,
                                    &unload_output);
   if (rc != 0) return -1;
   context->momentum_unload_output = unload_output;
   context->status.momentum_unload_phase = unload_output.phase;
   context->status.momentum_unload_inhibit_mask = unload_output.inhibit_mask;
   context->status.momentum_unload_requested = unload_output.unload_requested;
   memcpy(context->status.momentum_unload_dipole_b_a_m2,
          unload_output.dipole_b_a_m2,
          sizeof(context->status.momentum_unload_dipole_b_a_m2));
   if (unload_output.unload_requested)
      memcpy(output.control.magnetic_dipole_b_a_m2,
             unload_output.dipole_b_a_m2,
             sizeof(output.control.magnetic_dipole_b_a_m2));

   if (!AcFswFiniteVector(output.control.body_torque_nm, 3u) ||
       !AcFswFiniteVector(output.control.magnetic_dipole_b_a_m2, 3u) ||
       !AcFswFiniteVector(output.control.body_force_n, 3u) ||
       !AcFswFiniteVector(output.control.axis_pulse_s, 3u) ||
       output.wheel_count > AC_FSW_MAX_WHEELS)
      return -1;
   context->control_output = output;
   return 0;
}
