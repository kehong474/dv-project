#include "gnc/guidance/vector_frame_guidance.h"

#include <math.h>
#include <stddef.h>
#include <string.h>

#define GNC_VECTOR_FRAME_EPSILON 1.0e-12

static double Dot3(const double first[3], const double second[3])
{
   return first[0] * second[0] + first[1] * second[1] +
      first[2] * second[2];
}

static double Norm3(const double value[3])
{
   return sqrt(Dot3(value, value));
}

static int Normalize3(double value[3])
{
   double norm = Norm3(value);
   size_t i;

   if (!isfinite(norm) || norm <= GNC_VECTOR_FRAME_EPSILON) return 0;
   for (i = 0u; i < 3u; ++i) value[i] /= norm;
   return 1;
}

static void Cross3(const double first[3], const double second[3],
                   double result[3])
{
   result[0] = first[1] * second[2] - first[2] * second[1];
   result[1] = first[2] * second[0] - first[0] * second[2];
   result[2] = first[0] * second[1] - first[1] * second[0];
}

static double ProjectAndNormalize(const double source[3],
                                  const double normal[3], double result[3])
{
   double projection;
   double norm;
   size_t i;

   memcpy(result, source, 3u * sizeof(double));
   if (!Normalize3(result)) return 0.0;
   projection = Dot3(result, normal);
   for (i = 0u; i < 3u; ++i) result[i] -= projection * normal[i];
   norm = Norm3(result);
   if (!isfinite(norm) || norm <= GNC_VECTOR_FRAME_EPSILON) return 0.0;
   for (i = 0u; i < 3u; ++i) result[i] /= norm;
   return norm;
}

static int SelectCanonicalSecondary(const double primary[3], double result[3])
{
   size_t index = 0u;

   if (fabs(primary[1]) < fabs(primary[index])) index = 1u;
   if (fabs(primary[2]) < fabs(primary[index])) index = 2u;
   result[0] = 0.0;
   result[1] = 0.0;
   result[2] = 0.0;
   result[index] = 1.0;
   return ProjectAndNormalize(result, primary, result) > 0.0;
}

static int QuaternionFromDcm(const double matrix[3][3], double q[4])
{
   double candidate[4];
   double norm;
   size_t largest = 0u;
   size_t i;

   candidate[0] = 1.0 + matrix[0][0] - matrix[1][1] - matrix[2][2];
   candidate[1] = 1.0 - matrix[0][0] + matrix[1][1] - matrix[2][2];
   candidate[2] = 1.0 - matrix[0][0] - matrix[1][1] + matrix[2][2];
   candidate[3] = 1.0 + matrix[0][0] + matrix[1][1] + matrix[2][2];
   for (i = 1u; i < 4u; ++i)
      if (candidate[i] > candidate[largest]) largest = i;
   if (!isfinite(candidate[largest]) || candidate[largest] <= 1.0e-15)
      return 0;
   q[largest] = 0.5 * sqrt(candidate[largest]);
   if (largest == 0u) {
      q[1] = (matrix[0][1] + matrix[1][0]) / (4.0 * q[0]);
      q[2] = (matrix[0][2] + matrix[2][0]) / (4.0 * q[0]);
      q[3] = (matrix[1][2] - matrix[2][1]) / (4.0 * q[0]);
   }
   else if (largest == 1u) {
      q[0] = (matrix[0][1] + matrix[1][0]) / (4.0 * q[1]);
      q[2] = (matrix[1][2] + matrix[2][1]) / (4.0 * q[1]);
      q[3] = (matrix[2][0] - matrix[0][2]) / (4.0 * q[1]);
   }
   else if (largest == 2u) {
      q[0] = (matrix[0][2] + matrix[2][0]) / (4.0 * q[2]);
      q[1] = (matrix[1][2] + matrix[2][1]) / (4.0 * q[2]);
      q[3] = (matrix[0][1] - matrix[1][0]) / (4.0 * q[2]);
   }
   else {
      q[0] = (matrix[1][2] - matrix[2][1]) / (4.0 * q[3]);
      q[1] = (matrix[2][0] - matrix[0][2]) / (4.0 * q[3]);
      q[2] = (matrix[0][1] - matrix[1][0]) / (4.0 * q[3]);
   }
   norm = sqrt(q[0] * q[0] + q[1] * q[1] + q[2] * q[2] + q[3] * q[3]);
   if (!isfinite(norm) || norm <= GNC_VECTOR_FRAME_EPSILON) return 0;
   for (i = 0u; i < 4u; ++i) q[i] /= norm;
   return 1;
}

