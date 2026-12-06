/**
 * @file ad_onlybystr.h
 * @brief Selected CANONICAL star-tracker rate-difference.
 */
#ifndef GNC_AD_ONLYBYSTR_H
#define GNC_AD_ONLYBYSTR_H

#include "gnc/gnc_types.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct gnc_ad_onlybystr_output {
    double euler_321_rad[2][3]; /**< BI then BO diagnostics [rad]. */
    double angular_rate_b_rad_s[2][3]; /**< BI then BO in B [rad/s]. */
    double q_bi_scalar_last[4]; /**< Current inertial-to-body attitude. */
    double q_bo_scalar_last[4]; /**< Current orbit-to-body attitude. */
} gnc_ad_onlybystr_output;

typedef struct gnc_ad_onlybystr_input {
    /*
     * CANONICAL DeltQToRate1: rate = 2/dt * vec(conj(q_previous) * q_current).
     * orbit_angular_rate_rad_s is the scalar rate about orbit +Y.
     */
    double previous_q_bi_scalar_last[4];
    double current_q_bi_scalar_last[4];
    double c_oi_row_major[9];
    double orbit_angular_rate_rad_s; /**< CANONICAL scalar rate about orbit Y. */
} gnc_ad_onlybystr_input;

typedef struct gnc_ad_onlybystr_params {
    double sample_time_s;
} gnc_ad_onlybystr_params;

typedef struct gnc_ad_onlybystr_state {
    int initialized; /**< Required init token; CANONICAL difference is stateless. */
} gnc_ad_onlybystr_state;

void gnc_ad_onlybystr_init(gnc_ad_onlybystr_state *state);
int gnc_ad_onlybystr_step(
    const gnc_ad_onlybystr_input *input,
    const gnc_ad_onlybystr_params *params,
    gnc_ad_onlybystr_state *state,
    gnc_ad_onlybystr_output *output);

#ifdef __cplusplus
}
#endif

#endif /* GNC_AD_ONLYBYSTR_H */
