/**
 * @file ad_strgyromekf.h
 * @brief Multiplicative star/gyro attitude EKF (quaternion + gyro bias).
 *
 * Interface contract (checked against 42 truth by gnc/tests/mekf_42):
 * - q_bn_scalar_last is the passive N-to-B quaternion, vector-first and
 *   scalar-last, emitted in the principal hemisphere (scalar part >= 0) so it
 *   matches 42's RECTIFYQ convention.
 * - Body rate is omega_bn^b: the angular rate of B with respect to N resolved
 *   in body axes [rad/s]. input.gyro_rate_b_rad_s is the raw gyro measurement
 *   in that convention (bias included); output.angular_rate_b_rad_s is the
 *   bias-corrected estimate (gyro minus estimated bias).
 * - Propagation applies q_next = q_bn * dq(omega_bn^b * dt), matching the 42
 *   quaternion chain; a star fix applies q_next = q_bn * dq(correction), i.e.
 *   the body-frame (right) attitude error dq = conj(q_bn) * q_star, which is
 *   the same frame the covariance is propagated in.
 * - The first step requires a valid star measurement unless the state was
 *   seeded by gnc_ad_strgyromekf_reseed().
 *
 * Adjustable parameters (process noise Q, measurement noise R, P0):
 * - Q: gyro_angle_random_walk_rad_sqrt_s (ARW, rad/sqrt(s)) builds ARW^2 * dt
 *   on the attitude triads; gyro_bias_random_walk_rad_s2_sqrt_hz builds
 *   biasRW^2 * dt on the bias triads.
 * - R: star_tracker_noise_rad[3] is the per-axis star tracker 1-sigma noise
 *   [rad]; the filter uses diag(R_i^2).
 * - P0: initial_attitude_variance_rad2[3] and
 *   initial_bias_variance_rad2_s2[3] seed the covariance on the first fix.
 * See docs/ad_strgyromekf-parameters.md for units, the 42 sensor mapping, and
 * tuning guidance.
 */
#ifndef GNC_AD_STRGYROMEKF_H
#define GNC_AD_STRGYROMEKF_H

#include "gnc/gnc_types.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum gnc_ad_strgyromekf_health {
    GNC_AD_STRGYROMEKF_HEALTH_INVALID = 0,
    GNC_AD_STRGYROMEKF_HEALTH_PROPAGATING = 1,
    GNC_AD_STRGYROMEKF_HEALTH_UPDATED = 2,
    GNC_AD_STRGYROMEKF_HEALTH_DEGRADED = 3
} gnc_ad_strgyromekf_health;

typedef struct gnc_ad_strgyromekf_state {
    double q_bn_scalar_last[4]; /**< Passive q_bn, scalar last, principal sign. */
    double gyro_bias_b_rad_s[3]; /**< Gyro bias estimate [rad/s], body. */
    double covariance[6][6]; /**< Attitude-then-bias error covariance, P0 seed. */
    int initialized; /**< 1 after reseed or first valid star fix. */
} gnc_ad_strgyromekf_state;

typedef struct gnc_ad_strgyromekf_input {
    double star_q_bn_scalar_last[4]; /**< Star-fix passive q_bn, scalar last. */
    double gyro_rate_b_rad_s[3]; /**< Raw gyro omega_bn^b [rad/s], body. */
    int star_tracker_valid; /**< 1 iff star_q_bn_scalar_last is usable. */
} gnc_ad_strgyromekf_input;

typedef struct gnc_ad_strgyromekf_params {
    double sample_time_s; /**< Positive propagation/update interval [s]. */
    double gyro_angle_random_walk_rad_sqrt_s; /**< Q: gyro ARW [rad/sqrt(s)]. */
    double gyro_bias_random_walk_rad_s2_sqrt_hz; /**< Q: bias random walk [rad/s^1.5]. */
    double star_tracker_noise_rad[3]; /**< R: per-axis star 1-sigma [rad]. */
    double initial_bias_b_rad_s[3]; /**< P0 seed: bias guess [rad/s], body. */
    double initial_attitude_variance_rad2[3]; /**< P0 attitude variance [rad^2]. */
    double initial_bias_variance_rad2_s2[3]; /**< P0 bias variance [(rad/s)^2]. */
} gnc_ad_strgyromekf_params;

typedef struct gnc_ad_strgyromekf_output {
    double q_bn_scalar_last[4]; /**< Passive q_bn, scalar last, principal sign. */
    double angular_rate_b_rad_s[3]; /**< Bias-corrected omega_bn^b [rad/s]. */
    double gyro_bias_b_rad_s[3]; /**< Gyro bias estimate [rad/s], body. */
    double kalman_gain[6][3]; /**< Last applied 6x3 Kalman gain. */
    double innovation_rad[3]; /**< Last star-fix innovation [rad], body. */
    double innovation_norm_rad; /**< Euclidean norm of innovation_rad [rad]. */
    int measurement_used; /**< 1 iff this call applied a star fix. */
    int covariance_valid; /**< 1 iff covariance was propagated this call. */
    gnc_ad_strgyromekf_health health; /**< Propagate/update/degraded status. */
} gnc_ad_strgyromekf_output;

void gnc_ad_strgyromekf_init(gnc_ad_strgyromekf_state *state);
int gnc_ad_strgyromekf_reseed(
    const double q_bn_scalar_last[4],
    const double gyro_bias_b_rad_s[3],
    const gnc_ad_strgyromekf_params *params,
    gnc_ad_strgyromekf_state *state);
int gnc_ad_strgyromekf_step(
    const gnc_ad_strgyromekf_input *input,
    const gnc_ad_strgyromekf_params *params,
    gnc_ad_strgyromekf_state *state,
    gnc_ad_strgyromekf_output *output);

#ifdef __cplusplus
}
#endif

#endif /* GNC_AD_STRGYROMEKF_H */
