/**
 * @file gnc_fsw_types.h
 * @brief Simulator-independent data contracts shared by GNC flight software.
 *
 * SI units are mandatory unless a field suffix explicitly states otherwise.
 * Vector suffixes identify the coordinate frame: _b is spacecraft body, _n is
 * the inertial navigation frame, and _o is the orbit frame. q_bn and C_bn map
 * N-frame coordinates into B-frame coordinates; quaternions store vector
 * components first and the scalar last. A consumer must test the corresponding
 * valid_mask bit before reading optional data. Producers clear invalid fields
 * when practical, but a cleared value never substitutes for a validity bit.
 */
#ifndef GNC_FSW_TYPES_H
#define GNC_FSW_TYPES_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define GNC_FSW_MAX_STAR_TRACKERS 4u /**< Fixed capacity of star-tracker arrays. */

enum gnc_fsw_validity {
   GNC_FSW_TIME_VALID = UINT64_C(1) << 0, /**< Optional sample/J2000 epoch metadata is valid. */
   GNC_FSW_ATTITUDE_VALID = UINT64_C(1) << 1, /**< q_bn attitude is valid. */
   GNC_FSW_RATE_VALID = UINT64_C(1) << 2, /**< Estimated body rate is valid. */
   GNC_FSW_GYRO_VALID = UINT64_C(1) << 3, /**< Raw gyro rate is valid. */
   GNC_FSW_MAGNETIC_FIELD_B_VALID = UINT64_C(1) << 4, /**< Body field is valid. */
   GNC_FSW_MAGNETIC_FIELD_N_VALID = UINT64_C(1) << 5, /**< N-frame field is valid. */
   GNC_FSW_SUN_VECTOR_B_VALID = UINT64_C(1) << 6, /**< Body Sun vector is valid. */
   GNC_FSW_SUN_VECTOR_N_VALID = UINT64_C(1) << 7, /**< N-frame Sun vector is valid. */
   GNC_FSW_STAR_TRACKER_VALID = UINT64_C(1) << 8, /**< Per-unit star data may be used. */
   GNC_FSW_EPHEMERIS_VALID = UINT64_C(1) << 9, /**< Position and velocity are valid. */
   GNC_FSW_WHEEL_FEEDBACK_VALID = UINT64_C(1) << 10, /**< Wheel array is valid. */
   GNC_FSW_FRAME_ON_VALID = UINT64_C(1) << 11, /**< C_on transform is valid. */
   GNC_FSW_ORBIT_RATE_VALID = UINT64_C(1) << 12, /**< Orbit-frame rate is valid. */
   GNC_FSW_MAGNETIC_FIELD_DERIVATIVE_B_VALID = UINT64_C(1) << 13 /**< Body-field derivative is valid. */
};

typedef enum gnc_fsw_magnetic_field_source {
   GNC_FSW_MAGNETIC_FIELD_SOURCE_INVALID = 0, /**< No usable body field. */
   GNC_FSW_MAGNETIC_FIELD_SOURCE_MAGNETOMETER = 1, /**< Raw/conditioned sensor. */
   GNC_FSW_MAGNETIC_FIELD_SOURCE_ATTITUDE = 2 /**< N-frame model rotated by attitude. */
} gnc_fsw_magnetic_field_source;

typedef enum gnc_fsw_sun_vector_source {
   GNC_FSW_SUN_VECTOR_SOURCE_INVALID = 0, /**< No usable body Sun vector. */
   GNC_FSW_SUN_VECTOR_SOURCE_SENSOR = 1, /**< Sun-sensor measurement. */
   GNC_FSW_SUN_VECTOR_SOURCE_ATTITUDE = 2, /**< N-frame vector rotated by attitude. */
   GNC_FSW_SUN_VECTOR_SOURCE_GYRO_PROPAGATED = 3 /**< Previous vector propagated by gyro. */
} gnc_fsw_sun_vector_source;

typedef enum gnc_fsw_angular_rate_source {
   GNC_FSW_ANGULAR_RATE_SOURCE_B_DOT = 0, /**< Rate represented by magnetic derivative. */
   GNC_FSW_ANGULAR_RATE_SOURCE_EKF = 1, /**< Filter-estimated body rate. */
   GNC_FSW_ANGULAR_RATE_SOURCE_GYRO = 2, /**< Gyro-derived body rate. */
   GNC_FSW_ANGULAR_RATE_SOURCE_ATTITUDE_DIFFERENCE = 3 /**< Differenced attitudes. */
} gnc_fsw_angular_rate_source;

