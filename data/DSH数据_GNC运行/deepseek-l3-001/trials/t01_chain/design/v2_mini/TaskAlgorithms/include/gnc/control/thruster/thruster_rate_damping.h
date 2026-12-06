#ifndef GNC_THRUSTER_RATE_DAMPING_H
#define GNC_THRUSTER_RATE_DAMPING_H

#include "gnc/gnc_types.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct gnc_thruster_rate_damping_input {
   double omega_bn_b_rad_s[3]; /**< Body rate resolved in B [rad/s]. */
   double sample_time_s; /**< Positive control interval [s]. */
} gnc_thruster_rate_damping_input;

typedef struct gnc_thruster_rate_damping_params {
   double rate_enter_rad_s;
   double rate_exit_rad_s;
   double pulse_high_s;
   double pulse_hold_s;
   double reference_rate_b_rad_s[3];
   int enabled;
   int axis_enabled[3];
   int safety_permit[3];
} gnc_thruster_rate_damping_params;

typedef struct gnc_thruster_rate_damping_state {
   int firing_latch[3];
} gnc_thruster_rate_damping_state;

typedef struct gnc_thruster_rate_damping_output {
   double signed_axis_pulse_s[3];
   int firing_latch[3];
} gnc_thruster_rate_damping_output;

void gnc_thruster_rate_damping_init(
   gnc_thruster_rate_damping_state *state);

int gnc_thruster_rate_damping_step(
   const gnc_thruster_rate_damping_input *input,
   const gnc_thruster_rate_damping_params *params,
   gnc_thruster_rate_damping_state *state,
   gnc_thruster_rate_damping_output *output);

#ifdef __cplusplus
}
#endif

#endif
