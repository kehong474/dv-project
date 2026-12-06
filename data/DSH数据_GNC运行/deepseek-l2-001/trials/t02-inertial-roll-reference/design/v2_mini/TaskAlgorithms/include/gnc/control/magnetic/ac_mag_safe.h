/**
 * @file ac_mag_safe.h
 * @brief Continuous magnetic safe-mode damping and Sun-acquisition law.
 */
#ifndef GNC_AC_MAG_SAFE_H
#define GNC_AC_MAG_SAFE_H

#include "gnc/gnc_types.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct gnc_ac_mag_safe_state {
   double last_magnetic_field_body_t[3]; /**< Previous body field [T]. */
   int magnetic_field_initialized; /**< 1 after the first valid field. */
   double magnetic_moment_a_m2[3]; /**< Last body dipole request [A m^2]. */
   double field_angle_deg; /**< Last field-angle diagnostic [deg]. */
   double candidate_moment_1[3]; /**< Damping candidate [A m^2], body. */
   double candidate_moment_2[3]; /**< Rate-feedforward candidate [A m^2], body. */
   double candidate_moment_3[3]; /**< Sun-capture candidate [A m^2], body. */
   int control_mode; /**< Selected capture branch, 0 or 1. */
} gnc_ac_mag_safe_state;

typedef struct gnc_ac_mag_safe_params {
   double sample_time_s; /**< Positive call interval [s]. */
   double dipole_limit_a_m2; /**< Positive per-axis dipole limit [A m^2]. */
   double feedback_gain_damping; /**< Damping B-dot gain. */
   double reference_rate_gain_damping; /**< Damping reference-rate gain. */
   double feedback_gain_capture; /**< Capture B-dot gain. */
   double reference_rate_gain_capture; /**< Capture reference-rate gain. */
   double sun_capture_gain; /**< Sun-angle capture gain. */
   double reference_rate_body_rad_s[3]; /**< Desired rate [rad/s], body. */
   double target_sun_axis_body[3]; /**< Target Sun direction, body. */
   int wheel_bias_established; /**< 0/1 selects the precession direction. */
   double angle_gate_low_deg; /**< Lower capture angle [deg]. */
   double angle_gate_high_deg; /**< Upper capture angle [deg]. */
} gnc_ac_mag_safe_params;

typedef struct gnc_ac_mag_safe_input {
   double magnetic_field_b_t[3]; /**< Body field [T]. */
   double magnetic_field_derivative_b_t_s[3]; /**< Body B-dot [T/s]. */
   double sun_vector_b_unit[3]; /**< Body Sun direction, unitless. */
   double omega_bn_b_rad_s[3]; /**< Body rate [rad/s], body. */
   int magnetic_field_valid; /**< 1 iff the body field is usable. */
   int sun_vector_valid; /**< 1 iff the Sun vector is usable. */
   int rate_valid; /**< 1 iff omega_bn_b_rad_s is usable. */
   int use_external_bdot; /**< 1 selects B-dot, 0 selects B cross rate. */
} gnc_ac_mag_safe_input;

typedef struct gnc_ac_mag_safe_output {
   double magnetic_moment_a_m2[3]; /**< Limited body dipole [A m^2]. */
   double diagnostics[5]; /**< Field angle, Sun angle, mode, and gates. */
   double candidate_moment_1[3]; /**< Damping candidate [A m^2], body. */
   double candidate_moment_2[3]; /**< Rate-feedforward candidate [A m^2], body. */
   double candidate_moment_3[3]; /**< Sun-capture candidate [A m^2], body. */
} gnc_ac_mag_safe_output;

void gnc_ac_mag_safe_init(gnc_ac_mag_safe_state *state);

/** Behavior-preserved typed implementation. */
int gnc_ac_mag_safe_step(
   const gnc_ac_mag_safe_input *input,
   const gnc_ac_mag_safe_params *params,
   gnc_ac_mag_safe_state *state,
   gnc_ac_mag_safe_output *output);

#ifdef __cplusplus
}
#endif

#endif /* GNC_AC_MAG_SAFE_H */
