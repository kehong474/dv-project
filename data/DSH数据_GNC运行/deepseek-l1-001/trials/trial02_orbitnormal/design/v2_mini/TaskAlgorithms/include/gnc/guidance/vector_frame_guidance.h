/**
 * @file vector_frame_guidance.h
 * @brief Continuous two-vector attitude reference with bounded feedforward rates.
 *
 * The provider aligns a configured body primary axis with a primary direction
 * in N and fixes roll with the projection of a secondary N-frame direction.
 * All quaternions are q_bn with vector components first and scalar last.
 */
#ifndef GNC_VECTOR_FRAME_GUIDANCE_H
#define GNC_VECTOR_FRAME_GUIDANCE_H

#include "gnc/gnc_types.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct gnc_vector_frame_guidance_input {
   double primary_reference_n[3]; /**< Required primary N-frame direction. */
   double secondary_reference_n[3]; /**< Preferred roll-reference direction in N. */
} gnc_vector_frame_guidance_input;

typedef struct gnc_vector_frame_guidance_params {
   double sample_time_s; /**< Positive guidance call interval [s]. */
   double primary_axis_b[3]; /**< Body axis aligned with the primary reference. */
   double secondary_axis_b[3]; /**< Body axis aligned with projected secondary. */
   double projection_enter_threshold; /**< Enter degraded roll reference below this norm. */
   double projection_exit_threshold; /**< Recover preferred roll reference above this norm. */
   double maximum_reference_rate_rad_s; /**< Feedforward rate norm bound; zero disables. */
   double maximum_reference_acceleration_rad_s2; /**< Feedforward acceleration norm bound; zero disables. */
} gnc_vector_frame_guidance_params;

typedef struct gnc_vector_frame_guidance_state {
   double previous_q_bn_scalar_last[4]; /**< Last committed continuous reference. */
   double previous_secondary_n_unit[3]; /**< Last committed roll-reference axis in N. */
   double previous_rate_b_rad_s[3]; /**< Last bounded feedforward rate in B. */
   int initialized; /**< 1 after the first successful step. */
   int projection_degraded; /**< Hysteretic preferred-secondary rejection state. */
} gnc_vector_frame_guidance_state;

typedef struct gnc_vector_frame_guidance_output {
   double reference_q_bn_scalar_last[4]; /**< Geometric target attitude q_bn. */
   double reference_rate_b_rad_s[3]; /**< B wrt N feedforward rate in B [rad/s]. */
   double reference_acceleration_b_rad_s2[3]; /**< Feedforward acceleration in B [rad/s^2]. */
   double selected_secondary_n_unit[3]; /**< Continuous roll-reference axis used in N. */
   double preferred_projection_norm; /**< Preferred unit-secondary projection norm. */
   int projection_degraded; /**< 1 iff history/canonical fallback supplied roll. */
   int rate_limited; /**< 1 iff maximum_reference_rate_rad_s was active. */
   int acceleration_limited; /**< 1 iff acceleration limiting adjusted the rate. */
} gnc_vector_frame_guidance_output;

/** Reset caller-owned state. A NULL state is ignored. */
void gnc_vector_frame_guidance_init(gnc_vector_frame_guidance_state *state);

/** Generate one continuous, bounded vector-frame reference transactionally. */
int gnc_vector_frame_guidance_step(
   const gnc_vector_frame_guidance_input *input,
   const gnc_vector_frame_guidance_params *params,
   gnc_vector_frame_guidance_state *state,
   gnc_vector_frame_guidance_output *output);

#ifdef __cplusplus
}
#endif

#endif /* GNC_VECTOR_FRAME_GUIDANCE_H */
