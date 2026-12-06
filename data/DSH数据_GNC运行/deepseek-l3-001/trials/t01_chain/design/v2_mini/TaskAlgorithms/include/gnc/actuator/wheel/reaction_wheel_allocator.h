/**
 * @file reaction_wheel_allocator.h
 * @brief Bounded damped-least-squares allocation for arbitrary wheel geometry.
 *
 * Positive rotor torque produces negative spacecraft body torque along the
 * wheel's positive axis. Failed wheels are removed with valid_wheel_mask.
 * Array views remain caller-owned for the duration of step().
 */
#ifndef GNC_REACTION_WHEEL_ALLOCATOR_H
#define GNC_REACTION_WHEEL_ALLOCATOR_H

#include <stddef.h>
#include <stdint.h>

#include "gnc/gnc_types.h"

#ifdef __cplusplus
extern "C" {
#endif

#define GNC_REACTION_WHEEL_ALLOCATOR_MAX_WHEELS 16u

typedef enum gnc_reaction_wheel_allocator_status {
   GNC_REACTION_WHEEL_ALLOCATION_OK = 0, /**< Full-rank result within limits. */
   GNC_REACTION_WHEEL_ALLOCATION_SATURATED = 1, /**< One or more limits active. */
   GNC_REACTION_WHEEL_ALLOCATION_RANK_DEFICIENT = 2 /**< Usable axes span <3D. */
} gnc_reaction_wheel_allocator_status;

typedef struct gnc_reaction_wheel_allocator_params {
   double damping; /**< Nonnegative Tikhonov damping in allocator units. */
   double residual_tolerance_nm; /**< Nonnegative status threshold [N m]. */
} gnc_reaction_wheel_allocator_params;

typedef struct gnc_reaction_wheel_descriptor {
   double axis_b_unit[3]; /**< Unit positive rotor axis resolved in B. */
   double torque_limit_nm; /**< Nonnegative absolute rotor torque limit [N m]. */
} gnc_reaction_wheel_descriptor;

typedef struct gnc_reaction_wheel_allocator_input {
   double desired_body_torque_b_nm[3]; /**< Requested spacecraft torque [N m]. */
   const gnc_reaction_wheel_descriptor *wheels; /**< Geometry and per-wheel limits. */
   size_t wheel_count; /**< Number of wheels, 1 through fixed maximum. */
   uint32_t valid_wheel_mask; /**< Bit i enables healthy wheel i. */
   const double *preferred_rotor_torque_nm; /**< Optional null-space bias [N m]. */
} gnc_reaction_wheel_allocator_input;

typedef struct gnc_reaction_wheel_allocator_output {
   double rotor_torque_nm[GNC_REACTION_WHEEL_ALLOCATOR_MAX_WHEELS]; /**< Commands [N m]. */
   double realized_body_torque_b_nm[3]; /**< Torque produced on spacecraft [N m]. */
   double residual_body_torque_b_nm[3]; /**< desired minus realized [N m]. */
   uint32_t used_wheel_mask; /**< Healthy wheels included in solve. */
   uint32_t saturated_wheel_mask; /**< Wheels clamped at torque limits. */
   unsigned int geometry_rank; /**< Rank 0--3 of usable wheel-axis matrix. */
   gnc_reaction_wheel_allocator_status status; /**< Allocation diagnostic. */
   size_t wheel_count; /**< Number of valid entries in rotor_torque_nm. */
} gnc_reaction_wheel_allocator_output;

/**
 * Allocate and clamp rotor torques without retaining state.
 * preferred_rotor_torque_nm may be NULL; all other pointers must be non-NULL.
 * Output is committed only on success.
 *
 * @return GNC_STATUS_OK or GNC_STATUS_BAD_ARGUMENT.
 */
int gnc_reaction_wheel_allocator_step(
   const gnc_reaction_wheel_allocator_input *input,
   const gnc_reaction_wheel_allocator_params *params,
   gnc_reaction_wheel_allocator_output *output);

#ifdef __cplusplus
}
#endif

#endif /* GNC_REACTION_WHEEL_ALLOCATOR_H */
