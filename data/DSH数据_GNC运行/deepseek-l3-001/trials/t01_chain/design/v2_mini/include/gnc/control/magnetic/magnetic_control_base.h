/**
 * @file magnetic_control_base.h
 * @brief Fixed-period magnetic-torquer switching and magnetometer interlock.
 *
 * Control laws supply a continuous desired body-frame dipole. This component
 * alone converts that request into -1/0/+1 switch commands using a fixed
 * 4 s cycle: 3 s active control followed by 1 s all-off settling. The caller
 * advances the state once per control tick. Protocol boundaries are evaluated
 * only with integer tick counts; seconds are retained only for configuration
 * and telemetry. The control period need not divide the magnetic-control
 * period.
 */
#ifndef GNC_MAGNETIC_CONTROL_BASE_H
#define GNC_MAGNETIC_CONTROL_BASE_H

#include <stdint.h>

#include "gnc/gnc_types.h"

#ifdef __cplusplus
extern "C" {
#endif

#define GNC_MAGNETIC_CONTROL_CYCLE_PERIOD_S 4.0 /**< Fixed full cycle [s]. */
#define GNC_MAGNETIC_CONTROL_ACTIVE_PERIOD_S 3.0 /**< Switching window [s]. */
#define GNC_MAGNETIC_CONTROL_DEMAGNETIZE_PERIOD_S 1.0 /**< All-off window [s]. */

typedef enum gnc_magnetic_control_phase {
   GNC_MAGNETIC_CONTROL_IDLE = 0, /**< Disabled; magnetometer may be sampled. */
   GNC_MAGNETIC_CONTROL_WAIT_FIELD = 1, /**< Read requested; waiting for one fresh field. */
   GNC_MAGNETIC_CONTROL_CONTROL = 2, /**< Within the 0--3 s switch window. */
   GNC_MAGNETIC_CONTROL_DEMAGNETIZE = 3, /**< Within the 3--4 s all-off window. */
   GNC_MAGNETIC_CONTROL_FAULT_SETTLE = 4 /**< Disabled/faulted 1 s all-off settle. */
} gnc_magnetic_control_phase;

typedef struct gnc_magnetic_control_base_params {
   double control_period_s; /**< Duration of one Manager control tick [s]. */
   double maximum_dipole_b_a_m2[3]; /**< Positive X/Y/Z full-on dipoles [A m^2]. */
} gnc_magnetic_control_base_params;

typedef struct gnc_magnetic_control_base_input {
   uint64_t control_tick; /**< Monotonic Manager tick for this invocation. */
   int enabled; /**< 1 requests magnetic control; 0 requests a safe exit. */
   int faulted; /**< 1 forces all axes off and starts a fresh 1 s settle. */
   int fresh_magnetic_field_valid; /**< 1 iff the field is a newly completed sample. */
   double fresh_magnetic_field_b_t[3]; /**< Fresh body-frame magnetometer sample [T]. */
   double desired_dipole_b_a_m2[3]; /**< Continuous body dipole latched at cycle start [A m^2]. */
} gnc_magnetic_control_base_input;

typedef struct gnc_magnetic_control_base_state {
   gnc_magnetic_control_phase phase; /**< Current protocol state. */
   uint64_t cycle_index; /**< Current/latest cycle serial; first cycle is 1. */
   uint64_t cycle_start_tick; /**< Manager tick that started the active cycle. */
   uint64_t settle_start_tick; /**< Manager tick that started fault/exit settling. */
   double held_magnetic_field_b_t[3]; /**< Field latched at cycle start [T], body. */
   double latched_desired_dipole_b_a_m2[3]; /**< Cycle request [A m^2], body. */
   double planned_on_time_s[3]; /**< Ideal X/Y/Z pulse widths in [0,3] s. */
   double actual_on_time_s[3]; /**< Quantized executed pulse widths [s]. */
   int polarity[3]; /**< Latched X/Y/Z signs, each exactly -1, 0, or +1. */
   int axis_on[3]; /**< Internal X/Y/Z energized flags, each 0 or 1. */
   uint64_t last_step_tick; /**< Last accepted Manager control tick. */
   int tick_initialized; /**< 1 after the first successful step. */
   int held_magnetic_field_valid; /**< 1 while a cycle owns a field sample. */
   int initialized; /**< Lifecycle guard set only by init(). */
} gnc_magnetic_control_base_state;

typedef struct gnc_magnetic_control_base_output {
   gnc_magnetic_control_phase phase; /**< State after processing this input. */
   uint64_t cycle_index; /**< Current/latest magnetic cycle serial. */
   double phase_time_s; /**< Elapsed time in the reported phase [s]. */
   double held_magnetic_field_b_t[3]; /**< Cycle-start body field [T]. */
   double desired_dipole_b_a_m2[3]; /**< Latched continuous request [A m^2]. */
   double actual_dipole_b_a_m2[3]; /**< Instantaneous switched dipole [A m^2]. */
   double planned_on_time_s[3]; /**< Ideal X/Y/Z pulse widths [s]. */
   double actual_on_time_s[3]; /**< Widths at observed switch edges [s]. */
   int polarity[3]; /**< Planned X/Y/Z signs, each -1, 0, or +1. */
   int switch_command[3]; /**< Hardware command per axis: -1, 0, or +1 only. */
   int magnetometer_read_request; /**< One-call pulse requesting a fresh sample. */
   int magnetometer_sample_accepted; /**< Pulse when a fresh sample starts a cycle. */
   int raw_magnetometer_read_allowed; /**< Level: raw sampling is admissible. */
   int held_magnetic_field_valid; /**< Level: a cycle owns a field sample. */
   int coil_energized; /**< Level: at least one MTB axis is energized. */
   int raw_magnetometer_valid; /**< Alias of read_allowed. */
   int cycle_completed; /**< One-call pulse at completion of a full 4 s cycle. */
} gnc_magnetic_control_base_output;

/** Reset caller-owned state to IDLE. A NULL state is ignored. */
void gnc_magnetic_control_base_init(
   gnc_magnetic_control_base_state *state);
void AcMagneticCycleManagerInit(gnc_magnetic_control_base_state *state);

/**
 * Return 1 only when a raw magnetometer sample is physically admissible.
 * During CONTROL/DEMAGNETIZE this remains 0 until the configured number of
 * control ticks covering 4 s has elapsed; after fault or disable it remains 0
 * until the ticks covering 1 s of all-off settling have elapsed. Invalid
 * arguments return 0.
 */
int gnc_magnetic_control_base_magnetometer_allowed(
   const gnc_magnetic_control_base_state *state,
   const gnc_magnetic_control_base_params *params,
   uint64_t control_tick);
int AcMagneticCycleManagerMagnetometerAllowed(
   const gnc_magnetic_control_base_state *state,
   const gnc_magnetic_control_base_params *params,
   uint64_t control_tick);

/**
 * Advance the magnetic protocol to input->control_tick.
 *
 * Entering WAIT_FIELD emits one magnetometer read request. A valid fresh field
 * may start a cycle only on a later control tick; a request and sample
 * acceptance are never reported by the same invocation. The accepted field
 * and desired dipole are latched for the full cycle. Mid-cycle desired-command changes are
 * ignored. Switch edges occur on calls to this function, so
 * pulse-width error is bounded by the caller's maximum step interval. State
 * and output are committed only on GNC_STATUS_OK. After interrupted control,
 * WAIT_FIELD and its single request persist across disabled ticks; a later
 * enable consumes a fresh sample without emitting another request.
 *
 * @return GNC_STATUS_OK, or GNC_STATUS_BAD_ARGUMENT for an invalid pointer,
 * parameter, flag, non-finite value, or decreasing control tick.
 */
int gnc_magnetic_control_base_step(
   const gnc_magnetic_control_base_input *input,
   const gnc_magnetic_control_base_params *params,
   gnc_magnetic_control_base_state *state,
   gnc_magnetic_control_base_output *output);
int AcMagneticCycleManagerStep(
   const gnc_magnetic_control_base_input *input,
   const gnc_magnetic_control_base_params *params,
   gnc_magnetic_control_base_state *state,
   gnc_magnetic_control_base_output *output);

#ifdef __cplusplus
}
#endif

#endif /* GNC_MAGNETIC_CONTROL_BASE_H */
