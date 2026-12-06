#ifndef GNC_THRUSTER_ALLOCATOR_H
#define GNC_THRUSTER_ALLOCATOR_H

#include <stddef.h>
#include <stdint.h>

#include "gnc/gnc_types.h"

#ifdef __cplusplus
extern "C" {
#endif

#define GNC_THRUSTER_ALLOCATOR_MAX_THRUSTERS 32u

typedef struct gnc_thruster_descriptor {
   double direction_b_unit[3]; /**< Unit positive force direction in B. */
   double position_b_m[3]; /**< Force application point relative to COM [m]. */
   double maximum_force_n; /**< Maximum on-state force [N]. */
   double minimum_impulse_bit_n_s; /**< Minimum nonzero impulse [N s]. */
   double maximum_pulse_s; /**< Per-cycle pulse limit [s]. */
   int enabled; /**< 1 permits allocation to this channel. */
} gnc_thruster_descriptor;

typedef struct gnc_thruster_allocator_input {
   double desired_torque_impulse_b_nms[3]; /**< Desired angular impulse [N m s]. */
   double desired_force_impulse_b_ns[3]; /**< Desired linear impulse [N s]. */
   const gnc_thruster_descriptor *thrusters; /**< Caller-owned geometry view. */
   size_t thruster_count; /**< Geometry entries, at most 32. */
} gnc_thruster_allocator_input;

typedef struct gnc_thruster_allocator_params {
   double damping; /**< Nonnegative damped least-squares regularization. */
   double residual_tolerance; /**< Nonnegative combined impulse tolerance. */
} gnc_thruster_allocator_params;

typedef struct gnc_thruster_allocator_output {
   size_t thruster_count;
   double pulse_s[GNC_THRUSTER_ALLOCATOR_MAX_THRUSTERS];
   double force_n[GNC_THRUSTER_ALLOCATOR_MAX_THRUSTERS];
   double level[GNC_THRUSTER_ALLOCATOR_MAX_THRUSTERS]; /**< Commanded force fraction [0,1]. */
   double realized_torque_impulse_b_nms[3];
   double realized_force_impulse_b_ns[3];
   double residual_torque_impulse_b_nms[3];
   double residual_force_impulse_b_ns[3];
   uint32_t used_thruster_mask;
   uint32_t saturated_thruster_mask;
   int residual_within_tolerance;
} gnc_thruster_allocator_output;

int gnc_thruster_allocator_step(
   const gnc_thruster_allocator_input *input,
   const gnc_thruster_allocator_params *params,
   gnc_thruster_allocator_output *output);

#ifdef __cplusplus
}
#endif

#endif