static void ReferenceRate(const double q[4], const double previous[4],
                          double sample_time_s, double rate[3])
{
   double derivative[4];
   size_t i;

   for (i = 0u; i < 4u; ++i)
      derivative[i] = (q[i] - previous[i]) / sample_time_s;
   rate[0] = 2.0 * (q[3] * derivative[0] + q[2] * derivative[1] -
                     q[1] * derivative[2] - q[0] * derivative[3]);
   rate[1] = 2.0 * (-q[2] * derivative[0] + q[3] * derivative[1] +
                     q[0] * derivative[2] - q[1] * derivative[3]);
   rate[2] = 2.0 * (q[1] * derivative[0] - q[0] * derivative[1] +
                     q[3] * derivative[2] - q[2] * derivative[3]);
}

static int ParamsValid(const gnc_vector_frame_guidance_params *params,
                       double primary_b[3], double secondary_b[3])
{
   double projection;
   size_t i;

   if (params == NULL || !isfinite(params->sample_time_s) ||
       params->sample_time_s <= 0.0 ||
       !isfinite(params->projection_enter_threshold) ||
       !isfinite(params->projection_exit_threshold) ||
       params->projection_enter_threshold <= 0.0 ||
       params->projection_exit_threshold < params->projection_enter_threshold ||
       params->projection_exit_threshold > 1.0 ||
       !isfinite(params->maximum_reference_rate_rad_s) ||
       params->maximum_reference_rate_rad_s < 0.0 ||
       !isfinite(params->maximum_reference_acceleration_rad_s2) ||
       params->maximum_reference_acceleration_rad_s2 < 0.0)
      return 0;
   for (i = 0u; i < 3u; ++i) {
      primary_b[i] = params->primary_axis_b[i];
      secondary_b[i] = params->secondary_axis_b[i];
   }
   if (!Normalize3(primary_b) || !Normalize3(secondary_b)) return 0;
   projection = Dot3(secondary_b, primary_b);
   for (i = 0u; i < 3u; ++i)
      secondary_b[i] -= projection * primary_b[i];
   return Normalize3(secondary_b);
}

static int StateValid(const gnc_vector_frame_guidance_state *state)
{
   size_t i;

   if (state == NULL || (state->initialized != 0 && state->initialized != 1) ||
       (state->projection_degraded != 0 && state->projection_degraded != 1))
      return 0;
   for (i = 0u; i < 3u; ++i)
      if (!isfinite(state->previous_secondary_n_unit[i]) ||
          !isfinite(state->previous_rate_b_rad_s[i])) return 0;
   for (i = 0u; i < 4u; ++i)
      if (!isfinite(state->previous_q_bn_scalar_last[i])) return 0;
   return 1;
}

static int LimitNorm(double value[3], double maximum)
{
   double norm = Norm3(value);
   size_t i;

   if (!isfinite(norm)) return -1;
   if (maximum <= 0.0 || norm <= maximum) return 0;
   for (i = 0u; i < 3u; ++i) value[i] *= maximum / norm;
   return 1;
}

void gnc_vector_frame_guidance_init(gnc_vector_frame_guidance_state *state)
{
   if (state == NULL) return;
   memset(state, 0, sizeof(*state));
   state->previous_q_bn_scalar_last[3] = 1.0;
}

