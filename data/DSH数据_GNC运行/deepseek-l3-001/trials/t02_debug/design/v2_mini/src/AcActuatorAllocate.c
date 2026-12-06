#include "AcFswStages.h"

#include "AcExecutionTrace.h"
#include "AcFswMath.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

static void ClampWheelCommands(AcFswContext *context)
{
   size_t i;

   for (i = 0u; i < context->final_command.wheel_count; ++i) {
      const double limit = context->platform.wheel_torque_limit_nm[i];
      context->final_command.wheel_rotor_torque_nm[i] =
         AcFswClamp(context->final_command.wheel_rotor_torque_nm[i],
                    -limit, limit);
   }
}

static int AllocateMagnetic(AcFswContext *context)
{
   gnc_magnetic_control_base_input input;
   gnc_magnetic_control_base_params params;
   size_t i;

   /* An unused channel does not require three-axis magnetic authority. Keep
    * active/settling cycles in the manager so changing modes cannot skip the
    * demagnetization gate. Idle/wait state has no energized coils to settle. */
   if (context->selected_plan.magnetic_mode == GNC_POSE_MAGNETIC_CONTROL_NONE &&
       !context->momentum_unload_output.unload_requested &&
       (context->magnetic_state.phase == GNC_MAGNETIC_CONTROL_IDLE ||
        context->magnetic_state.phase == GNC_MAGNETIC_CONTROL_WAIT_FIELD)) {
      AcMagneticCycleManagerInit(&context->magnetic_state);
      memset(&context->magnetic_output, 0, sizeof(context->magnetic_output));
      context->magnetic_output.phase = GNC_MAGNETIC_CONTROL_IDLE;
      context->magnetic_output.raw_magnetometer_read_allowed = 1;
      return GNC_STATUS_OK;
   }
   if (context->platform.magnetorquer_count == 0u) {
      if (context->selected_plan.magnetic_mode !=
             GNC_POSE_MAGNETIC_CONTROL_NONE ||
          context->momentum_unload_output.unload_requested)
         return GNC_STATUS_BAD_ARGUMENT;
      memset(&context->magnetic_output, 0,
             sizeof(context->magnetic_output));
      return GNC_STATUS_OK;
   }
   memset(&input, 0, sizeof(input));
   input.control_tick = context->status.cycle_index;
   input.enabled =
      context->selected_plan.magnetic_mode != GNC_POSE_MAGNETIC_CONTROL_NONE ||
      context->momentum_unload_output.unload_requested;
   input.faulted = context->status.execution_state == AC_FSW_EXECUTION_HALTED;
   input.fresh_magnetic_field_valid =
      (context->measurements.valid_mask & GNC_FSW_MAGNETIC_FIELD_B_VALID) != 0u;
   memcpy(input.fresh_magnetic_field_b_t,
          context->measurements.magnetic_field_b_t,
          sizeof(input.fresh_magnetic_field_b_t));
   memcpy(input.desired_dipole_b_a_m2,
          context->control_output.control.magnetic_dipole_b_a_m2,
          sizeof(input.desired_dipole_b_a_m2));

   memset(&params, 0, sizeof(params));
   params.control_period_s = context->measurements.sample_time_s;
   for (i = 0u; i < 3u; ++i)
      params.maximum_dipole_b_a_m2[i] =
         context->platform.maximum_dipole_b_a_m2[i];
   if (params.maximum_dipole_b_a_m2[0] <= 0.0 ||
       params.maximum_dipole_b_a_m2[1] <= 0.0 ||
       params.maximum_dipole_b_a_m2[2] <= 0.0)
      return GNC_STATUS_BAD_ARGUMENT;
   return AcMagneticCycleManagerStep(&input, &params,
                                     &context->magnetic_state,
                                     &context->magnetic_output);
}

