#include "gnc/actuator/thruster_allocation/thruster_allocator.h"

#include <math.h>
#include <string.h>

static int BinaryFlag(int value)
{
   return value == 0 || value == 1;
}

static void Cross3(const double a[3], const double b[3], double result[3])
{
   result[0] = a[1] * b[2] - a[2] * b[1];
   result[1] = a[2] * b[0] - a[0] * b[2];
   result[2] = a[0] * b[1] - a[1] * b[0];
}

static int Solve6(double matrix[6][6], const double rhs[6], double result[6])
{
   double augmented[6][7];
   size_t row;
   size_t column;

   for (row = 0u; row < 6u; ++row) {
      for (column = 0u; column < 6u; ++column)
         augmented[row][column] = matrix[row][column];
      augmented[row][6] = rhs[row];
   }
   for (column = 0u; column < 6u; ++column) {
      size_t pivot = column;
      double pivot_abs = fabs(augmented[pivot][column]);
      for (row = column + 1u; row < 6u; ++row) {
         const double candidate = fabs(augmented[row][column]);
         if (candidate > pivot_abs) {
            pivot = row;
            pivot_abs = candidate;
         }
      }
      if (!isfinite(pivot_abs) || pivot_abs <= 1.0e-18) return 0;
      if (pivot != column) {
         for (row = column; row < 7u; ++row) {
            const double temporary = augmented[column][row];
            augmented[column][row] = augmented[pivot][row];
            augmented[pivot][row] = temporary;
         }
      }
      for (row = column + 1u; row < 6u; ++row) {
         const double factor = augmented[row][column] /
            augmented[column][column];
         size_t k;
         for (k = column; k < 7u; ++k)
            augmented[row][k] -= factor * augmented[column][k];
      }
   }
   for (row = 6u; row-- > 0u;) {
      double value = augmented[row][6];
      for (column = row + 1u; column < 6u; ++column)
         value -= augmented[row][column] * result[column];
      result[row] = value / augmented[row][row];
   }
   return 1;
}

