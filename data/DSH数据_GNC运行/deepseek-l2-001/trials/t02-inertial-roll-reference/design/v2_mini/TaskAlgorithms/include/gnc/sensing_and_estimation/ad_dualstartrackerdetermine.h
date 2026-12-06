/**
 * @file ad_dualstartrackerdetermine.h
 * @brief Selected Canonical dual-star fusion.
 */
#ifndef GNC_AD_DUALSTARTRACKERDETERMINE_H
#define GNC_AD_DUALSTARTRACKERDETERMINE_H

#include "gnc/gnc_types.h"

#ifdef __cplusplus
extern "C" {
#endif

#define GNC_AD_DUALSTARTRACKER_COUNT 2u

typedef struct gnc_ad_dualstartrackerdetermine_input {
    /*
     * Canonical-only disagreement rejection and inverse-variance fusion policy.
     * Its behavioral equivalence is pending user confirmation.
     */
    double q_bn_scalar_last[GNC_AD_DUALSTARTRACKER_COUNT][4];
    double attitude_variance_rad2[GNC_AD_DUALSTARTRACKER_COUNT];
    int valid[GNC_AD_DUALSTARTRACKER_COUNT];
} gnc_ad_dualstartrackerdetermine_input;

typedef struct gnc_ad_dualstartrackerdetermine_params {
    double maximum_disagreement_rad;
} gnc_ad_dualstartrackerdetermine_params;

typedef struct gnc_ad_dualstartrackerdetermine_state {
    double last_q_bn_scalar_last[4];
    int initialized;
} gnc_ad_dualstartrackerdetermine_state;

typedef struct gnc_ad_dualstartrackerdetermine_output {
    double q_bn_scalar_last[4];
    double equivalent_sigma_rad;
    double tracker_residual_rad[GNC_AD_DUALSTARTRACKER_COUNT];
    unsigned int used_mask;
    int disagreement_rejected;
} gnc_ad_dualstartrackerdetermine_output;

void gnc_ad_dualstartrackerdetermine_init(
    gnc_ad_dualstartrackerdetermine_state *state);
int gnc_ad_dualstartrackerdetermine_step(
    const gnc_ad_dualstartrackerdetermine_input *input,
    const gnc_ad_dualstartrackerdetermine_params *params,
    gnc_ad_dualstartrackerdetermine_state *state,
    gnc_ad_dualstartrackerdetermine_output *output);

#ifdef __cplusplus
}
#endif

#endif /* GNC_AD_DUALSTARTRACKERDETERMINE_H */
