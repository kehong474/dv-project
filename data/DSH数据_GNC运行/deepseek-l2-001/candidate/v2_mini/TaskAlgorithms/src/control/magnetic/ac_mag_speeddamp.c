#include "gnc/control/magnetic/ac_mag_speeddamp.h"

#include <math.h>
#include <stddef.h>
#include <string.h>

static int Finite3(const double value[3])
{
   return value != NULL && isfinite(value[0]) && isfinite(value[1]) &&
      isfinite(value[2]);
}

int gnc_ac_mag_speeddamp_step(
   const gnc_ac_mag_speeddamp_input *input,
   const gnc_ac_mag_speeddamp_params *params,
   gnc_ac_mag_speeddamp_output *output)
{
   gnc_ac_mag_speeddamp_output candidate;
   size_t i;

   if (input == NULL || params == NULL || output == NULL ||
       !Finite3(input->magnetic_field_derivative_b_t_s) ||
       !isfinite(params->p0_a_m2) || params->p0_a_m2 < 0.0)
      return GNC_STATUS_BAD_ARGUMENT;

   memset(&candidate, 0, sizeof(candidate));
   for (i = 0u; i < 3u; ++i) {
      const double bdot_b_t_s = input->magnetic_field_derivative_b_t_s[i];
      candidate.magnetic_field_derivative_b_t_s[i] = bdot_b_t_s;
      if (params->p0_a_m2 > 0.0 && bdot_b_t_s != 0.0)
         candidate.magnetic_moment_cmd_b_a_m2[i] =
            bdot_b_t_s > 0.0 ? -params->p0_a_m2 : params->p0_a_m2;
   }
   *output = candidate;
   return GNC_STATUS_OK;
}
