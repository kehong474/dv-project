#include "gnc/control/wheel/ac_wheel_speed.h"

#include <math.h>
#include <string.h>

#define GNC_WHEEL_PI 3.14159265358979323846

static int Invert3(const double matrix[9], double inverse[9])
{
   const double determinant =
      matrix[0] * (matrix[4] * matrix[8] - matrix[5] * matrix[7]) -
      matrix[1] * (matrix[3] * matrix[8] - matrix[5] * matrix[6]) +
      matrix[2] * (matrix[3] * matrix[7] - matrix[4] * matrix[6]);
   double scale = 0.0;
   size_t i;

   for (i = 0u; i < 9u; ++i) scale = fmax(scale, fabs(matrix[i]));
   if (!isfinite(determinant) || !(scale > 0.0) ||
       fabs(determinant) <= 1.0e-12 * scale * scale * scale)
      return 0;
   inverse[0] = (matrix[4] * matrix[8] - matrix[5] * matrix[7]) / determinant;
   inverse[1] = (matrix[2] * matrix[7] - matrix[1] * matrix[8]) / determinant;
   inverse[2] = (matrix[1] * matrix[5] - matrix[2] * matrix[4]) / determinant;
   inverse[3] = (matrix[5] * matrix[6] - matrix[3] * matrix[8]) / determinant;
   inverse[4] = (matrix[0] * matrix[8] - matrix[2] * matrix[6]) / determinant;
   inverse[5] = (matrix[2] * matrix[3] - matrix[0] * matrix[5]) / determinant;
   inverse[6] = (matrix[3] * matrix[7] - matrix[4] * matrix[6]) / determinant;
   inverse[7] = (matrix[1] * matrix[6] - matrix[0] * matrix[7]) / determinant;
   inverse[8] = (matrix[0] * matrix[4] - matrix[1] * matrix[3]) / determinant;
   return 1;
}

static int ValidWheel(const gnc_wheel_feedback *wheel)
{
   const double norm = sqrt(wheel->axis_b_unit[0] * wheel->axis_b_unit[0] +
                            wheel->axis_b_unit[1] * wheel->axis_b_unit[1] +
                            wheel->axis_b_unit[2] * wheel->axis_b_unit[2]);
   return isfinite(norm) && fabs(norm - 1.0) <= 1.0e-6 &&
      isfinite(wheel->speed_rad_s) && isfinite(wheel->speed_rpm) &&
      isfinite(wheel->speed_quantized_rpm) && isfinite(wheel->momentum_nms) &&
      isfinite(wheel->inertia_kg_m2) && wheel->inertia_kg_m2 > 0.0 &&
      isfinite(wheel->torque_limit_nm) && wheel->torque_limit_nm > 0.0 &&
      isfinite(wheel->momentum_limit_nms) && wheel->momentum_limit_nms > 0.0;
}

static int ProjectNullspace(const gnc_wheel_feedback *wheels,
                            size_t count, const double *raw,
                            double *projected)
{
   double gram[9] = {0.0};
   double inverse[9];
   double body[3] = {0.0, 0.0, 0.0};
   double multiplier[3] = {0.0, 0.0, 0.0};
   size_t wheel;
   size_t row;
   size_t column;

   for (wheel = 0u; wheel < count; ++wheel) {
      for (row = 0u; row < 3u; ++row) {
         body[row] += wheels[wheel].axis_b_unit[row] * raw[wheel];
         for (column = 0u; column < 3u; ++column)
            gram[3u * row + column] += wheels[wheel].axis_b_unit[row] *
               wheels[wheel].axis_b_unit[column];
      }
   }
   if (!Invert3(gram, inverse)) return 0;
   for (row = 0u; row < 3u; ++row)
      for (column = 0u; column < 3u; ++column)
         multiplier[row] += inverse[3u * row + column] * body[column];
   for (wheel = 0u; wheel < count; ++wheel) {
      double correction = 0.0;
      for (row = 0u; row < 3u; ++row)
         correction += wheels[wheel].axis_b_unit[row] * multiplier[row];
      projected[wheel] = raw[wheel] - correction;
   }
   return 1;
}

void gnc_ac_wheel_speed_init(gnc_ac_wheel_speed_state *state)
{
   if (state != NULL) memset(state, 0, sizeof(*state));
}