static int AllocateWheels(AcFswContext *context)
{
   gnc_reaction_wheel_descriptor descriptors[
      GNC_REACTION_WHEEL_ALLOCATOR_MAX_WHEELS];
   gnc_reaction_wheel_allocator_input input;
   gnc_reaction_wheel_allocator_params params;
   double magnetic_torque_b_nm[3] = {0.0, 0.0, 0.0};
   double desired_torque[3];
   size_t i;
   int rc;

   if (context->selected_plan.wheel_mode == GNC_POSE_WHEEL_CONTROL_NONE) {
      context->final_command.wheel_count = 0u;
      memset(context->final_command.wheel_rotor_torque_nm, 0,
             sizeof(context->final_command.wheel_rotor_torque_nm));
      return 0;
   }
   if (context->wheel_count == 0u) return GNC_STATUS_BAD_ARGUMENT;

   if (context->selected_plan.magnetic_mode !=
          GNC_POSE_MAGNETIC_CONTROL_NONE ||
       context->momentum_unload_output.unload_requested) {
      AcFswCross3(context->magnetic_output.actual_dipole_b_a_m2,
                  context->magnetic_output.held_magnetic_field_b_t,
                  magnetic_torque_b_nm);
   }

   if (context->selected_plan.wheel_mode == GNC_POSE_WHEEL_CONTROL_SPEED) {
      static int debug_alloc_calls = 0;
      context->final_command.wheel_count = context->control_output.wheel_count;
      if (context->final_command.wheel_count > context->wheel_count)
         return GNC_STATUS_BAD_ARGUMENT;
      memcpy(context->final_command.wheel_rotor_torque_nm,
             context->control_output.wheel_rotor_torque_nm,
             sizeof(context->final_command.wheel_rotor_torque_nm));
      ClampWheelCommands(context);
      if (debug_alloc_calls < 4) {
         fprintf(stderr, "DBG alloc cnt=%zu lim0=%g tq0=%g\n",
                 context->final_command.wheel_count,
                 context->platform.wheel_torque_limit_nm[0],
                 context->final_command.wheel_rotor_torque_nm[0]);
         ++debug_alloc_calls;
      }
      context->wheel_allocation_executed = 0;
      return 0;
   }
   if (context->selected_plan.wheel_mode !=
       GNC_POSE_WHEEL_CONTROL_ATTITUDE)
      return GNC_STATUS_BAD_ARGUMENT;
   if (context->wheel_count > GNC_REACTION_WHEEL_ALLOCATOR_MAX_WHEELS)
      return GNC_STATUS_BAD_ARGUMENT;

   for (i = 0u; i < 3u; ++i)
      desired_torque[i] = context->control_output.control.body_torque_nm[i] -
                          magnetic_torque_b_nm[i];
   memset(descriptors, 0, sizeof(descriptors));
   for (i = 0u; i < context->wheel_count; ++i) {
      memcpy(descriptors[i].axis_b_unit,
             context->wheel_feedback[i].axis_b_unit,
             sizeof(descriptors[i].axis_b_unit));
      descriptors[i].torque_limit_nm =
         context->platform.wheel_torque_limit_nm[i];
   }
   memset(&input, 0, sizeof(input));
   memcpy(input.desired_body_torque_b_nm, desired_torque,
          sizeof(input.desired_body_torque_b_nm));
   input.wheels = descriptors;
   input.wheel_count = context->wheel_count;
   input.valid_wheel_mask =
      context->wheel_count >= 32u ? UINT32_MAX :
      (UINT32_C(1) << context->wheel_count) - UINT32_C(1);
   params = context->control_definition->wheel_allocator;
   if (!isfinite(params.damping) || params.damping < 0.0 ||
       !isfinite(params.residual_tolerance_nm) ||
       params.residual_tolerance_nm < 0.0)
      return GNC_STATUS_BAD_ARGUMENT;
   AcTraceCall("ReactionWheelAllocator", "corelib",
               "gnc_reaction_wheel_allocator_step", 8);
   rc = gnc_reaction_wheel_allocator_step(&input, &params,
                                          &context->wheel_allocation);
   if (rc != GNC_STATUS_OK) return rc;
   context->final_command.wheel_count =
      context->wheel_allocation.wheel_count;
   memcpy(context->final_command.wheel_rotor_torque_nm,
          context->wheel_allocation.rotor_torque_nm,
          sizeof(context->final_command.wheel_rotor_torque_nm));
   context->wheel_allocation_executed = 1;
   ClampWheelCommands(context);
   AcTraceAcceptAlgorithm("ReactionWheelAllocator");
   return 0;
}

