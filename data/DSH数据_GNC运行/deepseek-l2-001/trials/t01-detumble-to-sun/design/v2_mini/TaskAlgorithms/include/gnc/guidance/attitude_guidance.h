/**
 * @file attitude_guidance.h
 * @brief Replannable shortest-arc quaternion maneuver guidance.
 *
 * All q_bn values are unit quaternions with vector components first and scalar
 * last. State is caller-owned and output events are one-call pulses.
 */
#ifndef GNC_ATTITUDE_GUIDANCE_H
#define GNC_ATTITUDE_GUIDANCE_H

#include <stdint.h>

#include "gnc/gnc_types.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct gnc_attitude_guidance_state {
    double last_quaternion[4]; /**< Previous commanded q_bn, scalar last. */
    int phase_flag; /**< Internal primary maneuver phase. */
    uint64_t elapsed_ticks; /**< Authoritative elapsed guidance calls in the active plan. */
    double maneuver_rate_rad_s; /**< Planned peak angular rate [rad/s]. */
    double maneuver_acceleration_rad_s2; /**< Planned angular acceleration [rad/s^2]. */
    double maneuver_axis[3]; /**< Unit shortest-arc rotation axis in body coordinates. */
    double initial_angle_rad; /**< Planned shortest-arc angle [rad]. */
    double hold_quaternion[4]; /**< Plan-start/hold q_bn, scalar last. */
    int secondary_phase_flag; /**< Internal coast/deceleration phase. */
    uint64_t maneuver_id; /**< Plan serial incremented on accepted replanning. */
    int completion_reported; /**< Guards the one-call completion event. */
} gnc_attitude_guidance_state;
/** Reset caller-owned state to hold with identity quaternion. */
void gnc_attitude_guidance_init(gnc_attitude_guidance_state *state);

/* Quaternion sign canonicalization keeps the planned maneuver at or below pi
 * radians. A zero-angle maneuver uses the body X axis as a deterministic
 * rotation axis. */
typedef enum gnc_attitude_guidance_phase {
    GNC_ATTITUDE_GUIDANCE_HOLD = 0,
    GNC_ATTITUDE_GUIDANCE_MANEUVER = 1,
    GNC_ATTITUDE_GUIDANCE_COMPLETE = 2
} gnc_attitude_guidance_phase;

typedef struct gnc_attitude_guidance_input {
    double q_initial_bn[4]; /**< Current/plan-start unit q_bn, scalar last. */
    double q_target_bn[4]; /**< Desired unit q_bn, scalar last. */
    int replan_requested; /**< 1 explicitly replaces the active plan. */
} gnc_attitude_guidance_input;

typedef struct gnc_attitude_guidance_params {
    double sample_time_s; /**< Positive guidance call interval [s]. */
    double accel_time_s; /**< Nonnegative acceleration/deceleration duration [s]. */
    double coast_time_s; /**< Nonnegative constant-rate duration [s]. */
} gnc_attitude_guidance_params;

typedef struct gnc_attitude_guidance_output {
    double q_ref_bn[4]; /**< Commanded unit q_bn, scalar last. */
    double w_ref_rad_s[3]; /**< Commanded angular rate resolved in body [rad/s]. */
    double phase[3]; /**< Phase vector; element 0 is 0/1/2. */
    double debug[8]; /**< Stable diagnostics; entries 0--3 are prior q. */
    gnc_attitude_guidance_phase maneuver_phase; /**< Typed current phase. */
    uint64_t maneuver_id; /**< Current accepted plan serial. */
    uint64_t elapsed_ticks; /**< Authoritative elapsed guidance calls. */
    uint64_t planned_duration_ticks; /**< Quantized plan duration [guidance calls]. */
    double elapsed_time_s; /**< Derived elapsed time in current plan [s]. */
    double planned_duration_s; /**< Total trapezoid plan duration [s]. */
    double progress_fraction; /**< Clamped maneuver progress in [0,1]. */
    int maneuver_completed_event; /**< One-call pulse when plan first completes. */
    int replan_accepted; /**< One-call pulse when requested replan is accepted. */
} gnc_attitude_guidance_output;

int gnc_attitude_guidance_step(const gnc_attitude_guidance_params *params,
                  const double q_initial_bn[4],
                  const double q_target_bn[4],
                  gnc_attitude_guidance_state *state,
                  gnc_attitude_guidance_output *output);
int gnc_attitude_guidance_step_command(
                  const gnc_attitude_guidance_params *params,
                  const gnc_attitude_guidance_input *input,
                  gnc_attitude_guidance_state *state,
                  gnc_attitude_guidance_output *output);


#ifdef __cplusplus
}
#endif

#endif /* GNC_ATTITUDE_GUIDANCE_H */
