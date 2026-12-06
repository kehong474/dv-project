#include "gnc/control/thruster/ac_thruster_phaseplane6.h"

#include <math.h>
#include <stddef.h>

static int BinaryFlag(int value)
{
   return value == 0 || value == 1;
}

static int ParametersValid(const gnc_ac_thruster_phaseplane6_params *params)
{
   const double scalars[] = {
      params->attitude_increment_rad,
      params->attitude_threshold_low_rad,
      params->attitude_threshold_high_rad,
      params->rate_deadband_rad_s,
      params->rate_threshold_low_rad_s,
      params->rate_threshold_high_rad_s,
      params->phase_slope_low_s,
      params->phase_slope_high_s,
      params->pulse_max_s,
      params->pulse_min_s
   };
   size_t i;

   for (i = 0u; i < sizeof(scalars) / sizeof(scalars[0]); ++i)
      if (!isfinite(scalars[i])) return 0;
   if (params->attitude_increment_rad < 0.0 ||
       params->attitude_threshold_low_rad < params->attitude_increment_rad ||
       params->attitude_threshold_high_rad < params->attitude_threshold_low_rad ||
       params->rate_deadband_rad_s < 0.0 ||
       params->rate_threshold_low_rad_s < params->rate_deadband_rad_s ||
       params->rate_threshold_high_rad_s < params->rate_threshold_low_rad_s ||
       params->phase_slope_low_s < 0.0 ||
       params->phase_slope_high_s < params->phase_slope_low_s ||
       params->pulse_min_s < 0.0 || params->pulse_max_s < params->pulse_min_s ||
       !BinaryFlag(params->enabled)) return 0;
   for (i = 0u; i < 3u; ++i) {
      if (!isfinite(params->reference_rate_b_rad_s[i]) ||
          !isfinite(params->reference_attitude_error_rotvec_b_rad[i]) ||
          !BinaryFlag(params->axis_enabled[i]) ||
          !BinaryFlag(params->safety_permit[i])) return 0;
   }
   return 1;
}

static void EvaluateAxis(double attitude_error, double rate_error,
                         const gnc_ac_thruster_phaseplane6_params *params,
                         double previous_attitude_error,
                         double *next_attitude_error,
                         double *pulse_s, double *branch_id)
{
   double a0 = params->attitude_increment_rad;
   double a1 = params->attitude_threshold_low_rad;
   double a2 = params->attitude_threshold_high_rad;
   double w0 = params->rate_deadband_rad_s;
   double w1 = params->rate_threshold_low_rad_s;
   double w2 = params->rate_threshold_high_rad_s;
   double k1 = params->phase_slope_low_s;
   double k2 = params->phase_slope_high_s;

   *next_attitude_error = previous_attitude_error;
   *pulse_s = 0.0;
   *branch_id = 0.0;
   if (attitude_error >= 0.0) {
      if (rate_error >= w2 && attitude_error + k1 * rate_error > a1) {
         *pulse_s = -params->pulse_max_s; *branch_id = 1.0;
         *next_attitude_error = attitude_error;
      }
      else if (rate_error >= w1 && rate_error < w2 &&
               attitude_error + k1 * rate_error >= a1 &&
               attitude_error + k2 * rate_error <= a2) {
         *pulse_s = -params->pulse_min_s; *branch_id = 2.0;
         *next_attitude_error = attitude_error;
      }
      else if (rate_error >= 0.0 && rate_error < w1 &&
               attitude_error + k1 * rate_error >= a1 &&
               attitude_error + k2 * rate_error <= a2) {
         if (attitude_error - previous_attitude_error >= a0) {
            *pulse_s = -params->pulse_min_s;
            *next_attitude_error = attitude_error;
         }
         *branch_id = 3.0;
      }
      else if (rate_error >= -w0 && rate_error < 0.0 &&
               attitude_error + k2 * rate_error > a2) {
         *pulse_s = -params->pulse_min_s; *branch_id = 4.0;
         *next_attitude_error = attitude_error;
      }
      else if ((rate_error >= -w0 && rate_error < 0.0 &&
                attitude_error <= a1) ||
               (rate_error < -w0 && attitude_error + k1 * rate_error >= -a1) ||
               (rate_error > 0.0 && attitude_error + k1 * rate_error < a1)) {
         *branch_id = 5.0;
         *next_attitude_error = attitude_error - a0;
      }
      else if (rate_error > -w0 && rate_error <= 0.0 &&
               attitude_error > a1 && attitude_error + k2 * rate_error < a2) {
         if (attitude_error - previous_attitude_error >= -a0)
            *pulse_s = -params->pulse_min_s;
         *branch_id = 6.0; *next_attitude_error = attitude_error;
      }
      else if (rate_error > 0.0 && rate_error < w2 &&
               attitude_error + k2 * rate_error >= a2) {
         *pulse_s = -params->pulse_min_s; *branch_id = 7.0;
         *next_attitude_error = attitude_error;
      }
      else if (attitude_error + k1 * rate_error < -a1) {
         *pulse_s = params->pulse_max_s; *branch_id = 8.0;
         *next_attitude_error = attitude_error;
      }
   }
   else {
      if (rate_error <= -w2 && attitude_error + k1 * rate_error < -a1) {
         *pulse_s = params->pulse_max_s; *branch_id = 9.0;
         *next_attitude_error = attitude_error;
      }
      else if (rate_error <= -w1 && rate_error > -w2 &&
               attitude_error + k1 * rate_error <= -a1 &&
               attitude_error + k2 * rate_error >= -a2) {
         *pulse_s = params->pulse_min_s; *branch_id = 10.0;
         *next_attitude_error = attitude_error;
      }
      else if (rate_error <= 0.0 && rate_error > -w1 &&
               attitude_error + k1 * rate_error <= -a1 &&
               attitude_error + k2 * rate_error >= -a2) {
         if (attitude_error - previous_attitude_error <= -a0) {
            *pulse_s = params->pulse_min_s;
            *next_attitude_error = attitude_error;
         }
         *branch_id = 11.0;
      }
      else if (rate_error <= w0 && rate_error > 0.0 &&
               attitude_error + k2 * rate_error < -a2) {
         *pulse_s = params->pulse_min_s; *branch_id = 12.0;
         *next_attitude_error = attitude_error;
      }
      else if ((rate_error <= w0 && rate_error > 0.0 &&
                attitude_error >= -a1) ||
               (rate_error > w0 && attitude_error + k1 * rate_error <= a1) ||
               (rate_error < 0.0 && attitude_error + k1 * rate_error > -a1)) {
         *branch_id = 13.0;
         *next_attitude_error = attitude_error + a0;
      }
      else if (rate_error < w0 && rate_error >= 0.0 &&
               attitude_error < -a1 && attitude_error + k2 * rate_error > -a2) {
         if (attitude_error - previous_attitude_error <= a0)
            *pulse_s = params->pulse_min_s;
         *branch_id = 14.0; *next_attitude_error = attitude_error;
      }
      else if (rate_error < 0.0 && rate_error > -w2 &&
               attitude_error + k2 * rate_error <= -a2) {
         *pulse_s = params->pulse_min_s; *branch_id = 15.0;
         *next_attitude_error = attitude_error;
      }
      else if (attitude_error + k1 * rate_error > a1) {
         *pulse_s = -params->pulse_max_s; *branch_id = 16.0;
         *next_attitude_error = attitude_error;
      }
   }
}

