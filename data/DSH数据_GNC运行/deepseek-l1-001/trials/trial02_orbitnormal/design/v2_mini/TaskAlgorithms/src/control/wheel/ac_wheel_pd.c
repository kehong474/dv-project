#include "gnc/control/wheel/ac_wheel_pd.h"

#include <math.h>
#include <stddef.h>
#include <string.h>

static int FiniteVector(const double *value, size_t count)
{
   size_t i;
   if (value == NULL) return 0;
   for (i = 0u; i < count; ++i)
      if (!isfinite(value[i])) return 0;
   return 1;
}

static int NormalizeQuaternion(const double source[4], double normalized[4])
{
   double norm;
   size_t i;

   if (!FiniteVector(source, 4u)) return 0;
   norm = sqrt(source[0] * source[0] + source[1] * source[1] +
               source[2] * source[2] + source[3] * source[3]);
   if (!isfinite(norm) || norm <= 1.0e-12) return 0;
   for (i = 0u; i < 4u; ++i) normalized[i] = source[i] / norm;
   return 1;
}

static void PrincipalErrorQuaternion(const double measured_q_bn[4],
                                     const double reference_q_bn[4],
                                     double error_q[4])
{
   error_q[0] = measured_q_bn[3] * reference_q_bn[0] -
                measured_q_bn[0] * reference_q_bn[3] -
                measured_q_bn[1] * reference_q_bn[2] +
                measured_q_bn[2] * reference_q_bn[1];
   error_q[1] = measured_q_bn[3] * reference_q_bn[1] +
                measured_q_bn[0] * reference_q_bn[2] -
                measured_q_bn[1] * reference_q_bn[3] -
                measured_q_bn[2] * reference_q_bn[0];
   error_q[2] = measured_q_bn[3] * reference_q_bn[2] -
                measured_q_bn[0] * reference_q_bn[1] +
                measured_q_bn[1] * reference_q_bn[0] -
                measured_q_bn[2] * reference_q_bn[3];
   error_q[3] = measured_q_bn[0] * reference_q_bn[0] +
                measured_q_bn[1] * reference_q_bn[1] +
                measured_q_bn[2] * reference_q_bn[2] +
                measured_q_bn[3] * reference_q_bn[3];
   if (error_q[3] < 0.0) {
      size_t i;
      for (i = 0u; i < 4u; ++i) error_q[i] = -error_q[i];
   }
}

void gnc_ac_wheel_pd_init(gnc_ac_wheel_pd_state *state)
{
   if (state != NULL) memset(state, 0, sizeof(*state));
}

int gnc_ac_wheel_pd_step(
   const gnc_ac_wheel_pd_input *input,
   const gnc_ac_wheel_pd_params *params,
   gnc_ac_wheel_pd_state *state,
   gnc_ac_wheel_pd_output *output)
{
   gnc_ac_wheel_pd_output next_output;
   double measured_q_bn[4];
   double reference_q_bn[4];
   double error_q[4];
   size_t i;

   if (input == NULL || params == NULL || state == NULL || output == NULL ||
       !NormalizeQuaternion(input->measured_q_bn_scalar_last, measured_q_bn) ||
       !NormalizeQuaternion(params->reference_q_bn, reference_q_bn) ||
       !FiniteVector(params->reference_rate_b_rad_s, 3u) ||
       !FiniteVector(input->omega_bn_b_rad_s, 3u) ||
       !FiniteVector(state->attitude_error_integral_s, 3u) ||
       !isfinite(input->sample_time_s) || input->sample_time_s <= 0.0 ||
       !FiniteVector(params->kp_nm, 3u) ||
       !FiniteVector(params->kd_nms, 3u))
      return GNC_STATUS_BAD_ARGUMENT;
   for (i = 0u; i < 3u; ++i)
      if (params->kp_nm[i] < 0.0 || params->kd_nms[i] < 0.0)
         return GNC_STATUS_BAD_ARGUMENT;

   PrincipalErrorQuaternion(measured_q_bn, reference_q_bn, error_q);
   for (i = 0u; i < 3u; ++i) {
      const double rate_error_rad_s = params->reference_rate_b_rad_s[i] -
                                      input->omega_bn_b_rad_s[i];
      next_output.control_torque_b_nm[i] =
         params->kp_nm[i] * error_q[i] +
         params->kd_nms[i] * rate_error_rad_s;
      if (!isfinite(next_output.control_torque_b_nm[i]))
         return GNC_STATUS_BAD_ARGUMENT;
   }
    *output = next_output;
    return GNC_STATUS_OK;
}