int gnc_thruster_allocator_step(
   const gnc_thruster_allocator_input *input,
   const gnc_thruster_allocator_params *params,
   gnc_thruster_allocator_output *output)
{
   double geometry[6][GNC_THRUSTER_ALLOCATOR_MAX_THRUSTERS];
   double normal[6][6] = {{0.0}};
   double desired[6];
   double dual[6] = {0.0};
   gnc_thruster_allocator_output candidate;
   size_t thruster;
   size_t row;
   size_t column;
   double residual_norm = 0.0;

   if (input == NULL || params == NULL || output == NULL ||
       input->thruster_count > GNC_THRUSTER_ALLOCATOR_MAX_THRUSTERS ||
       (input->thruster_count > 0u && input->thrusters == NULL) ||
       !isfinite(params->damping) || params->damping <= 0.0 ||
       !isfinite(params->residual_tolerance) ||
       params->residual_tolerance < 0.0)
      return GNC_STATUS_BAD_ARGUMENT;
   memset(&candidate, 0, sizeof(candidate));
   memset(geometry, 0, sizeof(geometry));
   memcpy(desired, input->desired_torque_impulse_b_nms, 3u * sizeof(double));
   memcpy(&desired[3], input->desired_force_impulse_b_ns, 3u * sizeof(double));
   for (row = 0u; row < 6u; ++row)
      if (!isfinite(desired[row])) return GNC_STATUS_BAD_ARGUMENT;

   for (thruster = 0u; thruster < input->thruster_count; ++thruster) {
      const gnc_thruster_descriptor *descriptor = &input->thrusters[thruster];
      double torque_b_nm[3];
      const double norm = hypot(hypot(descriptor->direction_b_unit[0],
         descriptor->direction_b_unit[1]), descriptor->direction_b_unit[2]);
      if (!BinaryFlag(descriptor->enabled) || !isfinite(norm) ||
          fabs(norm - 1.0) > 1.0e-6 ||
          !isfinite(descriptor->maximum_force_n) ||
          descriptor->maximum_force_n <= 0.0 ||
          !isfinite(descriptor->minimum_impulse_bit_n_s) ||
          descriptor->minimum_impulse_bit_n_s < 0.0 ||
          !isfinite(descriptor->maximum_pulse_s) ||
          descriptor->maximum_pulse_s < 0.0)
         return GNC_STATUS_BAD_ARGUMENT;
      for (row = 0u; row < 3u; ++row)
         if (!isfinite(descriptor->position_b_m[row]))
            return GNC_STATUS_BAD_ARGUMENT;
      if (!descriptor->enabled) continue;
      Cross3(descriptor->position_b_m, descriptor->direction_b_unit,
             torque_b_nm);
      for (row = 0u; row < 3u; ++row) {
         geometry[row][thruster] = torque_b_nm[row] *
            descriptor->maximum_force_n;
         geometry[row + 3u][thruster] =
            descriptor->direction_b_unit[row] * descriptor->maximum_force_n;
      }
   }
   for (row = 0u; row < 6u; ++row) {
      for (column = 0u; column < 6u; ++column) {
         for (thruster = 0u; thruster < input->thruster_count; ++thruster)
            normal[row][column] += geometry[row][thruster] *
               geometry[column][thruster];
      }
      normal[row][row] += params->damping * params->damping;
   }
   if (!Solve6(normal, desired, dual)) return GNC_STATUS_BAD_ARGUMENT;

   candidate.thruster_count = input->thruster_count;
   for (thruster = 0u; thruster < input->thruster_count; ++thruster) {
      const gnc_thruster_descriptor *descriptor = &input->thrusters[thruster];
      double pulse_s = 0.0;
      double minimum_pulse_s;
      if (!descriptor->enabled) continue;
      for (row = 0u; row < 6u; ++row)
         pulse_s += geometry[row][thruster] * dual[row];
      if (pulse_s < 0.0) pulse_s = 0.0;
      minimum_pulse_s = descriptor->minimum_impulse_bit_n_s /
         descriptor->maximum_force_n;
      if (pulse_s > 0.0 && pulse_s < minimum_pulse_s) {
         pulse_s = minimum_pulse_s;
         candidate.saturated_thruster_mask |= UINT32_C(1) << thruster;
      }
      if (pulse_s > descriptor->maximum_pulse_s) {
         pulse_s = descriptor->maximum_pulse_s;
         candidate.saturated_thruster_mask |= UINT32_C(1) << thruster;
      }
      candidate.pulse_s[thruster] = pulse_s;
      candidate.force_n[thruster] = pulse_s > 0.0 ?
         descriptor->maximum_force_n : 0.0;
      candidate.level[thruster] = candidate.force_n[thruster] /
         descriptor->maximum_force_n;
      if (!isfinite(candidate.level[thruster]) ||
          candidate.level[thruster] < 0.0 || candidate.level[thruster] > 1.0)
         return GNC_STATUS_BAD_ARGUMENT;
      if (pulse_s > 0.0)
         candidate.used_thruster_mask |= UINT32_C(1) << thruster;
      for (row = 0u; row < 3u; ++row) {
         candidate.realized_torque_impulse_b_nms[row] +=
            geometry[row][thruster] * pulse_s;
         candidate.realized_force_impulse_b_ns[row] +=
            geometry[row + 3u][thruster] * pulse_s;
      }
   }
   for (row = 0u; row < 3u; ++row) {
      candidate.residual_torque_impulse_b_nms[row] = desired[row] -
         candidate.realized_torque_impulse_b_nms[row];
      candidate.residual_force_impulse_b_ns[row] = desired[row + 3u] -
         candidate.realized_force_impulse_b_ns[row];
      residual_norm += candidate.residual_torque_impulse_b_nms[row] *
         candidate.residual_torque_impulse_b_nms[row] +
         candidate.residual_force_impulse_b_ns[row] *
         candidate.residual_force_impulse_b_ns[row];
   }
   candidate.residual_within_tolerance =
      sqrt(residual_norm) <= params->residual_tolerance;
   *output = candidate;
   return GNC_STATUS_OK;
}