typedef struct gnc_fsw_signal_meta {
   int valid; /**< 1 iff the value is available to flight software. */
   unsigned int source; /**< Producer-defined source identifier. */
   double sample_time_j2000_s; /**< Measurement/model epoch [s from J2000]. */
} gnc_fsw_signal_meta;

typedef struct gnc_fsw_measurement_set {
   uint64_t valid_mask; /**< Measurement validity bits only. */
   long spacecraft_id; /**< Task/simulator spacecraft identifier. */
   double sample_time_s; /**< Positive nominal FSW sample interval [s]. */
   double time_j2000_s; /**< Absolute seconds from J2000 epoch. */
   gnc_fsw_signal_meta time_meta; /**< Timestamp provenance and validity. */
   double gyro_rate_b_rad_s[3]; /**< Raw body-axis gyro rate [rad/s]. */
   gnc_fsw_signal_meta gyro_meta; /**< Gyro provenance and sample epoch. */
   double magnetic_field_b_t[3]; /**< Magnetometer/model field in body axes [T]. */
   gnc_fsw_signal_meta magnetic_field_b_meta; /**< Magnetometer provenance. */
   double magnetic_field_derivative_b_t_s[3]; /**< Body field derivative [T/s]. */
   gnc_fsw_signal_meta magnetic_field_derivative_b_meta; /**< Derivative provenance. */
   double sun_vector_b_unit[3]; /**< Unit direction from spacecraft to Sun, body. */
   gnc_fsw_signal_meta sun_vector_b_meta; /**< Sun sensor provenance. */
   double star_q_bn_scalar_last[GNC_FSW_MAX_STAR_TRACKERS][4]; /**< Per-unit q_bn. */
   double star_variance_rad2[GNC_FSW_MAX_STAR_TRACKERS]; /**< Isotropic variance [rad^2]. */
   unsigned int star_valid_mask; /**< Bit i validates star arrays at index i. */
   size_t star_tracker_count; /**< Populated array length, at most the fixed maximum. */
   gnc_fsw_signal_meta star_tracker_meta[GNC_FSW_MAX_STAR_TRACKERS]; /**< Per-unit provenance. */
} gnc_fsw_measurement_set;

typedef struct gnc_fsw_environment_state {
   uint64_t valid_mask; /**< Environment/model validity bits only. */
   double time_j2000_s; /**< Model epoch [s from J2000]. */
   double magnetic_field_n_t[3]; /**< Environmental field in N axes [T]. */
   gnc_fsw_signal_meta magnetic_field_n_meta; /**< Field-model provenance. */
   double sun_vector_n_unit[3]; /**< Unit direction from spacecraft to Sun, N frame. */
   gnc_fsw_signal_meta sun_vector_n_meta; /**< Ephemeris/model provenance. */
   double position_n_m[3]; /**< Spacecraft position in N frame [m]. */
   double velocity_n_m_s[3]; /**< Spacecraft velocity in N frame [m/s]. */
   gnc_fsw_signal_meta ephemeris_meta; /**< Ephemeris provenance. */
   double c_on_row_major[9]; /**< Row-major transform from N coordinates to O. */
   gnc_fsw_signal_meta frame_on_meta; /**< Orbit-frame provenance. */
   double orbit_angular_rate_on_o_rad_s[3]; /**< O wrt N, resolved in O [rad/s]. */
   gnc_fsw_signal_meta orbit_rate_meta; /**< Orbit-rate provenance. */
} gnc_fsw_environment_state;

typedef struct gnc_fsw_determination_input {
   uint64_t valid_mask; /**< Union of measurement and environment validity. */
   gnc_fsw_measurement_set measurements; /**< Raw/conditioned sensor samples. */
   gnc_fsw_environment_state environment; /**< Reference models, never plant truth. */
} gnc_fsw_determination_input;

typedef struct gnc_fsw_navigation_state {
   uint64_t valid_mask; /**< Valid attitude/rate/ephemeris result bits. */
   double q_bn_scalar_last[4]; /**< Unit q_bn, vector first and scalar last. */
   double omega_bn_b_rad_s[3]; /**< B wrt N angular rate resolved in B [rad/s]. */
   double position_n_m[3]; /**< Estimated spacecraft position in N [m]. */
   double velocity_n_m_s[3]; /**< Estimated spacecraft velocity in N [m/s]. */
   double gyro_bias_b_rad_s[3]; /**< Estimated body-axis gyro bias [rad/s]. */
} gnc_fsw_navigation_state;