int gnc_vector_frame_guidance_step(
   const gnc_vector_frame_guidance_input *input,
   const gnc_vector_frame_guidance_params *params,
   gnc_vector_frame_guidance_state *state,
   gnc_vector_frame_guidance_output *output)
{
   gnc_vector_frame_guidance_state next_state;
   gnc_vector_frame_guidance_output next_output;
   double primary_b[3], secondary_b[3], transverse_b[3];
   double primary_n[3], preferred_secondary_n[3], secondary_n[3];
   double transverse_n[3], matrix[3][3], dot = 0.0;
   double rate_delta[3];
   int preferred_available;
   int use_preferred;
   int limit_result;
   size_t row;
   size_t column;

   if (input == NULL || output == NULL ||
       !ParamsValid(params, primary_b, secondary_b) || !StateValid(state))
      return GNC_STATUS_BAD_ARGUMENT;
   for (column = 0u; column < 3u; ++column) {
      primary_n[column] = input->primary_reference_n[column];
      preferred_secondary_n[column] = input->secondary_reference_n[column];
      if (!isfinite(primary_n[column]) ||
          !isfinite(preferred_secondary_n[column]))
         return GNC_STATUS_BAD_ARGUMENT;
   }
   if (!Normalize3(primary_n)) return GNC_STATUS_BAD_ARGUMENT;
   memset(&next_output, 0, sizeof(next_output));
   next_state = *state;

   next_output.preferred_projection_norm = ProjectAndNormalize(
      preferred_secondary_n, primary_n, preferred_secondary_n);
   preferred_available = next_output.preferred_projection_norm > 0.0;
   if (!state->initialized || !state->projection_degraded)
      use_preferred = preferred_available &&
         next_output.preferred_projection_norm >=
            params->projection_enter_threshold;
   else
      use_preferred = preferred_available &&
         next_output.preferred_projection_norm >=
            params->projection_exit_threshold;

   if (use_preferred) {
      memcpy(secondary_n, preferred_secondary_n, sizeof(secondary_n));
      next_state.projection_degraded = 0;
   }
   else {
      next_state.projection_degraded = 1;
      if (!state->initialized || ProjectAndNormalize(
             state->previous_secondary_n_unit, primary_n, secondary_n) <= 0.0) {
         if (!SelectCanonicalSecondary(primary_n, secondary_n))
            return GNC_STATUS_BAD_ARGUMENT;
      }
   }

   Cross3(primary_b, secondary_b, transverse_b);
   Cross3(primary_n, secondary_n, transverse_n);
   if (!Normalize3(transverse_b) || !Normalize3(transverse_n))
      return GNC_STATUS_BAD_ARGUMENT;
   for (row = 0u; row < 3u; ++row)
      for (column = 0u; column < 3u; ++column)
         matrix[row][column] =
            primary_b[row] * primary_n[column] +
            secondary_b[row] * secondary_n[column] +
            transverse_b[row] * transverse_n[column];
   if (!QuaternionFromDcm(matrix, next_output.reference_q_bn_scalar_last))
      return GNC_STATUS_BAD_ARGUMENT;

   if (state->initialized) {
      for (column = 0u; column < 4u; ++column)
         dot += next_output.reference_q_bn_scalar_last[column] *
            state->previous_q_bn_scalar_last[column];
      if (dot < 0.0)
         for (column = 0u; column < 4u; ++column)
            next_output.reference_q_bn_scalar_last[column] =
               -next_output.reference_q_bn_scalar_last[column];
      ReferenceRate(next_output.reference_q_bn_scalar_last,
         state->previous_q_bn_scalar_last, params->sample_time_s,
         next_output.reference_rate_b_rad_s);
      limit_result = LimitNorm(next_output.reference_rate_b_rad_s,
                               params->maximum_reference_rate_rad_s);
      if (limit_result < 0) return GNC_STATUS_BAD_ARGUMENT;
      next_output.rate_limited = limit_result;
      for (column = 0u; column < 3u; ++column)
         rate_delta[column] = next_output.reference_rate_b_rad_s[column] -
            state->previous_rate_b_rad_s[column];
      limit_result = LimitNorm(rate_delta,
         params->maximum_reference_acceleration_rad_s2 * params->sample_time_s);
      if (limit_result < 0) return GNC_STATUS_BAD_ARGUMENT;
      next_output.acceleration_limited = limit_result;
      for (column = 0u; column < 3u; ++column) {
         next_output.reference_rate_b_rad_s[column] =
            state->previous_rate_b_rad_s[column] + rate_delta[column];
         next_output.reference_acceleration_b_rad_s2[column] =
            rate_delta[column] / params->sample_time_s;
      }
   }
   memcpy(next_output.selected_secondary_n_unit, secondary_n,
          sizeof(next_output.selected_secondary_n_unit));
   next_output.projection_degraded = next_state.projection_degraded;
   memcpy(next_state.previous_q_bn_scalar_last,
          next_output.reference_q_bn_scalar_last,
          sizeof(next_state.previous_q_bn_scalar_last));
   memcpy(next_state.previous_secondary_n_unit, secondary_n,
          sizeof(next_state.previous_secondary_n_unit));
   memcpy(next_state.previous_rate_b_rad_s,
          next_output.reference_rate_b_rad_s,
          sizeof(next_state.previous_rate_b_rad_s));
   next_state.initialized = 1;
   *state = next_state;
   *output = next_output;
   return GNC_STATUS_OK;
}