static int AllocateThrusters(AcFswContext *context)
{
   gnc_thruster_allocator_input input;
   gnc_thruster_allocator_params params;
   size_t i;
   int rc;

   if (context->selected_plan.thruster_mode ==
       GNC_POSE_THRUSTER_CONTROL_NONE) {
      context->final_command.thruster_count = 0u;
      return 0;
   }
   if (context->platform.thruster_count == 0u) return GNC_STATUS_BAD_ARGUMENT;
   memset(&input, 0, sizeof(input));
   /* Axis pulses are seconds, not angular impulses. The default convention is
    * time at the total available torque projection in the requested direction:
    * J_i = signed_pulse_i * sum(max(sign(pulse_i)*(r x d)_i*Fmax, 0)).
    * Coupled geometries need not realize these projections simultaneously;
    * the allocator reports their residual. A task may replace this convention
    * with a calibrated firing-group map without changing the allocator API. */
   if (!AcFswFiniteVector(context->control_output.control.axis_pulse_s, 3u) ||
       !AcFswFiniteVector(context->control_output.control.body_force_n, 3u))
      return GNC_STATUS_BAD_ARGUMENT;
   for (i = 0u; i < 3u; ++i) {
      double pulse_s = context->control_output.control.axis_pulse_s[i];
      double authority_nm = 0.0;
      size_t thruster;
      for (thruster = 0u; thruster < context->platform.thruster_count;
           ++thruster) {
         const gnc_thruster_descriptor *descriptor =
            &context->platform.thrusters[thruster];
         double torque_arm_m[3];
         double projection_nm;
         if (!descriptor->enabled || descriptor->maximum_pulse_s <= 0.0)
            continue;
         AcFswCross3(descriptor->position_b_m, descriptor->direction_b_unit,
                     torque_arm_m);
         projection_nm = torque_arm_m[i] * descriptor->maximum_force_n;
         if (!isfinite(projection_nm)) return GNC_STATUS_BAD_ARGUMENT;
         if ((pulse_s > 0.0 && projection_nm > 0.0) ||
             (pulse_s < 0.0 && projection_nm < 0.0))
            authority_nm += fabs(projection_nm);
      }
      if (pulse_s != 0.0 && authority_nm <= 0.0)
         return GNC_STATUS_BAD_ARGUMENT;
      input.desired_torque_impulse_b_nms[i] = pulse_s * authority_nm;
      input.desired_force_impulse_b_ns[i] =
         context->control_output.control.body_force_n[i] *
         context->measurements.sample_time_s;
   }
   input.thrusters = context->platform.thrusters;
   input.thruster_count = context->platform.thruster_count;
   params = context->control_definition->thruster_allocator;
   if (!isfinite(params.damping) || params.damping <= 0.0 ||
       !isfinite(params.residual_tolerance) ||
       params.residual_tolerance < 0.0)
      return GNC_STATUS_BAD_ARGUMENT;
   rc = gnc_thruster_allocator_step(&input, &params,
                                    &context->thruster_allocation);
   if (rc != GNC_STATUS_OK) return rc;
   context->final_command.thruster_count =
      context->thruster_allocation.thruster_count;
   memcpy(context->final_command.thruster_pulse_s,
          context->thruster_allocation.pulse_s,
          sizeof(context->final_command.thruster_pulse_s));
   memcpy(context->final_command.thruster_force_n,
          context->thruster_allocation.force_n,
          sizeof(context->final_command.thruster_force_n));
   memcpy(context->final_command.thruster_level,
          context->thruster_allocation.level,
          sizeof(context->final_command.thruster_level));
   context->thruster_allocation_executed = 1;
   return 0;
}

static int AcActuatorAllocateTaskExtension(AcFswContext *context)
{
   (void)context;
   /* BEGIN AIGNC CORELIB TASK EXTENSION: custom actuator allocation
    *
    * Corelib provides generic wheel and thruster allocators, not mission-
    * specific actuator geometry, firing-group constraints, magnetic-torquer
    * coordination, or hardware dispatch rules. Add that logic here after the
    * built-in allocations and before AcActuatorCommit validates the final
    * command. Return nonzero to abort this stage.
    */
   /* END AIGNC CORELIB TASK EXTENSION: custom actuator allocation */
   return 0;
}

int AcActuatorAllocate(AcFswContext *context)
{
   int rc;
   size_t i;

   if (context == NULL) return -1;
   AcFswContextZeroCommand(context);
   context->wheel_allocation_executed = 0;
   context->thruster_allocation_executed = 0;
   memset(&context->wheel_allocation, 0, sizeof(context->wheel_allocation));
   memset(&context->thruster_allocation, 0,
          sizeof(context->thruster_allocation));
   if (context->control_definition == NULL ||
       context->platform.wheel_count > AC_FSW_MAX_WHEELS ||
       context->platform.thruster_count > AC_FSW_MAX_THRUSTERS ||
       context->platform.magnetorquer_count > AC_FSW_MAX_MAGNETORQUERS ||
       context->wheel_count > context->platform.wheel_count ||
       !isfinite(context->measurements.sample_time_s) ||
       context->measurements.sample_time_s <= 0.0)
      return -1;
   for (i = 0u; i < context->wheel_count; ++i)
      if (!isfinite(context->platform.wheel_torque_limit_nm[i]) ||
          context->platform.wheel_torque_limit_nm[i] < 0.0)
         return -1;
   rc = AllocateMagnetic(context);
   if (rc != 0) return -1;
   memcpy(context->final_command.magnetic_switch_command,
          context->magnetic_output.switch_command,
          sizeof(context->final_command.magnetic_switch_command));
   memcpy(context->final_command.magnetic_actual_dipole_b_a_m2,
          context->magnetic_output.actual_dipole_b_a_m2,
          sizeof(context->final_command.magnetic_actual_dipole_b_a_m2));
   context->status.magnetic_phase = context->magnetic_output.phase;
   context->status.magnetic_cycle_index = context->magnetic_output.cycle_index;
   context->status.magnetic_read_request =
      context->magnetic_output.magnetometer_read_request;
   context->status.magnetic_read_allowed =
      context->magnetic_output.raw_magnetometer_read_allowed;
   context->status.magnetic_cycle_completed =
      context->magnetic_output.cycle_completed;
   rc = AllocateWheels(context);
   if (rc != 0) return -1;
   rc = AllocateThrusters(context);
   if (rc != 0) return -1;
   memcpy(context->final_command.ideal_body_torque_b_nm,
          context->control_output.control.body_torque_nm,
          sizeof(context->final_command.ideal_body_torque_b_nm));
   memcpy(context->final_command.ideal_body_force_b_n,
          context->control_output.control.body_force_n,
          sizeof(context->final_command.ideal_body_force_b_n));
   return AcActuatorAllocateTaskExtension(context) == 0 ? 0 : -1;
}