void gnc_ac_thruster_phaseplane6_init(
   gnc_ac_thruster_phaseplane6_state *state)
{
   size_t i;
   if (state == NULL) return;
   for (i = 0u; i < 3u; ++i) state->last_attitude_error_rad[i] = 0.0;
}

int gnc_ac_thruster_phaseplane6_step(
   const gnc_ac_thruster_phaseplane6_input *input,
   const gnc_ac_thruster_phaseplane6_params *params,
   gnc_ac_thruster_phaseplane6_state *state,
   gnc_ac_thruster_phaseplane6_output *output)
{
   gnc_ac_thruster_phaseplane6_state next_state;
   gnc_ac_thruster_phaseplane6_output next_output = {{0.0}, {0.0}, {0.0}, {0.0}};
   size_t i;

   if (input == NULL || params == NULL || state == NULL || output == NULL)
      return GNC_STATUS_BAD_ARGUMENT;
   if (!ParametersValid(params)) return GNC_STATUS_BAD_ARGUMENT;

   next_state = *state;
   for (i = 0u; i < 3u; ++i) {
      double attitude_error = input->attitude_error_rotvec_b_rad[i] -
         params->reference_attitude_error_rotvec_b_rad[i];
      double rate_error = input->omega_bn_b_rad_s[i] -
         params->reference_rate_b_rad_s[i];
      if (!isfinite(attitude_error) || !isfinite(rate_error) ||
          !isfinite(state->last_attitude_error_rad[i]))
         return GNC_STATUS_BAD_ARGUMENT;
      next_output.attitude_error_rotvec_b_rad[i] = attitude_error;
      next_output.rate_error_b_rad_s[i] = rate_error;
      if (!params->enabled || !params->axis_enabled[i] ||
          !params->safety_permit[i]) {
         next_state.last_attitude_error_rad[i] = attitude_error;
         continue;
      }
      EvaluateAxis(attitude_error, rate_error, params,
                   state->last_attitude_error_rad[i],
                   &next_state.last_attitude_error_rad[i],
                   &next_output.signed_axis_pulse_s[i],
                   &next_output.branch_id[i]);
   }

   *state = next_state;
   *output = next_output;
   return GNC_STATUS_OK;
}
