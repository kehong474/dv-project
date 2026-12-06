#include "gnc/control/magnetic/ac_mag_safe.h"

#include <math.h>
#include <stddef.h>
#include <string.h>

#define GNC_PI 3.14159265358979323846

static double Clamp(double value, double lower, double upper)
{
   if (value < lower) return lower;
   if (value > upper) return upper;
   return value;
}

static double Norm3(const double vector[3])
{
   return hypot(hypot(vector[0], vector[1]), vector[2]);
}

static double Dot3(const double left[3], const double right[3])
{
   return left[0] * right[0] + left[1] * right[1] +
          left[2] * right[2];
}

static void Cross3(const double left[3], const double right[3], double result[3])
{
   result[0] = left[1] * right[2] - left[2] * right[1];
   result[1] = left[2] * right[0] - left[0] * right[2];
   result[2] = left[0] * right[1] - left[1] * right[0];
}

static int Finite3(const double vector[3])
{
   return isfinite(vector[0]) && isfinite(vector[1]) && isfinite(vector[2]);
}

static int Normalize3(const double vector[3], double unit[3])
{
   const double norm = Norm3(vector);
   size_t i;
   if (!isfinite(norm) || norm <= 1.0e-15) {
      memset(unit, 0, 3u * sizeof(double));
      return 0;
   }
   for (i = 0u; i < 3u; ++i) unit[i] = vector[i] / norm;
   return 1;
}

static int ParametersValid(const gnc_ac_mag_safe_params *params)
{
   size_t i;
   if (params == NULL || !isfinite(params->sample_time_s) ||
       params->sample_time_s <= 0.0 || !isfinite(params->dipole_limit_a_m2) ||
       params->dipole_limit_a_m2 <= 0.0 ||
       !isfinite(params->feedback_gain_damping) ||
       !isfinite(params->reference_rate_gain_damping) ||
       !isfinite(params->feedback_gain_capture) ||
       !isfinite(params->reference_rate_gain_capture) ||
       !isfinite(params->sun_capture_gain) ||
       !isfinite(params->angle_gate_low_deg) ||
       !isfinite(params->angle_gate_high_deg) ||
       (params->wheel_bias_established != 0 &&
        params->wheel_bias_established != 1) ||
       params->angle_gate_low_deg < 0.0 ||
       params->angle_gate_high_deg > 180.0 ||
       params->angle_gate_low_deg > params->angle_gate_high_deg)
      return 0;
   for (i = 0u; i < 3u; ++i)
      if (!isfinite(params->reference_rate_body_rad_s[i]) ||
          !isfinite(params->target_sun_axis_body[i])) return 0;
   return Norm3(params->target_sun_axis_body) > 1.0e-12;
}

void gnc_ac_mag_safe_init(gnc_ac_mag_safe_state *state)
{
   if (state != NULL) memset(state, 0, sizeof(*state));
}

