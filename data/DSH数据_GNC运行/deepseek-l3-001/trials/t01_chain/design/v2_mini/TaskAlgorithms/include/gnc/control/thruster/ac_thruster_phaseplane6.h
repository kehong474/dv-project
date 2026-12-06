#ifndef GNC_AC_THRUSTER_PHASEPLANE6_H
#define GNC_AC_THRUSTER_PHASEPLANE6_H

#include "gnc/gnc_types.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct gnc_ac_thruster_phaseplane6_state {
    double last_attitude_error_rad[3];
} gnc_ac_thruster_phaseplane6_state;

typedef struct gnc_ac_thruster_phaseplane6_input {
    double omega_bn_b_rad_s[3]; /**< Current body rate in B [rad/s]. */
    double attitude_error_rotvec_b_rad[3]; /**< Current attitude error in B [rad]. */
} gnc_ac_thruster_phaseplane6_input;

typedef struct gnc_ac_thruster_phaseplane6_params {
    double attitude_increment_rad;
    double attitude_threshold_low_rad;
    double attitude_threshold_high_rad;
    double rate_deadband_rad_s;
    double rate_threshold_low_rad_s;
    double rate_threshold_high_rad_s;
    double phase_slope_low_s;
    double phase_slope_high_s;
    double pulse_max_s;
    double pulse_min_s;
    double reference_rate_b_rad_s[3];
    double reference_attitude_error_rotvec_b_rad[3];
    int enabled;
    int axis_enabled[3];
    int safety_permit[3];
} gnc_ac_thruster_phaseplane6_params;

typedef struct gnc_ac_thruster_phaseplane6_output {
    double signed_axis_pulse_s[3];
    double branch_id[3];
    double attitude_error_rotvec_b_rad[3];
    double rate_error_b_rad_s[3];
} gnc_ac_thruster_phaseplane6_output;

void gnc_ac_thruster_phaseplane6_init(gnc_ac_thruster_phaseplane6_state *state);
int gnc_ac_thruster_phaseplane6_step(
    const gnc_ac_thruster_phaseplane6_input *input,
    const gnc_ac_thruster_phaseplane6_params *params,
    gnc_ac_thruster_phaseplane6_state *state,
    gnc_ac_thruster_phaseplane6_output *output);

#ifdef __cplusplus
}
#endif

#endif /* GNC_AC_THRUSTER_PHASEPLANE6_H */
