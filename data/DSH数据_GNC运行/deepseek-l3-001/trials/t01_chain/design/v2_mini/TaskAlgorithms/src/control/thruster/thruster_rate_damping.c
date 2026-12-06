#include "gnc/control/thruster/thruster_rate_damping.h"

#include <math.h>
#include <stddef.h>

static int BinaryFlag(int value)
{
   return value == 0 || value == 1;
}

static int CanonicalParametersValid(
   const gnc_thruster_rate_damping_params *params)
{
   size_t i;

   if (!isfinite(params->rate_enter_rad_s) ||
       !isfinite(params->rate_exit_rad_s) ||
       !isfinite(params->pulse_high_s) ||
       !isfinite(params->pulse_hold_s) ||
       params->rate_exit_rad_s < 0.0 ||
       params->rate_enter_rad_s <= params->rate_exit_rad_s ||
       params->pulse_hold_s < 0.0 ||
       params->pulse_high_s < params->pulse_hold_s ||
       !BinaryFlag(params->enabled))
      return 0;

   for (i = 0u; i < 3u; ++i) {
      if (!isfinite(params->reference_rate_b_rad_s[i]) ||
          !BinaryFlag(params->axis_enabled[i]) ||
          !BinaryFlag(params->safety_permit[i]))
         return 0;
   }
   return 1;
}

void gnc_thruster_rate_damping_init(
   gnc_thruster_rate_damping_state *state)
{
   size_t i;

   if (state == NULL) return;
   for (i = 0u; i < 3u; ++i) state->firing_latch[i] = 0;
}

int gnc_thruster_rate_damping_step(
   const gnc_thruster_rate_damping_input *input,
   const gnc_thruster_rate_damping_params *params,
   gnc_thruster_rate_damping_state *state,
   gnc_thruster_rate_damping_output *output)
{
   gnc_thruster_rate_damping_state next_state;
   gnc_thruster_rate_damping_output next_output;
   size_t i;

   if (input == NULL || params == NULL || state == NULL || output == NULL)
      return GNC_STATUS_BAD_ARGUMENT;
   if (!isfinite(input->sample_time_s) || input->sample_time_s <= 0.0 ||
       !CanonicalParametersValid(params) ||
       params->pulse_high_s > input->sample_time_s)
      return GNC_STATUS_BAD_ARGUMENT;

   next_state = *state;
   for (i = 0u; i < 3u; ++i) {
      double error;
      double magnitude;
      double pulse = 0.0;

      if (!BinaryFlag(state->firing_latch[i]) ||
          !isfinite(input->omega_bn_b_rad_s[i]))
         return GNC_STATUS_BAD_ARGUMENT;

      error = input->omega_bn_b_rad_s[i] -
              params->reference_rate_b_rad_s[i];
      magnitude = fabs(error);

      if (!params->enabled || !params->axis_enabled[i] ||
          !params->safety_permit[i]) {
         next_state.firing_latch[i] = 0;
      }
      else if (magnitude >= params->rate_enter_rad_s) {
         next_state.firing_latch[i] = 1;
         pulse = params->pulse_high_s;
      }
      else if (magnitude <= params->rate_exit_rad_s) {
         next_state.firing_latch[i] = 0;
      }
      else if (state->firing_latch[i]) {
         pulse = params->pulse_hold_s;
      }

      if (error > 0.0) pulse = -pulse;
      next_output.signed_axis_pulse_s[i] = pulse;
      next_output.firing_latch[i] = next_state.firing_latch[i];
   }

   *state = next_state;
   *output = next_output;
   return GNC_STATUS_OK;
}
