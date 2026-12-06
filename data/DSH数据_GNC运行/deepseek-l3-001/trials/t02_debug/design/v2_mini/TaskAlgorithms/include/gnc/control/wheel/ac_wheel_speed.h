/**
 * @file ac_wheel_speed.h
 * @brief Canonical wheel-speed control reference.
 */
#ifndef GNC_AC_WHEEL_SPEED_H
#define GNC_AC_WHEEL_SPEED_H

#include "gnc/control/wheel/wheel_types.h"
#include "gnc/gnc_types.h"

#ifdef __cplusplus
extern "C" {
#endif

#define GNC_AC_WHEEL_SPEED_MAX_WHEELS 16u

typedef enum gnc_wheel_speed_feedback_source {
   GNC_WHEEL_SPEED_FEEDBACK_CONTINUOUS_SI = 0,
   GNC_WHEEL_SPEED_FEEDBACK_QUANTIZED_DISPLAY = 1
} gnc_wheel_speed_feedback_source;

typedef struct gnc_ac_wheel_speed_params {
   double kp_nm_per_rpm; /**< Proportional gain [N m/rpm]. */
   double ki_nm_per_rpm_s; /**< Integral gain [N m/(rpm s)]. */
   double integral_limit_rpm_s; /**< Integral limit [rpm s]. */
   double momentum_limit_fraction; /**< Usable momentum fraction [0,1]. */
   int project_to_nullspace; /**< 1 removes net body torque. */
   gnc_wheel_speed_feedback_source feedback_source; /**< Feedback selector. */
} gnc_ac_wheel_speed_params;

typedef struct gnc_ac_wheel_speed_state {
   double integral_error_rpm_s[GNC_AC_WHEEL_SPEED_MAX_WHEELS]; /**< Error integrals [rpm s]. */
} gnc_ac_wheel_speed_state;

typedef struct gnc_ac_wheel_speed_output {
   double wheel_torque_nm[GNC_AC_WHEEL_SPEED_MAX_WHEELS]; /**< Rotor torque [N m]. */
   double speed_error_rpm[GNC_AC_WHEEL_SPEED_MAX_WHEELS]; /**< Speed error [rpm]. */
   double net_rotor_torque_b_nm[3]; /**< Net body torque [N m]. */
   double applied_scale; /**< Common command scale [0,1]. */
   unsigned int limited_mask; /**< Bit i flags a limited wheel. */
   size_t wheel_count; /**< Number of valid wheel entries. */
} gnc_ac_wheel_speed_output;

typedef struct gnc_ac_wheel_speed_input {
   double sample_time_s; /**< Positive call interval [s]. */
   const gnc_wheel_feedback *wheels; /**< Caller-owned wheel array. */
   size_t wheel_count; /**< Number of readable wheel entries. */
   const double *reference_rpm; /**< Reference speeds [rpm]. */
   size_t reference_count; /**< Number of reference speeds. */
} gnc_ac_wheel_speed_input;

void gnc_ac_wheel_speed_init(gnc_ac_wheel_speed_state *state);
int gnc_ac_wheel_speed_step(
   const gnc_ac_wheel_speed_input *input,
   const gnc_ac_wheel_speed_params *params,
   gnc_ac_wheel_speed_state *state,
   gnc_ac_wheel_speed_output *output);

#ifdef __cplusplus
}
#endif

#endif /* GNC_AC_WHEEL_SPEED_H */
