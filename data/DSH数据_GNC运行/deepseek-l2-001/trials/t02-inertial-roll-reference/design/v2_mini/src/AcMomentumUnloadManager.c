#include "AcMomentumUnloadManager.h"

#include "AcExecutionTrace.h"
#include "gnc/control/magnetic/ac_mag_unload.h"
#include "gnc/gnc_types.h"

#include <math.h>
#include <string.h>

static int BinaryFlag(int value)
{
   return value == 0 || value == 1;
}

static uint64_t DurationTicks(double duration_s, double period_s)
{
   double ticks;

   if (duration_s <= 0.0) return 0u;
   ticks = duration_s / period_s;
   if (!isfinite(ticks) || ticks < 0.0 ||
       ticks >= 18446744073709551616.0)
      return UINT64_MAX;
   return (uint64_t)ceil(ticks - 1.0e-12);
}

static int ParamsValid(const AcMomentumUnloadParams *params)
{
   size_t i;

   if (params == NULL || !BinaryFlag(params->configured) ||
       !isfinite(params->control_period_s) || params->control_period_s <= 0.0 ||
       !isfinite(params->release_gain_per_s) || params->release_gain_per_s < 0.0 ||
       !isfinite(params->minimum_field_t) || params->minimum_field_t < 0.0 ||
       !isfinite(params->alignment_cosine_limit) ||
       params->alignment_cosine_limit < 0.0 ||
       params->alignment_cosine_limit > 1.0 ||
       !isfinite(params->enter_momentum_nms) || params->enter_momentum_nms < 0.0 ||
       !isfinite(params->exit_momentum_nms) || params->exit_momentum_nms < 0.0 ||
       !isfinite(params->enter_dwell_s) || params->enter_dwell_s < 0.0 ||
       !isfinite(params->exit_dwell_s) || params->exit_dwell_s < 0.0)
      return 0;
   if (params->configured &&
       params->exit_momentum_nms >= params->enter_momentum_nms)
      return 0;
   for (i = 0u; i < 3u; ++i)
      if (!isfinite(params->dipole_limit_a_m2[i]) ||
          params->dipole_limit_a_m2[i] < 0.0)
         return 0;
   return 1;
}

static void Transition(AcMomentumUnloadState *state,
                       AcMomentumUnloadPhase target,
                       uint64_t tick,
                       AcMomentumUnloadOutput *output)
{
   if (!output->transitioned) {
      output->previous_phase = state->phase;
      output->transitioned = 1;
   }
   state->phase = target;
   state->condition_start_tick = tick;
}

static int BuildWheelMomentumError(
   const AcMomentumUnloadInput *input,
   double momentum_b_nms[3],
   double *norm_nms)
{
   size_t i;

   memset(momentum_b_nms, 0, sizeof(double) * 3u);
   if (input->wheel_count > 0u && input->wheels == NULL) return 0;
   for (i = 0u; i < input->wheel_count; ++i) {
      const gnc_fsw_wheel_feedback *wheel = &input->wheels[i];
      const double center_rpm =
         input->center_speed_count > i && input->center_speed_rpm != NULL ?
            input->center_speed_rpm[i] : 0.0;
      double delta_rate_rad_s;
      size_t axis;

      if (!isfinite(wheel->speed_rpm) ||
          !isfinite(wheel->inertia_kg_m2) ||
          wheel->inertia_kg_m2 <= 0.0 ||
          !isfinite(center_rpm))
         return 0;
      delta_rate_rad_s =
         (wheel->speed_rpm - center_rpm) * wheel->inertia_kg_m2 *
         3.14159265358979323846 / 30.0;
      for (axis = 0u; axis < 3u; ++axis) {
         if (!isfinite(wheel->axis_b_unit[axis])) return 0;
         momentum_b_nms[axis] +=
            wheel->axis_b_unit[axis] * delta_rate_rad_s;
      }
   }
   *norm_nms = hypot(hypot(momentum_b_nms[0], momentum_b_nms[1]),
                     momentum_b_nms[2]);
   return isfinite(*norm_nms);
}

void AcMomentumUnloadManagerInit(AcMomentumUnloadState *state)
{
   if (state != NULL) memset(state, 0, sizeof(*state));
}

