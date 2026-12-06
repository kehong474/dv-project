#ifndef GNC_TARGET_TRACK_GUIDANCE_H
#define GNC_TARGET_TRACK_GUIDANCE_H

#include <stdint.h>

#include "gnc/gnc_types.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct gnc_target_track_guidance_state {
    double last_target_quaternion[4]; /* Previous target quaternion qi2_e. */
    uint64_t follow_ticks; /* Authoritative elapsed guidance calls. */
    double last_euler_inertia_target[3]; /* Previous inertial-target Euler angles. */
    int reference_initialized;
} gnc_target_track_guidance_state;

typedef struct gnc_target_track_guidance_input {
    double sample_time_s; /**< Positive relative-navigation sample interval [s]. */
    double relative_position_n_m[3]; /**< Target minus observer position in N [m]. */
} gnc_target_track_guidance_input;

typedef struct gnc_target_track_guidance_params {
    double sample_time_s; /**< Must match the input sample interval [s]. */
    double carrier_c_i2n_row_major[9]; /**< Row-major transform from N to target body. */
} gnc_target_track_guidance_params;

typedef struct gnc_target_track_guidance_output {
    double target_q_i2_scalar_last[4];
    double target_rate_i2_rad_s[3];
    double target_euler_i2_rad[3];
    double euler_aux;
} gnc_target_track_guidance_output;

void gnc_target_track_guidance_init(gnc_target_track_guidance_state *state);
int gnc_target_track_guidance_step(
    const gnc_target_track_guidance_input *input,
    const gnc_target_track_guidance_params *params,
    gnc_target_track_guidance_state *state,
    gnc_target_track_guidance_output *output);

#ifdef __cplusplus
}
#endif

#endif /* GNC_TARGET_TRACK_GUIDANCE_H */