int gnc_ac_wheel_speed_step(
   const gnc_ac_wheel_speed_input *input,
   const gnc_ac_wheel_speed_params *params,
   gnc_ac_wheel_speed_state *state,
   gnc_ac_wheel_speed_output *output)
{
   gnc_ac_wheel_speed_state next;
   gnc_ac_wheel_speed_output candidate;
   double raw[GNC_AC_WHEEL_SPEED_MAX_WHEELS] = {0.0};
   double requested[GNC_AC_WHEEL_SPEED_MAX_WHEELS] = {0.0};
   double scale = 1.0;
   size_t i;
   size_t row;

   if (input == NULL || input->reference_rpm == NULL || params == NULL ||
       state == NULL || output == NULL || input->wheels == NULL ||
       input->reference_count == 0u ||
       input->reference_count > GNC_AC_WHEEL_SPEED_MAX_WHEELS ||
       input->wheel_count != input->reference_count ||
       !isfinite(input->sample_time_s) || input->sample_time_s <= 0.0 ||
       !isfinite(params->kp_nm_per_rpm) || params->kp_nm_per_rpm < 0.0 ||
       !isfinite(params->ki_nm_per_rpm_s) ||
       params->ki_nm_per_rpm_s < 0.0 ||
       !isfinite(params->integral_limit_rpm_s) ||
       params->integral_limit_rpm_s < 0.0 ||
       !isfinite(params->momentum_limit_fraction) ||
       params->momentum_limit_fraction <= 0.0 ||
       params->momentum_limit_fraction > 1.0 ||
       (params->kp_nm_per_rpm == 0.0 &&
        params->ki_nm_per_rpm_s == 0.0) ||
       (params->feedback_source != GNC_WHEEL_SPEED_FEEDBACK_CONTINUOUS_SI &&
        params->feedback_source != GNC_WHEEL_SPEED_FEEDBACK_QUANTIZED_DISPLAY) ||
       (params->project_to_nullspace && input->reference_count < 4u))
      return GNC_STATUS_BAD_ARGUMENT;

   next = *state;
   memset(&candidate, 0, sizeof(candidate));
   candidate.wheel_count = input->reference_count;
   for (i = 0u; i < input->reference_count; ++i) {
      double integral;
      if (!ValidWheel(&input->wheels[i]) ||
          !isfinite(input->reference_rpm[i]) ||
          !isfinite(next.integral_error_rpm_s[i]))
         return GNC_STATUS_BAD_ARGUMENT;
      candidate.speed_error_rpm[i] = input->reference_rpm[i] -
         (params->feedback_source == GNC_WHEEL_SPEED_FEEDBACK_CONTINUOUS_SI ?
          input->wheels[i].speed_rad_s * 30.0 / GNC_WHEEL_PI :
          input->wheels[i].speed_quantized_rpm);
      integral = next.integral_error_rpm_s[i] +
         candidate.speed_error_rpm[i] * input->sample_time_s;
      if (integral > params->integral_limit_rpm_s)
         integral = params->integral_limit_rpm_s;
      else if (integral < -params->integral_limit_rpm_s)
         integral = -params->integral_limit_rpm_s;
      next.integral_error_rpm_s[i] = integral;
      raw[i] = params->kp_nm_per_rpm * candidate.speed_error_rpm[i] +
         params->ki_nm_per_rpm_s * integral;
   }
   if (params->project_to_nullspace) {
      if (!ProjectNullspace(input->wheels, input->reference_count,
                            raw, requested))
         return GNC_STATUS_BAD_ARGUMENT;
   }
   else {
      memcpy(requested, raw, input->reference_count * sizeof(*requested));
   }

   for (i = 0u; i < input->reference_count; ++i) {
      const gnc_wheel_feedback *wheel = &input->wheels[i];
      const double momentum_limit =
         params->momentum_limit_fraction * wheel->momentum_limit_nms;
      double directional_limit = wheel->torque_limit_nm;
      if (requested[i] > 0.0)
         directional_limit = fmin(directional_limit,
            fmax(0.0, (momentum_limit - wheel->momentum_nms) /
                      input->sample_time_s));
      else if (requested[i] < 0.0)
         directional_limit = fmin(directional_limit,
            fmax(0.0, (momentum_limit + wheel->momentum_nms) /
                      input->sample_time_s));
      if (fabs(requested[i]) > directional_limit) {
         const double wheel_scale = directional_limit / fabs(requested[i]);
         scale = fmin(scale, wheel_scale);
         candidate.limited_mask |= 1u << i;
      }
   }
   candidate.applied_scale = scale;
   for (i = 0u; i < input->reference_count; ++i) {
      candidate.wheel_torque_nm[i] = requested[i] * scale;
      for (row = 0u; row < 3u; ++row)
         candidate.net_rotor_torque_b_nm[row] +=
            input->wheels[i].axis_b_unit[row] *
            candidate.wheel_torque_nm[i];
   }
   if (scale < 1.0) {
      for (i = 0u; i < input->reference_count; ++i)
         next.integral_error_rpm_s[i] = state->integral_error_rpm_s[i];
   }
   *state = next;
   *output = candidate;
   return GNC_STATUS_OK;
}
