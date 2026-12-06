#include "gnc/actuator/wheel/reaction_wheel_allocator.h"

#include <math.h>
#include <string.h>

static int Invert3(const double matrix[9], double inverse[9])
{
   const double determinant =
      matrix[0] * (matrix[4] * matrix[8] - matrix[5] * matrix[7]) -
      matrix[1] * (matrix[3] * matrix[8] - matrix[5] * matrix[6]) +
      matrix[2] * (matrix[3] * matrix[7] - matrix[4] * matrix[6]);
   double scale = 0.0;
   size_t i;
   for (i = 0u; i < 9u; ++i) scale = fmax(scale, fabs(matrix[i]));
   if (!(scale > 0.0) || !isfinite(determinant) ||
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

static unsigned int MatrixRank3(double matrix[9])
{
   unsigned int rank = 0u;
   size_t column;
   size_t pivot_row = 0u;
   double scale = 0.0;
   size_t i;
   for (i = 0u; i < 9u; ++i) scale = fmax(scale, fabs(matrix[i]));
   if (!(scale > 0.0)) return 0u;
   for (column = 0u; column < 3u && pivot_row < 3u; ++column) {
      size_t row;
      size_t pivot = pivot_row;
      for (row = pivot_row + 1u; row < 3u; ++row)
         if (fabs(matrix[3u * row + column]) >
             fabs(matrix[3u * pivot + column]))
            pivot = row;
      if (fabs(matrix[3u * pivot + column]) <= 1.0e-10 * scale) continue;
      if (pivot != pivot_row)
         for (i = 0u; i < 3u; ++i) {
            const double swap = matrix[3u * pivot_row + i];
            matrix[3u * pivot_row + i] = matrix[3u * pivot + i];
            matrix[3u * pivot + i] = swap;
         }
      for (row = pivot_row + 1u; row < 3u; ++row) {
         const double factor = matrix[3u * row + column] /
                               matrix[3u * pivot_row + column];
         for (i = column; i < 3u; ++i)
            matrix[3u * row + i] -=
               factor * matrix[3u * pivot_row + i];
      }
      ++pivot_row;
      ++rank;
   }
   return rank;
}

static int WheelValid(const gnc_reaction_wheel_descriptor *wheel)
{
   const double norm = hypot(hypot(wheel->axis_b_unit[0],
                                   wheel->axis_b_unit[1]),
                             wheel->axis_b_unit[2]);
   return isfinite(norm) && fabs(norm - 1.0) <= 1.0e-6 &&
      isfinite(wheel->torque_limit_nm) && wheel->torque_limit_nm > 0.0;
}

static void BuildGram(const gnc_reaction_wheel_allocator_input *input,
                      const int fixed[], double gram[9])
{
   size_t wheel;
   size_t row;
   size_t column;
   memset(gram, 0, 9u * sizeof(*gram));
   for (wheel = 0u; wheel < input->wheel_count; ++wheel) {
      if (fixed[wheel] ||
          (input->valid_wheel_mask & (UINT32_C(1) << wheel)) == 0u)
         continue;
      for (row = 0u; row < 3u; ++row)
         for (column = 0u; column < 3u; ++column)
            gram[3u * row + column] +=
               input->wheels[wheel].axis_b_unit[row] *
               input->wheels[wheel].axis_b_unit[column];
   }
}

int gnc_reaction_wheel_allocator_step(
   const gnc_reaction_wheel_allocator_input *input,
   const gnc_reaction_wheel_allocator_params *params,
   gnc_reaction_wheel_allocator_output *output)
{
   int fixed[GNC_REACTION_WHEEL_ALLOCATOR_MAX_WHEELS] = {0};
   double gram[9];
   double rank_matrix[9];
   double inverse[9];
   size_t iteration;
   size_t wheel;
   size_t row;

   if (input == NULL || params == NULL || output == NULL ||
       input->wheels == NULL || input->wheel_count < 3u ||
       input->wheel_count > GNC_REACTION_WHEEL_ALLOCATOR_MAX_WHEELS ||
       !isfinite(params->damping) || params->damping < 0.0 ||
       !isfinite(params->residual_tolerance_nm) ||
       params->residual_tolerance_nm < 0.0)
      return GNC_STATUS_BAD_ARGUMENT;
   for (row = 0u; row < 3u; ++row)
      if (!isfinite(input->desired_body_torque_b_nm[row]))
         return GNC_STATUS_BAD_ARGUMENT;
   memset(output, 0, sizeof(*output));
   output->wheel_count = input->wheel_count;
   for (wheel = 0u; wheel < input->wheel_count; ++wheel) {
      if ((input->valid_wheel_mask & (UINT32_C(1) << wheel)) != 0u) {
         if (!WheelValid(&input->wheels[wheel]) ||
             (input->preferred_rotor_torque_nm != NULL &&
              !isfinite(input->preferred_rotor_torque_nm[wheel])))
            return GNC_STATUS_BAD_ARGUMENT;
         output->used_wheel_mask |= UINT32_C(1) << wheel;
      }
   }
   BuildGram(input, fixed, gram);
   memcpy(rank_matrix, gram, sizeof(rank_matrix));
   output->geometry_rank = MatrixRank3(rank_matrix);
   if (output->geometry_rank < 3u) {
      output->status = GNC_REACTION_WHEEL_ALLOCATION_RANK_DEFICIENT;
      memcpy(output->residual_body_torque_b_nm,
             input->desired_body_torque_b_nm,
             sizeof(output->residual_body_torque_b_nm));
      return GNC_STATUS_OK;
   }

   for (iteration = 0u; iteration <= input->wheel_count; ++iteration) {
      double target[3];
      double multiplier[3] = {0.0, 0.0, 0.0};
      double largest_ratio = 1.0;
      size_t largest_wheel = input->wheel_count;

      for (row = 0u; row < 3u; ++row) target[row] =
         -input->desired_body_torque_b_nm[row];
      for (wheel = 0u; wheel < input->wheel_count; ++wheel) {
         const double preferred = input->preferred_rotor_torque_nm != NULL ?
            input->preferred_rotor_torque_nm[wheel] : 0.0;
         const double base = fixed[wheel] ? output->rotor_torque_nm[wheel] :
            ((input->valid_wheel_mask & (UINT32_C(1) << wheel)) != 0u ?
             preferred : 0.0);
         for (row = 0u; row < 3u; ++row)
            target[row] -= input->wheels[wheel].axis_b_unit[row] * base;
      }
      BuildGram(input, fixed, gram);
      for (row = 0u; row < 3u; ++row)
         gram[3u * row + row] += params->damping * params->damping;
      if (!Invert3(gram, inverse)) {
         for (wheel = 0u; wheel < input->wheel_count; ++wheel) {
            const double limit = input->wheels[wheel].torque_limit_nm;
            if (fixed[wheel] ||
                (input->valid_wheel_mask & (UINT32_C(1) << wheel)) == 0u)
               continue;
            if (output->rotor_torque_nm[wheel] > limit) {
               output->rotor_torque_nm[wheel] = limit;
               output->saturated_wheel_mask |= UINT32_C(1) << wheel;
            }
            else if (output->rotor_torque_nm[wheel] < -limit) {
               output->rotor_torque_nm[wheel] = -limit;
               output->saturated_wheel_mask |= UINT32_C(1) << wheel;
            }
         }
         output->status = output->saturated_wheel_mask != 0u ?
            GNC_REACTION_WHEEL_ALLOCATION_SATURATED :
            GNC_REACTION_WHEEL_ALLOCATION_RANK_DEFICIENT;
         break;
      }
      for (row = 0u; row < 3u; ++row) {
         size_t column;
         for (column = 0u; column < 3u; ++column)
            multiplier[row] += inverse[3u * row + column] * target[column];
      }
      for (wheel = 0u; wheel < input->wheel_count; ++wheel) {
         double correction = 0.0;
         double preferred = 0.0;
         double ratio;
         if (fixed[wheel] ||
             (input->valid_wheel_mask & (UINT32_C(1) << wheel)) == 0u)
            continue;
         if (input->preferred_rotor_torque_nm != NULL)
            preferred = input->preferred_rotor_torque_nm[wheel];
         for (row = 0u; row < 3u; ++row)
            correction += input->wheels[wheel].axis_b_unit[row] *
                          multiplier[row];
         output->rotor_torque_nm[wheel] = preferred + correction;
         ratio = fabs(output->rotor_torque_nm[wheel]) /
                 input->wheels[wheel].torque_limit_nm;
         if (ratio > largest_ratio) {
            largest_ratio = ratio;
            largest_wheel = wheel;
         }
      }
      if (largest_wheel == input->wheel_count) break;
      output->rotor_torque_nm[largest_wheel] =
         copysign(input->wheels[largest_wheel].torque_limit_nm,
                  output->rotor_torque_nm[largest_wheel]);
      output->saturated_wheel_mask |= UINT32_C(1) << largest_wheel;
      fixed[largest_wheel] = 1;
   }

   for (wheel = 0u; wheel < input->wheel_count; ++wheel)
      for (row = 0u; row < 3u; ++row)
         output->realized_body_torque_b_nm[row] -=
            input->wheels[wheel].axis_b_unit[row] *
            output->rotor_torque_nm[wheel];
   for (row = 0u; row < 3u; ++row)
      output->residual_body_torque_b_nm[row] =
         input->desired_body_torque_b_nm[row] -
         output->realized_body_torque_b_nm[row];
   if (output->status != GNC_REACTION_WHEEL_ALLOCATION_RANK_DEFICIENT) {
      const double residual = hypot(hypot(output->residual_body_torque_b_nm[0],
                                          output->residual_body_torque_b_nm[1]),
                                    output->residual_body_torque_b_nm[2]);
      output->status = output->saturated_wheel_mask != 0u ||
         residual > params->residual_tolerance_nm ?
         GNC_REACTION_WHEEL_ALLOCATION_SATURATED :
         GNC_REACTION_WHEEL_ALLOCATION_OK;
   }
   return GNC_STATUS_OK;
}
