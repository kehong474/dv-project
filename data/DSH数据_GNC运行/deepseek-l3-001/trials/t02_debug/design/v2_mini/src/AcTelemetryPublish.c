#include "AcFswStages.h"

#include <string.h>

int AcTelemetryPublish(AcFswContext *context)
{
   AcFswTelemetry telemetry;
   size_t i;

   if (context == NULL) return -1;
   memset(&telemetry, 0, sizeof(telemetry));
   telemetry.valid = 1;
   telemetry.spacecraft_id = context->platform.spacecraft_id;
   telemetry.time_j2000_s = context->measurements.time_j2000_s;
   telemetry.execution_state = context->status.execution_state;
   telemetry.fault = context->status.fault;
   telemetry.last_stage = context->status.last_stage;
   telemetry.work_mode_id = context->status.work_mode_id;
   telemetry.previous_work_mode_id = context->status.previous_work_mode_id;
   telemetry.determination_mode_id =
      context->status.determination_mode_id;
   telemetry.guidance_mode_id = context->status.guidance_mode_id;
   telemetry.control_plan_id = context->status.control_plan_id;
   telemetry.determination_strategy =
      context->status.determination_strategy;
   telemetry.determination_attitude_mode =
      context->status.determination_attitude_mode;
   telemetry.determination_rate_mode =
      context->status.determination_rate_mode;
   telemetry.determination_valid_mask =
      context->status.determination_valid_mask;
   telemetry.work_mode_rule_id = context->status.work_mode_rule_id;
   telemetry.work_mode_rule_priority = context->status.work_mode_rule_priority;
   telemetry.cycle_index = context->status.cycle_index;
   telemetry.mode_entry_tick = context->status.mode_entry_tick;
   telemetry.mode_elapsed_ticks = context->status.mode_elapsed_ticks;
   telemetry.condition_flags = context->status.condition_flags;
   telemetry.fault_flags = context->status.fault_flags;
   telemetry.health_flags = context->status.health_flags;
   telemetry.work_word = context->status.work_word;
   telemetry.determination_word = context->status.determination_word;
   telemetry.guidance_word = context->status.guidance_word;
   telemetry.control_word = context->status.control_word;
   telemetry.control_inhibit_mask = context->status.control_inhibit_mask;
   telemetry.control_fallback_active =
      context->status.control_fallback_active;
   telemetry.momentum_unload_phase = context->status.momentum_unload_phase;
   telemetry.momentum_unload_inhibit_mask =
      context->status.momentum_unload_inhibit_mask;
   telemetry.momentum_unload_requested =
      context->status.momentum_unload_requested;
   memcpy(telemetry.momentum_unload_dipole_b_a_m2,
          context->momentum_unload_output.dipole_b_a_m2,
          sizeof(telemetry.momentum_unload_dipole_b_a_m2));
   telemetry.magnetic_phase = context->status.magnetic_phase;
   telemetry.magnetic_cycle_index = context->status.magnetic_cycle_index;
   telemetry.magnetic_read_request = context->status.magnetic_read_request;
   telemetry.magnetic_read_allowed = context->status.magnetic_read_allowed;
   telemetry.magnetic_cycle_completed =
      context->status.magnetic_cycle_completed;
   telemetry.work_mode_transitioned = context->status.work_mode_transitioned;
   telemetry.work_mode_entered = context->status.work_mode_entered;
   telemetry.measurement_valid_mask = context->measurements.valid_mask;
   memcpy(telemetry.measurement_gyro_rate_b_rad_s,
          context->measurements.gyro_rate_b_rad_s,
          sizeof(telemetry.measurement_gyro_rate_b_rad_s));
   memcpy(telemetry.measurement_magnetic_field_b_t,
          context->measurements.magnetic_field_b_t,
          sizeof(telemetry.measurement_magnetic_field_b_t));
   memcpy(telemetry.measurement_sun_vector_b_unit,
          context->measurements.sun_vector_b_unit,
          sizeof(telemetry.measurement_sun_vector_b_unit));
   telemetry.measurement_star_tracker_count =
      context->measurements.star_tracker_count;
   telemetry.measurement_star_valid_mask =
      context->measurements.star_valid_mask;
   for (i = 0u;
        i < telemetry.measurement_star_tracker_count &&
        i < GNC_FSW_MAX_STAR_TRACKERS;
        ++i) {
      memcpy(telemetry.measurement_star_q_bn_scalar_last[i],
             context->measurements.star_q_bn_scalar_last[i],
             sizeof(telemetry.measurement_star_q_bn_scalar_last[i]));
   }
   telemetry.measurement_wheel_count = context->wheel_count;
   for (i = 0u; i < telemetry.measurement_wheel_count; ++i)
      telemetry.measurement_wheel_speed_rpm[i] =
         context->wheel_feedback[i].speed_rpm;
   memcpy(telemetry.estimated_rate_b_rad_s,
          context->determination.navigation.omega_bn_b_rad_s,
          sizeof(telemetry.estimated_rate_b_rad_s));
   memcpy(telemetry.reference_q_bn_scalar_last,
          context->guidance.reference_q_bn_scalar_last,
          sizeof(telemetry.reference_q_bn_scalar_last));
   memcpy(telemetry.reference_rate_b_rad_s,
          context->guidance.reference_rate_b_rad_s,
          sizeof(telemetry.reference_rate_b_rad_s));
   memcpy(telemetry.sun_vector_b_unit,
          context->determination.sun_vector_b_unit,
          sizeof(telemetry.sun_vector_b_unit));
   memcpy(telemetry.magnetic_field_b_t,
          context->determination.magnetic_field_b_t,
          sizeof(telemetry.magnetic_field_b_t));
   memcpy(telemetry.magnetic_field_derivative_b_t_s,
          context->determination.magnetic_field_derivative_b_t_s,
          sizeof(telemetry.magnetic_field_derivative_b_t_s));
   memcpy(telemetry.magnetic_control_field_b_t,
          context->magnetic_output.held_magnetic_field_b_t,
          sizeof(telemetry.magnetic_control_field_b_t));
   memcpy(telemetry.magnetic_desired_dipole_b_a_m2,
          context->control_output.control.magnetic_dipole_b_a_m2,
          sizeof(telemetry.magnetic_desired_dipole_b_a_m2));
   telemetry.wheel_count = context->final_command.wheel_count;
   memcpy(telemetry.wheel_rotor_torque_nm,
          context->final_command.wheel_rotor_torque_nm,
          sizeof(telemetry.wheel_rotor_torque_nm));
   telemetry.magnetorquer_count =
      context->final_command.magnetorquer_count;
   memcpy(telemetry.magnetorquer_dipole_a_m2,
          context->final_command.magnetorquer_dipole_a_m2,
          sizeof(telemetry.magnetorquer_dipole_a_m2));
   memcpy(telemetry.magnetic_switch_command,
          context->final_command.magnetic_switch_command,
          sizeof(telemetry.magnetic_switch_command));
   memcpy(telemetry.magnetic_actual_dipole_b_a_m2,
          context->final_command.magnetic_actual_dipole_b_a_m2,
          sizeof(telemetry.magnetic_actual_dipole_b_a_m2));
   telemetry.thruster_count = context->final_command.thruster_count;
   memcpy(telemetry.thruster_pulse_s,
          context->final_command.thruster_pulse_s,
          sizeof(telemetry.thruster_pulse_s));
   memcpy(telemetry.thruster_force_n,
          context->final_command.thruster_force_n,
          sizeof(telemetry.thruster_force_n));
   memcpy(telemetry.thruster_level,
          context->final_command.thruster_level,
          sizeof(telemetry.thruster_level));
   memcpy(telemetry.ideal_body_torque_b_nm,
          context->final_command.ideal_body_torque_b_nm,
          sizeof(telemetry.ideal_body_torque_b_nm));
   memcpy(telemetry.ideal_body_force_b_n,
          context->final_command.ideal_body_force_b_n,
          sizeof(telemetry.ideal_body_force_b_n));
   telemetry.maneuver_command_active =
      context->status.maneuver_command_active;
   telemetry.maneuver_reference_complete =
      context->status.maneuver_reference_complete;
   telemetry.task_metric_count = AC_TASK_TELEMETRY_SIGNAL_COUNT;
   for (i = 0u; i < telemetry.task_metric_count; ++i) {
      const uint64_t mask = UINT64_C(1) << i;
      telemetry.task_metric_values[i] =
         (context->mode_inputs.signal_valid_flags & mask) != 0u ?
            context->mode_inputs.signal_values[i] : 0.0;
   }
   context->telemetry = telemetry;
   return 0;
}