int gnc_ac_mag_safe_step(
   const gnc_ac_mag_safe_input *input,
   const gnc_ac_mag_safe_params *params,
   gnc_ac_mag_safe_state *state,
   gnc_ac_mag_safe_output *output)
{
   gnc_ac_mag_safe_state next;
   gnc_ac_mag_safe_output candidate;
   double sun_b_unit[3], target_unit[3], sun_cross_target[3];
   double sun_error_direction_b[3], b_unit[3];
   double feedback_b_t_s[3];
   double reference_rate_cross_b[3], sun_cross_b[3];
   double continuous[3];
   double sun_angle_rad = 0.0, field_angle_deg = 0.0;
   double feedback_gain, reference_rate_gain;
   int sun_valid, field_valid, capture_branch = 0;
   size_t i;

   if (input == NULL || state == NULL || output == NULL ||
       !ParametersValid(params) ||
       !input->magnetic_field_valid ||
       (input->magnetic_field_valid != 1) ||
       (input->sun_vector_valid != 0 && input->sun_vector_valid != 1) ||
       (input->rate_valid != 0 && input->rate_valid != 1) ||
       (input->use_external_bdot != 0 && input->use_external_bdot != 1) ||
       !Finite3(input->magnetic_field_b_t))
      return GNC_STATUS_BAD_ARGUMENT;

   if (input->use_external_bdot) {
      if (!Finite3(input->magnetic_field_derivative_b_t_s))
         return GNC_STATUS_BAD_ARGUMENT;
      memcpy(feedback_b_t_s, input->magnetic_field_derivative_b_t_s,
             sizeof(feedback_b_t_s));
   }
   else {
      if (!input->rate_valid || !Finite3(input->omega_bn_b_rad_s))
         return GNC_STATUS_BAD_ARGUMENT;
      Cross3(input->magnetic_field_b_t, input->omega_bn_b_rad_s,
             feedback_b_t_s);
   }

   if (input->sun_vector_valid && !Finite3(input->sun_vector_b_unit))
      return GNC_STATUS_BAD_ARGUMENT;

   next = *state;
   memset(&candidate, 0, sizeof(candidate));
   field_valid = Normalize3(input->magnetic_field_b_t, b_unit);
   sun_valid = input->sun_vector_valid &&
               Normalize3(input->sun_vector_b_unit, sun_b_unit);
   (void)Normalize3(params->target_sun_axis_body, target_unit);

   if (sun_valid) {
      sun_angle_rad = acos(Clamp(Dot3(target_unit, sun_b_unit), -1.0, 1.0));
      Cross3(target_unit, sun_b_unit, sun_cross_target);
      if (params->wheel_bias_established)
         Cross3(sun_cross_target, target_unit, sun_error_direction_b);
      else
         memcpy(sun_error_direction_b, sun_cross_target,
                sizeof(sun_error_direction_b));
      if (!Normalize3(sun_error_direction_b, sun_error_direction_b))
         memset(sun_error_direction_b, 0, sizeof(sun_error_direction_b));
   }
   else {
      memset(sun_error_direction_b, 0, sizeof(sun_error_direction_b));
   }

   memcpy(next.last_magnetic_field_body_t,
          input->magnetic_field_b_t,
          sizeof(next.last_magnetic_field_body_t));
   next.magnetic_field_initialized = 1;

   if (sun_valid && field_valid &&
       Normalize3(sun_error_direction_b, sun_error_direction_b)) {
      field_angle_deg = acos(Clamp(Dot3(sun_error_direction_b, b_unit),
                                  -1.0, 1.0)) * 180.0 / GNC_PI;
      capture_branch = field_angle_deg >= params->angle_gate_low_deg &&
                       field_angle_deg <= params->angle_gate_high_deg;
   }

   Cross3(params->reference_rate_body_rad_s,
          input->magnetic_field_b_t, reference_rate_cross_b);
   if (capture_branch)
      Cross3(sun_error_direction_b, input->magnetic_field_b_t, sun_cross_b);
   else
      memset(sun_cross_b, 0, sizeof(sun_cross_b));

   feedback_gain = capture_branch ? params->feedback_gain_capture :
                                    params->feedback_gain_damping;
   reference_rate_gain = capture_branch ?
      params->reference_rate_gain_capture :
      params->reference_rate_gain_damping;
   for (i = 0u; i < 3u; ++i) {
      candidate.candidate_moment_1[i] = -feedback_gain * feedback_b_t_s[i];
      candidate.candidate_moment_2[i] =
         -reference_rate_gain * reference_rate_cross_b[i];
      candidate.candidate_moment_3[i] = capture_branch ?
         -params->sun_capture_gain * sun_angle_rad * sun_cross_b[i] : 0.0;
      continuous[i] = candidate.candidate_moment_1[i] +
                      candidate.candidate_moment_2[i] +
                      candidate.candidate_moment_3[i];
      continuous[i] = Clamp(continuous[i], -params->dipole_limit_a_m2,
                            params->dipole_limit_a_m2);
      next.magnetic_moment_a_m2[i] = continuous[i];
      next.candidate_moment_1[i] = candidate.candidate_moment_1[i];
      next.candidate_moment_2[i] = candidate.candidate_moment_2[i];
      next.candidate_moment_3[i] = candidate.candidate_moment_3[i];
   }
   next.field_angle_deg = field_angle_deg;
   next.control_mode = capture_branch;

   for (i = 0u; i < 3u; ++i) {
      candidate.candidate_moment_1[i] = next.candidate_moment_1[i];
      candidate.candidate_moment_2[i] = next.candidate_moment_2[i];
      candidate.candidate_moment_3[i] = next.candidate_moment_3[i];
   }
   memcpy(candidate.magnetic_moment_a_m2, next.magnetic_moment_a_m2,
          sizeof(candidate.magnetic_moment_a_m2));

   candidate.diagnostics[0] = next.field_angle_deg;
   candidate.diagnostics[1] = sun_angle_rad * 180.0 / GNC_PI;
   candidate.diagnostics[2] = (double)next.control_mode;
   candidate.diagnostics[3] = params->angle_gate_low_deg;
   candidate.diagnostics[4] = params->angle_gate_high_deg;

   if (!Finite3(candidate.magnetic_moment_a_m2) ||
       !Finite3(candidate.candidate_moment_1) ||
       !Finite3(candidate.candidate_moment_2) ||
       !Finite3(candidate.candidate_moment_3))
      return GNC_STATUS_BAD_ARGUMENT;
   for (i = 0u; i < 5u; ++i)
      if (!isfinite(candidate.diagnostics[i])) return GNC_STATUS_BAD_ARGUMENT;

   *state = next;
   *output = candidate;
   return GNC_STATUS_OK;
}
