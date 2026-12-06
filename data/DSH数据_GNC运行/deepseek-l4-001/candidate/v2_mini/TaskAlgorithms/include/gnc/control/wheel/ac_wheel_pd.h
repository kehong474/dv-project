/**
 * @file ac_wheel_pd.h
 * @brief Canonical wheel attitude-PD reference with per-body-axis gains.
 *
 * Law (body axes, i = 0..2):
 *   error_q = principal(q_reference_bn * conj(q_measured_bn))
 *   torque_b_nm[i] =
 *       kp_nm[i] * error_q[i] + kd_nms[i] * (reference_rate_b_rad_s[i]
 *                                            - omega_bn_b_rad_s[i])
 *
 * Each body axis carries an independent proportional and rate gain so that a
 * single call can serve asymmetric inertia, per-axis limit cycles, or axes
 * with different noise or actuator authority. There is no scalar fallback.
 */
#ifndef GNC_AC_WHEEL_PD_H
#define GNC_AC_WHEEL_PD_H

#include "gnc/gnc_types.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct gnc_ac_wheel_pd_params {
    double reference_q_bn[4]; /**< Reference q_bn, scalar last. */
    double reference_rate_b_rad_s[3]; /**< Reference rate [rad/s], body. */
    double kp_nm[3]; /**< Per-body-axis quaternion-vector gains [N m]; index i = body axis i. */
    double kd_nms[3]; /**< Per-body-axis rate gains [N m s]; index i = body axis i. */
} gnc_ac_wheel_pd_params;

typedef struct gnc_ac_wheel_pd_state {
    double attitude_error_integral_s[3]; /**< Reserved integral state [s]. */
} gnc_ac_wheel_pd_state;

typedef struct gnc_ac_wheel_pd_output {
    double control_torque_b_nm[3]; /**< Body torque [N m]. */
} gnc_ac_wheel_pd_output;

typedef struct gnc_ac_wheel_pd_input {
    double measured_q_bn_scalar_last[4]; /**< Measured q_bn, scalar last. */
    double omega_bn_b_rad_s[3]; /**< Body rate [rad/s], body. */
    double sample_time_s; /**< Positive call interval [s]. */
} gnc_ac_wheel_pd_input;

void gnc_ac_wheel_pd_init(gnc_ac_wheel_pd_state *state);
int gnc_ac_wheel_pd_step(
    const gnc_ac_wheel_pd_input *input,
    const gnc_ac_wheel_pd_params *params,
    gnc_ac_wheel_pd_state *state,
    gnc_ac_wheel_pd_output *output);

#ifdef __cplusplus
}
#endif

#endif /* GNC_AC_WHEEL_PD_H */
