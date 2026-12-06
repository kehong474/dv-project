/**
 * @file ad_doublevectordetermine.h
 * @brief Selected CANONICAL two-vector attitude determination.
 *
 * Inputs are field/sun snapshots in body and inertial coordinates plus the
 * inertial-to-orbit transform. Quaternions are scalar-last.
 */
#ifndef GNC_AD_DOUBLEVECTORDETERMINE_H
#define GNC_AD_DOUBLEVECTORDETERMINE_H

#include "gnc/gnc_types.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct gnc_ad_doublevectordetermine_input {
    double magnetic_field_b_t[3]; /**< Body magnetic field [T]. */
    double sun_vector_b_unit[3]; /**< Body unit Sun direction. */
    double magnetic_field_i_t[3]; /**< Inertial magnetic field [T]. */
    double sun_vector_i_unit[3]; /**< Inertial unit Sun direction. */
    double c_oi_row_major[9]; /**< Inertial-to-orbit passive DCM. */
} gnc_ad_doublevectordetermine_input;

typedef struct gnc_ad_doublevectordetermine_params {
    double minimum_vector_norm; /**< Minimum accepted vector norm. */
    double minimum_sine_squared; /**< Minimum accepted sin^2 between vectors. */
} gnc_ad_doublevectordetermine_params;

typedef struct gnc_ad_doublevectordetermine_output {
    double q_bi_scalar_last[4]; /**< Inertial-to-body attitude. */
    double q_bo_scalar_last[4]; /**< Orbit-to-body attitude. */
    double euler_321_bi_rad[3]; /**< Internal attitude diagnostics [rad]. */
    double euler_321_bo_rad[3]; /**< Internal attitude diagnostics [rad]. */
} gnc_ad_doublevectordetermine_output;

typedef struct gnc_ad_doublevectordetermine_state {
    int initialized; /**< Required init token; CANONICAL has no numeric state. */
} gnc_ad_doublevectordetermine_state;

void gnc_ad_doublevectordetermine_init(
    gnc_ad_doublevectordetermine_state *state);
int gnc_ad_doublevectordetermine_step(
    const gnc_ad_doublevectordetermine_input *input,
    const gnc_ad_doublevectordetermine_params *params,
    gnc_ad_doublevectordetermine_state *state,
    gnc_ad_doublevectordetermine_output *output);

#ifdef __cplusplus
}
#endif

#endif /* GNC_AD_DOUBLEVECTORDETERMINE_H */
