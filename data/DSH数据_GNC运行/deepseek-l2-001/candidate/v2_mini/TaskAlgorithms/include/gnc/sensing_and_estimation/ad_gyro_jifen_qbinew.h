/**
 * @file ad_gyro_jifen_qbinew.h
 * @brief Selected Canonical gyro attitude propagation.
 */
#ifndef GNC_AD_GYRO_JIFEN_QBINEW_H
#define GNC_AD_GYRO_JIFEN_QBINEW_H

#include "gnc/gnc_types.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct gnc_ad_gyro_jifen_qbinew_output {
    double euler_321_rad[2][3]; /**< BI then BO diagnostics [rad]. */
    double angular_rate_b_rad_s[2][3]; /**< BI then BO in B [rad/s]. */
    double q_bi_scalar_last[4]; /**< Inertial-to-body attitude. */
    double q_bo_scalar_last[4]; /**< Orbit-to-body attitude. */
} gnc_ad_gyro_jifen_qbinew_output;

typedef struct gnc_ad_gyro_jifen_qbinew_input {
    double reference_q_bi_scalar_last[4]; /**< Reference attitude. */
    double gyro_rate_b_rad_s[3]; /**< Body angular rate [rad/s]. */
    double c_oi_row_major[9]; /**< Inertial-to-orbit passive DCM. */
    double orbit_angular_rate_o_rad_s[3]; /**< Orbit rate in O [rad/s]. */
} gnc_ad_gyro_jifen_qbinew_input;

typedef struct gnc_ad_gyro_jifen_qbinew_params {
    double sample_time_s;
} gnc_ad_gyro_jifen_qbinew_params;

typedef struct gnc_ad_gyro_jifen_qbinew_state {
    double last_q_bo_scalar_last[4];
    double gyro_integrated_q_bi_scalar_last[4];
    int initialization_count;
} gnc_ad_gyro_jifen_qbinew_state;

void gnc_ad_gyro_jifen_qbinew_init(
    gnc_ad_gyro_jifen_qbinew_state *state);
int gnc_ad_gyro_jifen_qbinew_step(
    const gnc_ad_gyro_jifen_qbinew_input *input,
    const gnc_ad_gyro_jifen_qbinew_params *params,
    gnc_ad_gyro_jifen_qbinew_state *state,
    gnc_ad_gyro_jifen_qbinew_output *output);

#ifdef __cplusplus
}
#endif

#endif /* GNC_AD_GYRO_JIFEN_QBINEW_H */
