#include "AcFswStages.h"

#include "AcFswMath.h"
#include "AcGncExtension.h"

#include <math.h>
#include <string.h>

static int ValidThruster(const gnc_thruster_descriptor *descriptor)
{
   double direction_norm;
   if (!AcFswFiniteVector(descriptor->direction_b_unit, 3u) ||
       !AcFswFiniteVector(descriptor->position_b_m, 3u)) return 0;
   direction_norm = hypot(hypot(descriptor->direction_b_unit[0],
                                descriptor->direction_b_unit[1]),
                          descriptor->direction_b_unit[2]);
   return fabs(direction_norm - 1.0) <= 1.0e-6 &&
      (descriptor->enabled == 0 || descriptor->enabled == 1) &&
      isfinite(descriptor->maximum_force_n) &&
      descriptor->maximum_force_n > 0.0 &&
      isfinite(descriptor->maximum_pulse_s) &&
      descriptor->maximum_pulse_s >= 0.0 &&
      isfinite(descriptor->minimum_impulse_bit_n_s) &&
      descriptor->minimum_impulse_bit_n_s >= 0.0;
}

int AcActuatorCommit(AcFswContext *context)
{
   size_t i;
   size_t j;

   if (context == NULL) return -1;
   /* Task adapters may change commands; validate their result before publish. */
   if (AcGncExtensionActuatorMap(context) != 0) return -1;
   if (context->platform.wheel_count > AC_FSW_MAX_WHEELS ||
       context->platform.thruster_count > AC_FSW_MAX_THRUSTERS ||
       context->platform.magnetorquer_count > AC_FSW_MAX_MAGNETORQUERS ||
       context->final_command.magnetorquer_count >
          context->platform.magnetorquer_count ||
       context->final_command.wheel_count > context->platform.wheel_count ||
       context->final_command.wheel_count > AC_FSW_MAX_WHEELS ||
       context->final_command.thruster_count >
          context->platform.thruster_count ||
       context->final_command.thruster_count > AC_FSW_MAX_THRUSTERS ||
       !AcFswFiniteVector(context->final_command.wheel_rotor_torque_nm,
                          context->final_command.wheel_count) ||
       !AcFswFiniteVector(context->final_command.thruster_pulse_s,
                          context->final_command.thruster_count) ||
       !AcFswFiniteVector(context->final_command.thruster_force_n,
                          context->final_command.thruster_count) ||
       !AcFswFiniteVector(context->final_command.thruster_level,
                          context->final_command.thruster_count) ||
       !AcFswFiniteVector(
          context->final_command.magnetic_actual_dipole_b_a_m2, 3u) ||
       !AcFswFiniteVector(context->final_command.ideal_body_torque_b_nm, 3u) ||
       !AcFswFiniteVector(context->final_command.ideal_body_force_b_n, 3u))
      return -1;

   for (i = 0u; i < context->final_command.wheel_count; ++i) {
      double limit = context->platform.wheel_torque_limit_nm[i];
      if (!isfinite(limit) || limit < 0.0 ||
          !AcFswFiniteVector(context->platform.wheel_axis_b[i], 3u) ||
          fabs(AcFswDot3(context->platform.wheel_axis_b[i],
                         context->platform.wheel_axis_b[i]) - 1.0) > 1.0e-6)
         return -1;
      context->final_command.wheel_rotor_torque_nm[i] = AcFswClamp(
         context->final_command.wheel_rotor_torque_nm[i], -limit, limit);
   }
   for (i = 0u; i < context->final_command.thruster_count; ++i) {
      const gnc_thruster_descriptor *descriptor = &context->platform.thrusters[i];
      double pulse = context->final_command.thruster_pulse_s[i];
      double force = context->final_command.thruster_force_n[i];
      double level = context->final_command.thruster_level[i];
      if (!ValidThruster(descriptor) || pulse < 0.0 ||
          pulse > descriptor->maximum_pulse_s || force < 0.0 ||
          force > descriptor->maximum_force_n || level < 0.0 || level > 1.0 ||
          (!descriptor->enabled && (pulse != 0.0 || force != 0.0 || level != 0.0)))
         return -1;
   }

   context->final_command.magnetorquer_count =
      context->platform.magnetorquer_count;
   for (i = 0u; i < context->final_command.magnetorquer_count; ++i) {
      double dipole = 0.0;
      double limit = context->platform.magnetorquer_max_dipole_a_m2[i];
      if (!isfinite(limit) || limit < 0.0 ||
          !AcFswFiniteVector(context->platform.magnetorquer_distribution_b[i], 3u))
         return -1;
      for (j = 0u; j < 3u; ++j)
         dipole +=
            context->platform.magnetorquer_distribution_b[i][j] *
            context->final_command.magnetic_actual_dipole_b_a_m2[j];
      if (!isfinite(dipole)) return -1;
      context->final_command.magnetorquer_dipole_a_m2[i] =
         AcFswClamp(dipole, -limit, limit);
   }
   return 0;
}