void AcMomentumUnloadManagerReset(AcMomentumUnloadState *state)
{
   if (state != NULL) {
      memset(state, 0, sizeof(*state));
      state->phase = AC_UNLOAD_OFF;
   }
}

int AcMomentumUnloadManagerStep(
   const AcMomentumUnloadInput *input,
   const AcMomentumUnloadParams *params,
   AcMomentumUnloadState *state,
   AcMomentumUnloadOutput *output)
{
   AcMomentumUnloadState next;
   AcMomentumUnloadOutput candidate;
   gnc_ac_mag_unload_params law_params;
   gnc_ac_mag_unload_input law_input;
   gnc_ac_mag_unload_output law_output;
   double reference[3] = {0.0, 0.0, 0.0};
   double field_norm;
   double cos_angle = 1.0;
   int permitted;
   int field_usable;
   int alignment_usable;
   size_t i;

   if (input == NULL || !ParamsValid(params) || state == NULL ||
       output == NULL || !BinaryFlag(input->enabled_by_mode) ||
       !BinaryFlag(input->force_requested) ||
       !BinaryFlag(input->magnetic_field_valid) ||
       !BinaryFlag(input->magnetic_protocol_settled))
      return GNC_STATUS_BAD_ARGUMENT;
   if ((state->initialized && input->control_tick < state->last_tick) ||
       state->phase < AC_UNLOAD_OFF || state->phase > AC_UNLOAD_SETTLE)
      return GNC_STATUS_BAD_ARGUMENT;

   next = *state;
   next.initialized = 1;
   memset(&candidate, 0, sizeof(candidate));
   candidate.phase = next.phase;
   candidate.previous_phase = next.phase;
   candidate.condition_start_tick = next.condition_start_tick;
   if (!BuildWheelMomentumError(
          input, candidate.wheel_momentum_error_b_nms,
          &candidate.wheel_momentum_error_norm_nms))
      return GNC_STATUS_BAD_ARGUMENT;
   memcpy(next.wheel_momentum_error_b_nms,
          candidate.wheel_momentum_error_b_nms,
          sizeof(next.wheel_momentum_error_b_nms));
   next.last_tick = input->control_tick;

   field_norm = hypot(hypot(input->magnetic_field_b_t[0],
                            input->magnetic_field_b_t[1]),
                      input->magnetic_field_b_t[2]);
   candidate.magnetic_field_norm_t = field_norm;
   candidate.alignment_cosine = 1.0;
   field_usable = input->magnetic_field_valid && isfinite(field_norm) &&
      field_norm > params->minimum_field_t;
   if (field_usable && candidate.wheel_momentum_error_norm_nms > 1.0e-12) {
      cos_angle = fabs(
         (input->magnetic_field_b_t[0] *
             candidate.wheel_momentum_error_b_nms[0] +
          input->magnetic_field_b_t[1] *
             candidate.wheel_momentum_error_b_nms[1] +
          input->magnetic_field_b_t[2] *
             candidate.wheel_momentum_error_b_nms[2]) /
         (field_norm * candidate.wheel_momentum_error_norm_nms));
      candidate.alignment_cosine = cos_angle;
   }
   alignment_usable = cos_angle < params->alignment_cosine_limit;
   permitted = params->configured && input->enabled_by_mode;

   if (!params->configured)
      candidate.inhibit_mask |= AC_UNLOAD_INHIBIT_NOT_CONFIGURED;
   if (!input->enabled_by_mode)
      candidate.inhibit_mask |= AC_UNLOAD_INHIBIT_MODE;
   if (input->wheel_count == 0u ||
       candidate.wheel_momentum_error_norm_nms <= 1.0e-12)
      candidate.inhibit_mask |= AC_UNLOAD_INHIBIT_WHEELS;
   if (!field_usable)
      candidate.inhibit_mask |= AC_UNLOAD_INHIBIT_MAGNETIC_FIELD;
   if (!input->magnetic_protocol_settled)
      candidate.inhibit_mask |= AC_UNLOAD_INHIBIT_PROTOCOL;
   if (field_usable && !alignment_usable)
      candidate.inhibit_mask |= AC_UNLOAD_INHIBIT_ALIGNMENT;

   if (!permitted) {
      if (next.phase == AC_UNLOAD_ACTIVE)
         Transition(&next, AC_UNLOAD_SETTLE, input->control_tick, &candidate);
      if (next.phase != AC_UNLOAD_OFF)
         Transition(&next, AC_UNLOAD_OFF, input->control_tick, &candidate);
   }
   else if (input->force_requested ||
            candidate.wheel_momentum_error_norm_nms >=
               params->enter_momentum_nms) {
      if (next.phase == AC_UNLOAD_OFF || next.phase == AC_UNLOAD_SETTLE) {
         Transition(&next, AC_UNLOAD_ARMED, input->control_tick, &candidate);
         if (params->enter_dwell_s <= 0.0 || input->force_requested)
            Transition(&next, AC_UNLOAD_ACTIVE, input->control_tick, &candidate);
      }
      else if (next.phase == AC_UNLOAD_ARMED &&
               input->control_tick - next.condition_start_tick >=
                  DurationTicks(params->enter_dwell_s,
                                params->control_period_s))
         Transition(&next, AC_UNLOAD_ACTIVE, input->control_tick, &candidate);
   }
   else if (next.phase == AC_UNLOAD_ARMED &&
            candidate.wheel_momentum_error_norm_nms <
               params->enter_momentum_nms)
      Transition(&next, AC_UNLOAD_OFF, input->control_tick, &candidate);
   else if (next.phase == AC_UNLOAD_ACTIVE &&
            candidate.wheel_momentum_error_norm_nms <=
               params->exit_momentum_nms)
      Transition(&next, AC_UNLOAD_SETTLE, input->control_tick, &candidate);
   else if (next.phase == AC_UNLOAD_SETTLE &&
            candidate.wheel_momentum_error_norm_nms >
               params->exit_momentum_nms)
      Transition(&next, AC_UNLOAD_ACTIVE, input->control_tick, &candidate);
   else if (next.phase == AC_UNLOAD_SETTLE &&
            input->control_tick - next.condition_start_tick >=
               DurationTicks(params->exit_dwell_s, params->control_period_s))
      Transition(&next, AC_UNLOAD_OFF, input->control_tick, &candidate);

   memset(&law_params, 0, sizeof(law_params));
   law_params.unload_gain_per_s = params->release_gain_per_s;
   law_params.magnetic_field_min_t = params->minimum_field_t;
   if (next.phase == AC_UNLOAD_ACTIVE && field_usable && alignment_usable &&
       input->magnetic_protocol_settled) {
      memset(&law_input, 0, sizeof(law_input));
      memcpy(law_input.wheel_momentum_reference_b_nms, reference,
             sizeof(law_input.wheel_momentum_reference_b_nms));
      memcpy(law_input.wheel_momentum_b_nms,
             candidate.wheel_momentum_error_b_nms,
             sizeof(law_input.wheel_momentum_b_nms));
      memcpy(law_input.magnetic_field_b_t, input->magnetic_field_b_t,
             sizeof(law_input.magnetic_field_b_t));
      AcTraceCall("AC_Mag_Unload", "corelib",
                  "gnc_ac_mag_unload_step", 6);
      if (gnc_ac_mag_unload_step(
             &law_input, &law_params, &law_output) != GNC_STATUS_OK)
         return GNC_STATUS_BAD_ARGUMENT;
      for (i = 0u; i < 3u; ++i) {
         double value = law_output.dipole_b_a_m2[i];
         const double limit = params->dipole_limit_a_m2[i];
         if (value > limit) value = limit;
         if (value < -limit) value = -limit;
         next.dipole_b_a_m2[i] = value;
      }
      AcTraceAcceptAlgorithm("AC_Mag_Unload");
   }
   else {
      memset(next.dipole_b_a_m2, 0, sizeof(next.dipole_b_a_m2));
   }
   memcpy(candidate.dipole_b_a_m2, next.dipole_b_a_m2,
          sizeof(candidate.dipole_b_a_m2));
   candidate.phase = next.phase;
   candidate.condition_start_tick = next.condition_start_tick;
   candidate.condition_duration_ticks =
      input->control_tick - next.condition_start_tick;
   candidate.condition_duration_s =
      (double)candidate.condition_duration_ticks * params->control_period_s;
   candidate.unload_requested = next.phase == AC_UNLOAD_ACTIVE;
   *state = next;
   *output = candidate;
   return GNC_STATUS_OK;
}
