#include "gnc/mode/pose_ctrl_mode_calc.h"
#include "AcExecutionTrace.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

static int Finite3(const double value[3])
{
   return isfinite(value[0]) && isfinite(value[1]) && isfinite(value[2]);
}

static int ConvertWheelFeedback(
   const gnc_fsw_wheel_feedback *source,
   gnc_wheel_feedback *destination,
   size_t wheel_count)
{
   size_t i;

   if (source == NULL || destination == NULL ||
       wheel_count > GNC_AC_WHEEL_SPEED_MAX_WHEELS)
      return 0;
   memset(destination, 0, wheel_count * sizeof(*destination));
   for (i = 0u; i < wheel_count; ++i) {
      memcpy(destination[i].axis_b_unit, source[i].axis_b_unit,
             sizeof(destination[i].axis_b_unit));
      destination[i].momentum_nms = source[i].momentum_nms;
      destination[i].speed_rad_s = source[i].speed_rad_s;
      destination[i].speed_rpm = source[i].speed_rpm;
      destination[i].speed_quantized_rpm = source[i].speed_quantized_rpm;
      destination[i].inertia_kg_m2 = source[i].inertia_kg_m2;
      destination[i].torque_limit_nm = source[i].torque_limit_nm;
      destination[i].momentum_limit_nms = source[i].momentum_limit_nms;
   }
   return 1;
}

