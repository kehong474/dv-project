/**
 * @file pose_ctrl_mode_calc.h
 * @brief Execute one selected magnetic, wheel, and thruster control plan.
 *
 * Magnetic laws produce continuous desired dipoles only. AcActuatorAllocate
 * replaces that value with the actual switched dipole before actuator
 * dispatch.
 */
#ifndef GNC_POSE_CTRL_MODE_CALC_H
#define GNC_POSE_CTRL_MODE_CALC_H

#include "gnc/control/magnetic/ac_mag_safe.h"
#include "gnc/control/magnetic/ac_mag_speeddamp.h"
#include "gnc/control/thruster/ac_thruster_phaseplane6.h"
#include "gnc/control/thruster/thruster_rate_damping.h"
#include "gnc/control/wheel/ac_wheel_pd.h"
#include "gnc/control/wheel/ac_wheel_speed.h"
#include "gnc/mode/pose_ctrl_mode_slct.h"

#ifdef __cplusplus
extern "C" {
#endif

#define GNC_POSE_CTRL_MODE_CALC_STATE_SIZE 55u

typedef struct gnc_pose_ctrl_mode_calc_params {
   gnc_ac_mag_safe_params magnetic_safe; /**< Safe magnetic-law parameters. */
   gnc_ac_mag_speeddamp_params magnetic_speed_damping; /**< B-dot damping parameters. */
   gnc_ac_wheel_speed_params wheel_speed; /**< Wheel speed-law parameters. */
   gnc_ac_wheel_pd_params wheel_attitude; /**< Wheel attitude-law parameters. */
   gnc_thruster_rate_damping_params thruster_rate_damping; /**< Rate damping config. */
   gnc_ac_thruster_phaseplane6_params thruster_phase_plane; /**< Phase-plane config. */
} gnc_pose_ctrl_mode_calc_params;

typedef struct gnc_pose_ctrl_mode_calc_input {
   gnc_pose_control_plan plan; /**< Already protected control plan to execute. */
   gnc_fsw_control_input control; /**< Current typed control inputs. */
   const double *wheel_speed_reference_rpm; /**< Caller-owned speed targets [rpm]. */
   size_t wheel_speed_reference_count; /**< Entries in speed target view. */
   int hold_magnetic_control_command; /**< 1 reuses last continuous law output. */
} gnc_pose_ctrl_mode_calc_input;

typedef struct gnc_pose_ctrl_mode_calc_state {
   gnc_ac_mag_safe_state magnetic_safe; /**< Safe magnetic-law state. */
   gnc_ac_wheel_speed_state wheel_speed; /**< Wheel speed-law state. */
   gnc_ac_wheel_pd_state wheel_attitude; /**< Wheel attitude-law state. */
   gnc_thruster_rate_damping_state thruster_rate_damping; /**< Rate-law state. */
   gnc_ac_thruster_phaseplane6_state thruster_phase_plane; /**< Phase-plane state. */
   double held_magnetic_dipole_b_a_m2[3]; /**< Current-cycle continuous request [A m^2]. */
   int held_magnetic_dipole_valid; /**< 1 after first successful magnetic-law call. */
} gnc_pose_ctrl_mode_calc_state;

typedef struct gnc_pose_ctrl_mode_calc_output {
   gnc_fsw_control_output control; /**< Continuous body commands before allocation. */
   double wheel_rotor_torque_nm[GNC_AC_WHEEL_SPEED_MAX_WHEELS]; /**< Speed commands. */
   size_t wheel_count; /**< Valid entries in wheel_rotor_torque_nm. */
} gnc_pose_ctrl_mode_calc_output;

/** Initialize all nested control-law state. A NULL state is ignored. */
void gnc_pose_ctrl_mode_calc_init(gnc_pose_ctrl_mode_calc_state *state);
void AcControlLawManagerInit(gnc_pose_ctrl_mode_calc_state *state);

/* Magnetic branches output a continuous desired dipole. AcActuatorAllocate
 * owns the configured magnetic-control schedule and realized-torque
 * compensation. */
int gnc_pose_ctrl_mode_calc_step(
   const gnc_pose_ctrl_mode_calc_input *input,
   const gnc_pose_ctrl_mode_calc_params *params,
   gnc_pose_ctrl_mode_calc_state *state,
   gnc_pose_ctrl_mode_calc_output *output);
int AcControlLawManagerStep(
   const gnc_pose_ctrl_mode_calc_input *input,
   const gnc_pose_ctrl_mode_calc_params *params,
   gnc_pose_ctrl_mode_calc_state *state,
   gnc_pose_ctrl_mode_calc_output *output);

#ifdef __cplusplus
}
#endif

#endif /* GNC_POSE_CTRL_MODE_CALC_H */
