#include "gnc/control/magnetic/ac_mag_unload.h"

#include <math.h>
#include <stddef.h>
#include <string.h>

static int Finite3(const double value[3])
{
   return value != NULL && isfinite(value[0]) && isfinite(value[1]) &&
          isfinite(value[2]);
}

int gnc_ac_mag_unload_step(
   const gnc_ac_mag_unload_input *input,
   const gnc_ac_mag_unload_params *params,
   gnc_ac_mag_unload_output *output)
{
   gnc_ac_mag_unload_output next;
   double field_norm_squared;
   size_t i;

   if (input == NULL || params == NULL || output == NULL ||
       !Finite3(input->wheel_momentum_reference_b_nms) ||
       !Finite3(input->wheel_momentum_b_nms) ||
       !Finite3(input->magnetic_field_b_t) ||
       !isfinite(params->unload_gain_per_s) ||
       params->unload_gain_per_s < 0.0 ||
       !isfinite(params->magnetic_field_min_t) ||
       params->magnetic_field_min_t < 0.0)
      return GNC_STATUS_BAD_ARGUMENT;

   memset(&next, 0, sizeof(next));
   for (i = 0u; i < 3u; ++i)
      next.momentum_error_b_nms[i] = input->wheel_momentum_b_nms[i] -
                                     input->wheel_momentum_reference_b_nms[i];

   field_norm_squared = input->magnetic_field_b_t[0] *
                           input->magnetic_field_b_t[0] +
                        input->magnetic_field_b_t[1] *
                           input->magnetic_field_b_t[1] +
                        input->magnetic_field_b_t[2] *
                           input->magnetic_field_b_t[2];
   next.magnetic_field_norm_t = sqrt(field_norm_squared);

   if (next.magnetic_field_norm_t >= params->magnetic_field_min_t &&
       field_norm_squared > 0.0) {
      const double scale = -params->unload_gain_per_s / field_norm_squared;
      next.dipole_b_a_m2[0] = scale *
         (input->magnetic_field_b_t[1] * next.momentum_error_b_nms[2] -
          input->magnetic_field_b_t[2] * next.momentum_error_b_nms[1]);
      next.dipole_b_a_m2[1] = scale *
         (input->magnetic_field_b_t[2] * next.momentum_error_b_nms[0] -
          input->magnetic_field_b_t[0] * next.momentum_error_b_nms[2]);
      next.dipole_b_a_m2[2] = scale *
         (input->magnetic_field_b_t[0] * next.momentum_error_b_nms[1] -
          input->magnetic_field_b_t[1] * next.momentum_error_b_nms[0]);
   }

   if (!Finite3(next.dipole_b_a_m2) ||
       !isfinite(next.magnetic_field_norm_t))
      return GNC_STATUS_BAD_ARGUMENT;

   *output = next;
   return GNC_STATUS_OK;
}