static void BuildMagSafeInput(const gnc_fsw_control_input *control,
                              gnc_ac_mag_safe_input *input)
{
   memset(input, 0, sizeof(*input));
   memcpy(input->magnetic_field_b_t, control->magnetic_field_b_t,
          sizeof(input->magnetic_field_b_t));
   memcpy(input->magnetic_field_derivative_b_t_s,
          control->magnetic_field_derivative_b_t_s,
          sizeof(input->magnetic_field_derivative_b_t_s));
   memcpy(input->sun_vector_b_unit, control->sun_vector_b_unit,
          sizeof(input->sun_vector_b_unit));
   memcpy(input->omega_bn_b_rad_s, control->navigation.omega_bn_b_rad_s,
          sizeof(input->omega_bn_b_rad_s));
   input->magnetic_field_valid =
      (control->valid_mask & GNC_FSW_MAGNETIC_FIELD_B_VALID) != 0u;
   input->sun_vector_valid =
      (control->valid_mask & GNC_FSW_SUN_VECTOR_B_VALID) != 0u;
   input->rate_valid = (control->valid_mask & GNC_FSW_RATE_VALID) != 0u;
   input->use_external_bdot =
      control->angular_rate_b_source == GNC_FSW_ANGULAR_RATE_SOURCE_B_DOT;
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

static int AcControlLawTaskExtension(
   const gnc_pose_ctrl_mode_calc_input *input,
   const gnc_pose_ctrl_mode_calc_params *params,
   gnc_pose_ctrl_mode_calc_state *state,
   gnc_pose_ctrl_mode_calc_output *output)
{
   (void)input;
   (void)params;
   (void)state;
   (void)output;
   /* BEGIN AIGNC CORELIB TASK EXTENSION: custom control laws
    *
    * Corelib contains only the migrated leaf control laws. Add task-specific
    * control laws, gain scheduling, mode blending, or actuator-independent
    * command shaping here after the built-in control law has populated
    * output->control and before common finite-value validation. Return
    * GNC_STATUS_OK on success.
    */
   /* END AIGNC CORELIB TASK EXTENSION: custom control laws */
   return GNC_STATUS_OK;
}

void gnc_pose_ctrl_mode_calc_init(gnc_pose_ctrl_mode_calc_state *state)
{
   if (state == NULL) return;
   memset(state, 0, sizeof(*state));
   gnc_ac_mag_safe_init(&state->magnetic_safe);
   gnc_ac_wheel_speed_init(&state->wheel_speed);
   gnc_ac_wheel_pd_init(&state->wheel_attitude);
   gnc_thruster_rate_damping_init(&state->thruster_rate_damping);
   gnc_ac_thruster_phaseplane6_init(&state->thruster_phase_plane);
}

int gnc_pose_ctrl_mode_calc_step(
   const gnc_pose_ctrl_mode_calc_input *input,
   const gnc_pose_ctrl_mode_calc_params *params,
   gnc_pose_ctrl_mode_calc_state *state,
   gnc_pose_ctrl_mode_calc_output *output)
{
   gnc_pose_ctrl_mode_calc_state next;
   gnc_pose_ctrl_mode_calc_output candidate;
   gnc_ac_wheel_pd_params pd;
   int rc;

   if (input == NULL || params == NULL || state == NULL || output == NULL ||
       !PlanValid(&input->plan) ||
       (input->hold_magnetic_control_command != 0 &&
        input->hold_magnetic_control_command != 1))
      return GNC_STATUS_BAD_ARGUMENT;
   next = *state;
   memset(&candidate, 0, sizeof(candidate));

   if (input->plan.wheel_mode == GNC_POSE_WHEEL_CONTROL_SPEED) {
      gnc_wheel_feedback wheels[GNC_AC_WHEEL_SPEED_MAX_WHEELS];
      gnc_ac_wheel_speed_input speed_input;
      gnc_ac_wheel_speed_output speed_output;
      static int debug_speed_calls = 0;
      if (!ConvertWheelFeedback(input->control.wheels, wheels,
                                input->control.wheel_count))
         return GNC_STATUS_BAD_ARGUMENT;
      memset(&speed_input, 0, sizeof(speed_input));
      speed_input.sample_time_s = input->control.sample_time_s;
      speed_input.wheels = wheels;
      speed_input.wheel_count = input->control.wheel_count;
      speed_input.reference_rpm = input->wheel_speed_reference_rpm;
      speed_input.reference_count = input->wheel_speed_reference_count;
      AcTraceCall("AC_Wheel_Speed", "corelib", "gnc_ac_wheel_speed_step", 7);
      rc = gnc_ac_wheel_speed_step(
         &speed_input, &params->wheel_speed,
         &next.wheel_speed, &speed_output);
      if (rc != GNC_STATUS_OK) return rc;
      if (debug_speed_calls < 4) {
         fprintf(stderr, "DBG speed wc=%zu rc=%zu kp=%g err0=%g tq0=%g\n",
                 speed_input.wheel_count, speed_output.wheel_count,
                 params->wheel_speed.kp_nm_per_rpm,
                 speed_output.speed_error_rpm[0],
                 speed_output.wheel_torque_nm[0]);
         ++debug_speed_calls;
      }
      candidate.wheel_count = speed_output.wheel_count;
      memcpy(candidate.wheel_rotor_torque_nm, speed_output.wheel_torque_nm,
             sizeof(candidate.wheel_rotor_torque_nm));
   }
   else if (input->plan.wheel_mode == GNC_POSE_WHEEL_CONTROL_ATTITUDE) {
      gnc_ac_wheel_pd_input pd_input;
      gnc_ac_wheel_pd_output pd_output;
      memset(&pd_input, 0, sizeof(pd_input));
      pd = params->wheel_attitude;
      memcpy(pd.reference_q_bn,
             input->control.guidance.reference_q_bn_scalar_last,
             sizeof(pd.reference_q_bn));
      memcpy(pd.reference_rate_b_rad_s,
             input->control.guidance.reference_rate_b_rad_s,
             sizeof(pd.reference_rate_b_rad_s));
      memcpy(pd_input.measured_q_bn_scalar_last,
             input->control.navigation.q_bn_scalar_last,
             sizeof(pd_input.measured_q_bn_scalar_last));
      memcpy(pd_input.omega_bn_b_rad_s,
             input->control.navigation.omega_bn_b_rad_s,
             sizeof(pd_input.omega_bn_b_rad_s));
      pd_input.sample_time_s = input->control.sample_time_s;
      AcTraceCall("AC_Wheel_PD", "corelib", "gnc_ac_wheel_pd_step", 7);
      rc = gnc_ac_wheel_pd_step(&pd_input, &pd,
         &next.wheel_attitude, &pd_output);
      if (rc != GNC_STATUS_OK) return rc;
      memcpy(candidate.control.body_torque_nm, pd_output.control_torque_b_nm,
             sizeof(candidate.control.body_torque_nm));
      candidate.wheel_count = input->control.wheel_count;
   }
   else if (input->plan.wheel_mode != GNC_POSE_WHEEL_CONTROL_NONE) {
      return GNC_STATUS_BAD_ARGUMENT;
   }

   if (input->plan.magnetic_mode == GNC_POSE_MAGNETIC_CONTROL_SAFE) {
      gnc_ac_mag_safe_output safe_output;
      if (input->hold_magnetic_control_command &&
          next.held_magnetic_dipole_valid) {
         memcpy(candidate.control.magnetic_dipole_b_a_m2,
                next.held_magnetic_dipole_b_a_m2,
                sizeof(candidate.control.magnetic_dipole_b_a_m2));
      }
      else {
         gnc_ac_mag_safe_input safe_input;
         BuildMagSafeInput(&input->control, &safe_input);
         AcTraceCall("AC_Mag_Safe", "corelib", "gnc_ac_mag_safe_step", 7);
         rc = gnc_ac_mag_safe_step(&safe_input, &params->magnetic_safe,
            &next.magnetic_safe, &safe_output);
         if (rc != GNC_STATUS_OK) return rc;
         memcpy(candidate.control.magnetic_dipole_b_a_m2,
                safe_output.magnetic_moment_a_m2,
                sizeof(candidate.control.magnetic_dipole_b_a_m2));
      }
   }
   else if (input->plan.magnetic_mode ==
            GNC_POSE_MAGNETIC_CONTROL_SPEED_DAMPING) {
      gnc_ac_mag_speeddamp_output damping_output;
      if (input->hold_magnetic_control_command &&
          next.held_magnetic_dipole_valid) {
         memcpy(candidate.control.magnetic_dipole_b_a_m2,
                next.held_magnetic_dipole_b_a_m2,
                sizeof(candidate.control.magnetic_dipole_b_a_m2));
      }
      else {
         gnc_ac_mag_speeddamp_input damping_input;
         memset(&damping_input, 0, sizeof(damping_input));
         memcpy(damping_input.magnetic_field_derivative_b_t_s,
                input->control.magnetic_field_derivative_b_t_s,
                sizeof(damping_input.magnetic_field_derivative_b_t_s));
         AcTraceCall("AC_Mag_SpeedDamp", "corelib", "gnc_ac_mag_speeddamp_step", 7);
         rc = gnc_ac_mag_speeddamp_step(
            &damping_input, &params->magnetic_speed_damping,
            &damping_output);
         if (rc != GNC_STATUS_OK) return rc;
         memcpy(candidate.control.magnetic_dipole_b_a_m2,
                damping_output.magnetic_moment_cmd_b_a_m2,
                sizeof(candidate.control.magnetic_dipole_b_a_m2));
      }
   }
   else if (input->plan.magnetic_mode != GNC_POSE_MAGNETIC_CONTROL_NONE) {
      return GNC_STATUS_BAD_ARGUMENT;
   }
   if (input->plan.magnetic_mode != GNC_POSE_MAGNETIC_CONTROL_NONE &&
       !input->hold_magnetic_control_command) {
      memcpy(next.held_magnetic_dipole_b_a_m2,
             candidate.control.magnetic_dipole_b_a_m2,
             sizeof(next.held_magnetic_dipole_b_a_m2));
      next.held_magnetic_dipole_valid = 1;
   }

   if (input->plan.thruster_mode ==
       GNC_POSE_THRUSTER_CONTROL_RATE_DAMPING) {
      gnc_thruster_rate_damping_input damping_input;
      gnc_thruster_rate_damping_output damping_output;
      memset(&damping_input, 0, sizeof(damping_input));
      memcpy(damping_input.omega_bn_b_rad_s,
             input->control.navigation.omega_bn_b_rad_s,
             sizeof(damping_input.omega_bn_b_rad_s));
      damping_input.sample_time_s = input->control.sample_time_s;
      AcTraceCall("ThrusterRateDamping", "corelib", "gnc_thruster_rate_damping_step", 7);
      rc = gnc_thruster_rate_damping_step(&damping_input,
         &params->thruster_rate_damping, &next.thruster_rate_damping,
         &damping_output);
      if (rc != GNC_STATUS_OK) return rc;
      memcpy(candidate.control.axis_pulse_s,
             damping_output.signed_axis_pulse_s,
             sizeof(candidate.control.axis_pulse_s));
   }
   else if (input->plan.thruster_mode ==
            GNC_POSE_THRUSTER_CONTROL_PHASE_PLANE) {
      gnc_ac_thruster_phaseplane6_input phase_input;
      gnc_ac_thruster_phaseplane6_output phase_output;
      memset(&phase_input, 0, sizeof(phase_input));
      memcpy(phase_input.omega_bn_b_rad_s,
             input->control.navigation.omega_bn_b_rad_s,
             sizeof(phase_input.omega_bn_b_rad_s));
      memcpy(phase_input.attitude_error_rotvec_b_rad,
             input->control.attitude_error_rotvec_b_rad,
             sizeof(phase_input.attitude_error_rotvec_b_rad));
      AcTraceCall("AC_Thruster_PhasePlane6", "corelib", "gnc_ac_thruster_phaseplane6_step", 7);
      rc = gnc_ac_thruster_phaseplane6_step(&phase_input,
         &params->thruster_phase_plane, &next.thruster_phase_plane,
         &phase_output);
      if (rc != GNC_STATUS_OK) return rc;
      memcpy(candidate.control.axis_pulse_s,
             phase_output.signed_axis_pulse_s,
             sizeof(candidate.control.axis_pulse_s));
   }
   else if (input->plan.thruster_mode != GNC_POSE_THRUSTER_CONTROL_NONE) {
      return GNC_STATUS_BAD_ARGUMENT;
   }

   rc = AcControlLawTaskExtension(input, params, &next, &candidate);
   if (rc != GNC_STATUS_OK) return rc;
   if (!Finite3(candidate.control.body_torque_nm) ||
       !Finite3(candidate.control.magnetic_dipole_b_a_m2) ||
       !Finite3(candidate.control.axis_pulse_s))
      return GNC_STATUS_BAD_ARGUMENT;
   candidate.control.valid_mask = input->control.valid_mask;
   *state = next;
   *output = candidate;
   return GNC_STATUS_OK;
}

void AcControlLawManagerInit(gnc_pose_ctrl_mode_calc_state *state)
{
   gnc_pose_ctrl_mode_calc_init(state);
}

int AcControlLawManagerStep(
   const gnc_pose_ctrl_mode_calc_input *input,
   const gnc_pose_ctrl_mode_calc_params *params,
   gnc_pose_ctrl_mode_calc_state *state,
   gnc_pose_ctrl_mode_calc_output *output)
{
   return gnc_pose_ctrl_mode_calc_step(input, params, state, output);
}