typedef struct gnc_fsw_guidance_command {
   uint64_t valid_mask; /**< Valid reference attitude/rate/ephemeris bits. */
   double reference_q_bn_scalar_last[4]; /**< Desired unit q_bn, scalar last. */
   double reference_rate_b_rad_s[3]; /**< Desired B wrt N rate in B [rad/s]. */
   double reference_position_n_m[3]; /**< Desired position in N [m]. */
   double reference_velocity_n_m_s[3]; /**< Desired velocity in N [m/s]. */
} gnc_fsw_guidance_command;

typedef struct gnc_fsw_wheel_feedback {
   double axis_b_unit[3]; /**< Unit positive rotor axis resolved in body frame. */
   double momentum_nms; /**< Signed rotor momentum along axis [N m s]. */
   double speed_rad_s; /**< Signed rotor speed [rad/s]. */
   double speed_rpm; /**< Continuous speed converted to [rev/min]. */
   double speed_quantized_rpm; /**< Quantized telemetry/display speed [rev/min]. */
   double inertia_kg_m2; /**< Positive rotor inertia about spin axis [kg m^2]. */
   double torque_limit_nm; /**< Nonnegative absolute rotor torque limit [N m]. */
   double momentum_limit_nms; /**< Nonnegative absolute momentum limit [N m s]. */
} gnc_fsw_wheel_feedback;

typedef struct gnc_fsw_control_input {
   uint64_t valid_mask; /**< Validity bits for all nested/direct inputs. */
   double sample_time_s; /**< Positive controller call interval [s]. */
   gnc_fsw_navigation_state navigation; /**< Current estimated state. */
   gnc_fsw_guidance_command guidance; /**< Current reference command. */
   double magnetic_field_b_t[3]; /**< Selected usable body magnetic field [T]. */
   double magnetic_field_derivative_b_t_s[3]; /**< Body field derivative [T/s]. */
   double sun_vector_b_unit[3]; /**< Selected unit Sun direction in body axes. */
   gnc_fsw_magnetic_field_source magnetic_field_b_source; /**< Field provenance. */
   gnc_fsw_sun_vector_source sun_vector_b_source; /**< Sun-vector provenance. */
   gnc_fsw_angular_rate_source angular_rate_b_source; /**< Rate-law provenance. */
   int attitude_error_rotvec_b_valid; /**< 1 validates the explicit rotation vector. */
   double attitude_error_rotvec_b_rad[3]; /**< Reference-to-current error in B [rad]. */
   const gnc_fsw_wheel_feedback *wheels; /**< Caller-owned array of wheel feedback. */
   size_t wheel_count; /**< Number of readable entries in wheels. */
} gnc_fsw_control_input;

typedef struct gnc_fsw_control_output {
   uint64_t valid_mask; /**< Input-validity provenance retained by the law. */
   double body_torque_nm[3]; /**< Continuous desired body torque [N m]. */
   double magnetic_dipole_b_a_m2[3]; /**< Continuous desired body dipole [A m^2]. */
   double body_force_n[3]; /**< Continuous desired body force [N]. */
   double axis_pulse_s[3]; /**< Signed task-level thruster pulse request [s]. */
} gnc_fsw_control_output;

typedef struct gnc_fsw_system_input {
   uint64_t valid_mask; /**< System-level availability bits. */
   gnc_fsw_measurement_set measurements; /**< Adapted raw/conditioned measurements. */
   gnc_fsw_environment_state environment; /**< Environment/reference model state. */
   gnc_fsw_navigation_state navigation; /**< Optional externally estimated state. */
   const gnc_fsw_wheel_feedback *wheels; /**< Caller-owned wheel feedback array. */
   size_t wheel_count; /**< Number of readable entries in wheels. */
} gnc_fsw_system_input;

typedef struct gnc_fsw_relative_navigation {
   uint64_t valid_mask; /**< TIME/EPHEMERIS bits for the relative state. */
   long primary_spacecraft_id; /**< Observer spacecraft identifier. */
   long target_spacecraft_id; /**< Tracked spacecraft identifier. */
   double sample_time_s; /**< Positive relative-navigation interval [s]. */
   double time_j2000_s; /**< Measurement epoch, seconds from J2000. */
   double relative_position_n_m[3]; /**< target minus primary position in N [m]. */
   double relative_velocity_n_m_s[3]; /**< target minus primary velocity in N [m/s]. */
} gnc_fsw_relative_navigation;

#ifdef __cplusplus
}
#endif

#endif /* GNC_FSW_TYPES_H */
