#ifndef AC_FSW_TYPES_H
#define AC_FSW_TYPES_H

#include <stddef.h>
#include <stdint.h>
#include "AcTaskPolicy.h"
#include "AcGuidanceRuntime.h"
#include "AcTaskTelemetry.generated.h"
#include "AcConditionGates.h"

#define AC_FSW_MAX_TASK_METRICS 64u

#include "AcMomentumUnloadManager.h"
#include "gnc/actuator/thruster_allocation/thruster_allocator.h"
#include "gnc/actuator/wheel/reaction_wheel_allocator.h"
#include "gnc/control/magnetic/magnetic_control_base.h"
#include "gnc/fsw/gnc_fsw_types.h"
#include "gnc/guidance/attitude_guidance.h"
#include "gnc/guidance/target_track_guidance.h"
#include "gnc/guidance/vector_frame_guidance.h"
#include "gnc/mode/pose_ctrl_mode_calc.h"
#include "gnc/mode/pose_ctrl_mode_slct.h"
#include "gnc/mode/pose_work_mode_proc.h"
#include "gnc/sensing_and_estimation/ad_doublevectordetermine.h"
#include "gnc/sensing_and_estimation/ad_dualstartrackerdetermine.h"
#include "gnc/sensing_and_estimation/ad_gyro_jifen_qbinew.h"
#include "gnc/sensing_and_estimation/ad_onlybystr.h"
#include "gnc/sensing_and_estimation/ad_strgyromekf.h"

#ifdef __cplusplus
extern "C" {
#endif

#define AC_FSW_MAX_WHEELS 16u
#define AC_FSW_MAX_MAGNETORQUERS 16u
#define AC_FSW_MAX_THRUSTERS 32u
#define AC_FSW_MAX_STAR_TRACKERS 4u
#define AC_FSW_MAX_SIGNALS 63u
#define AC_FSW_MAX_CONDITION_GATES AC_CONDITION_GATE_STATE_LIMIT

#define AC_FSW_INVALID_MODE_ID UINT32_C(0)
#define AC_FSW_DEFAULT_INITIAL_MODE_ID UINT32_C(1)
#define AC_FSW_DEFAULT_SAFE_MODE_ID UINT32_C(7)

#define AC_GUIDANCE_FLAG_TASK_TEMPLATE (UINT32_C(1) << 0)

/* Mission condition bits are intentionally stable. Generated transition tables
 * use these bits, and AcMissionMode is the sole producer for each cycle. */
enum AcMissionConditionBit {
   AC_MISSION_CONDITION_BODY_RATE_GOOD = 0,
   AC_MISSION_CONDITION_WHEEL_SPINUP_COMPLETE = 1,
   AC_MISSION_CONDITION_SUN_ACQUIRED = 2,
   AC_MISSION_CONDITION_MANEUVER_COMPLETE = 3,
   AC_MISSION_CONDITION_HARDWARE_FAULT = 4,
   AC_MISSION_CONDITION_ATTITUDE_TIMEOUT = 5,
   AC_MISSION_CONDITION_RECOVERY_READY = 6
};

enum AcMissionFaultBit {
   AC_MISSION_FAULT_SENSOR_LOSS = 0,
   AC_MISSION_FAULT_ACTUATOR_LOSS = 1,
   AC_MISSION_FAULT_CONFIGURATION = 2,
   AC_MISSION_FAULT_EXECUTION = 3
};

enum AcWorkModeEntryAction {
   AC_ENTRY_ACTION_NONE = 0u,
   AC_ENTRY_ACTION_CAPTURE_SUN_REFERENCE = UINT32_C(1) << 0,
   AC_ENTRY_ACTION_START_MANEUVER = UINT32_C(1) << 1,
   AC_ENTRY_ACTION_HOLD_MANEUVER_TARGET = UINT32_C(1) << 2,
   AC_ENTRY_ACTION_RESET_CONTROL_STATE = UINT32_C(1) << 3,
   AC_ENTRY_ACTION_REQUEST_MOMENTUM_UNLOAD = UINT32_C(1) << 4
};

typedef enum AcFswFault {
   AC_FSW_FAULT_NONE = 0,
   AC_FSW_FAULT_BAD_ARGUMENT = 1,
   AC_FSW_FAULT_CONFIGURATION = 2,
   AC_FSW_FAULT_SENSOR_INPUT = 3,
   AC_FSW_FAULT_MISSION_MODE = 4,
   AC_FSW_FAULT_WORK_MODE = 5,
   AC_FSW_FAULT_DETERMINATION = 6,
   AC_FSW_FAULT_GUIDANCE = 7,
   AC_FSW_FAULT_CONTROL_MODE = 8,
   AC_FSW_FAULT_CONTROL = 9,
   AC_FSW_FAULT_ACTUATOR_ALLOCATION = 10,
   AC_FSW_FAULT_ACTUATOR_COMMIT = 11,
   AC_FSW_FAULT_TELEMETRY = 12
} AcFswFault;

typedef enum AcFswExecutionState {
   AC_FSW_EXECUTION_RUNNING = 0,
   AC_FSW_EXECUTION_HALTED = 1
} AcFswExecutionState;

typedef struct AcControlPlan {
   gnc_pose_magnetic_control_mode magnetic_mode;
   gnc_pose_wheel_control_mode wheel_mode;
   gnc_pose_thruster_control_mode thruster_mode;
   gnc_pose_primary_control_channel primary_channel;
} AcControlPlan;

typedef struct AcWorkModeDefinition {
   uint32_t mode_id;
   uint32_t flags;
   uint32_t work_word;
   uint32_t determination_mode_id;
   uint32_t guidance_mode_id;
   uint32_t control_plan_id;
   uint32_t determination_word;
   uint32_t guidance_word;
   uint32_t control_word;
   const struct AcDeterminationModeDefinition *determination;
   const struct AcGuidanceModeDefinition *guidance;
   const struct AcControlPlanDefinition *control;
   uint32_t entry_actions;
   uint32_t exit_actions;
   int reset_control_state_on_entry;
   const gnc_pose_work_mode_transition *transitions;
   size_t transition_count;
   const double *wheel_speed_reference_rpm;
   size_t wheel_speed_reference_count;
} AcWorkModeDefinition;

typedef enum AcDeterminationClass {
   AC_DETERMINATION_ORBIT_ENTRY = 1,
   AC_DETERMINATION_NORMAL = 2,
   AC_DETERMINATION_OBSERVATION = 3
} AcDeterminationClass;

typedef enum AcDeterminationAttitudeSource {
   AC_DETERMINATION_ATTITUDE_INVALID = 0,
   AC_DETERMINATION_ATTITUDE_STAR = 1,
   AC_DETERMINATION_ATTITUDE_GYRO_INTEGRATED = 2,
   AC_DETERMINATION_ATTITUDE_DOUBLE_VECTOR = 3,
   AC_DETERMINATION_ATTITUDE_MEKF = 4
} AcDeterminationAttitudeSource;

typedef enum AcDeterminationRateSource {
   AC_DETERMINATION_RATE_INVALID = 0,
   AC_DETERMINATION_RATE_EKF = 1,
   AC_DETERMINATION_RATE_GYRO = 2,
   AC_DETERMINATION_RATE_STAR_DIFFERENCE = 3
} AcDeterminationRateSource;

typedef struct AcDeterminationPolicyParams {
   double target_sun_axis_b_unit[3];
   gnc_ad_doublevectordetermine_params double_vector;
   gnc_ad_dualstartrackerdetermine_params dual_star;
   gnc_ad_gyro_jifen_qbinew_params gyro_integrator;
   gnc_ad_onlybystr_params star_difference;
   gnc_ad_strgyromekf_params mekf;
} AcDeterminationPolicyParams;

typedef struct AcDeterminationPolicyState {
   gnc_ad_doublevectordetermine_state double_vector;
   gnc_ad_dualstartrackerdetermine_state dual_star;
   gnc_ad_gyro_jifen_qbinew_state gyro_integrator;
   gnc_ad_onlybystr_state star_difference;
   gnc_ad_strgyromekf_state mekf;
   double previous_fused_star_q_bn_scalar_last[4];
   int previous_fused_star_valid;
   int gyro_integrator_seed_valid;
   double last_q_bn_scalar_last[4];
   int last_q_valid;
   double steady_filtered_q_bn_scalar_last[4];
   int steady_filtered_q_valid;
   uint32_t active_work_mode_id;
   AcDeterminationClass active_class;
   int initialized;
} AcDeterminationPolicyState;

typedef struct AcDeterminationModeDefinition {
   uint32_t mode_id;
   AcDeterminationClass policy;
   AcDeterminationPolicyParams params;
} AcDeterminationModeDefinition;

typedef enum gnc_pose_guidance_provider {
   GNC_POSE_GUIDANCE_HOLD = 0,
   GNC_POSE_GUIDANCE_ATTITUDE_MANEUVER = 1,
   GNC_POSE_GUIDANCE_TARGET_TRACK = 2,
   GNC_POSE_GUIDANCE_DIRECT = 3,
   GNC_POSE_GUIDANCE_VECTOR_FRAME = 4,
   GNC_POSE_GUIDANCE_NONE = 5
} gnc_pose_guidance_provider;

typedef struct gnc_pose_guidance_params {
   gnc_attitude_guidance_params attitude_maneuver;
   gnc_target_track_guidance_params target_track;
   gnc_vector_frame_guidance_params vector_frame;
} gnc_pose_guidance_params;

typedef struct AcGuidanceModeDefinition {
   uint32_t mode_id;
   uint32_t flags;
   gnc_pose_guidance_provider provider;
   gnc_pose_guidance_params params;
} AcGuidanceModeDefinition;

typedef struct AcControlPlanDefinition {
   uint32_t mode_id;
   AcControlPlan plan;
   size_t minimum_speed_wheels;
   size_t minimum_attitude_wheels;
   size_t minimum_thrusters;
   int enable_magnetic_safe_fallback;
   int momentum_unload_enabled;
   AcMomentumUnloadParams momentum_unload;
   gnc_reaction_wheel_allocator_params wheel_allocator;
   gnc_thruster_allocator_params thruster_allocator;
   gnc_pose_ctrl_mode_calc_params calc_params;
} AcControlPlanDefinition;

typedef struct gnc_adcs_determination_output {
   uint64_t valid_mask;
   gnc_fsw_navigation_state navigation;
   double magnetic_field_b_t[3];
   double magnetic_field_derivative_b_t_s[3];
   double sun_vector_b_unit[3];
   gnc_fsw_magnetic_field_source magnetic_field_b_source;
   gnc_fsw_sun_vector_source sun_vector_b_source;
   gnc_fsw_angular_rate_source angular_rate_b_source;
} gnc_adcs_determination_output;

typedef struct gnc_adcs_guidance_request {
   double target_q_bn_scalar_last[4];
   int target_attitude_valid;
   int replan_requested;
   gnc_fsw_relative_navigation relative_navigation;
   gnc_fsw_guidance_command direct_guidance;
   int direct_guidance_valid;
   gnc_vector_frame_guidance_input vector_frame;
   int vector_frame_valid;
} gnc_adcs_guidance_request;

typedef struct AcFswConfig {
   double star_tracker_variance_rad2;
   double attitude_loss_timeout_s;
   uint32_t initial_work_mode_id;
   uint32_t safe_work_mode_id;
   /* NULL selects handwritten example defaults for direct C callers. */
   const AcMissionPolicy *mission_policy;
   const AcManeuverPolicy *maneuver_policy;
} AcFswConfig;

typedef struct AcFswPlatformConfig {
   long spacecraft_id;
   double sample_time_s;
   size_t wheel_count;
   double wheel_axis_b[AC_FSW_MAX_WHEELS][3];
   double wheel_torque_limit_nm[AC_FSW_MAX_WHEELS];
   double wheel_momentum_limit_nms[AC_FSW_MAX_WHEELS];
   double wheel_inertia_kg_m2[AC_FSW_MAX_WHEELS];
   size_t magnetorquer_count;
   double magnetorquer_axis_b[AC_FSW_MAX_MAGNETORQUERS][3];
   double magnetorquer_distribution_b[AC_FSW_MAX_MAGNETORQUERS][3];
   double magnetorquer_max_dipole_a_m2[AC_FSW_MAX_MAGNETORQUERS];
   double maximum_dipole_b_a_m2[3];
   size_t thruster_count;
   gnc_thruster_descriptor thrusters[AC_FSW_MAX_THRUSTERS];
} AcFswPlatformConfig;

typedef struct AcFswPlatformSample {
   long spacecraft_id;
   double time_j2000_s;
   double sample_time_s;
   int gyro_valid;
   double gyro_rate_b_rad_s[3];
   int magnetic_field_valid;
   double magnetic_field_b_t[3];
   int sun_vector_valid;
   double sun_vector_b_unit[3];
   uint32_t star_valid_mask;
   size_t star_tracker_count;
   double star_q_bn_scalar_last[AC_FSW_MAX_STAR_TRACKERS][4];
   double star_variance_rad2[AC_FSW_MAX_STAR_TRACKERS];
   int magnetic_field_n_valid;
   double magnetic_field_n_t[3];
   int sun_vector_n_valid;
   double sun_vector_n_unit[3];
   int ephemeris_valid;
   double position_n_m[3];
   double velocity_n_m_s[3];
   int frame_valid;
   double c_on_row_major[9];
   int orbit_rate_valid;
   double orbit_angular_rate_on_o_rad_s[3];
   size_t wheel_count;
   double wheel_momentum_nms[AC_FSW_MAX_WHEELS];
   size_t thruster_count;
} AcFswPlatformSample;

typedef struct AcActuatorCommand {
   size_t wheel_count;
   double wheel_rotor_torque_nm[AC_FSW_MAX_WHEELS];
   size_t magnetorquer_count;
   double magnetorquer_dipole_a_m2[AC_FSW_MAX_MAGNETORQUERS];
   int magnetic_switch_command[3];
   double magnetic_actual_dipole_b_a_m2[3];
   size_t thruster_count;
   double thruster_pulse_s[AC_FSW_MAX_THRUSTERS];
   double thruster_force_n[AC_FSW_MAX_THRUSTERS];
   double thruster_level[AC_FSW_MAX_THRUSTERS];
   double ideal_body_torque_b_nm[3];
   double ideal_body_force_b_n[3];
} AcActuatorCommand;

typedef struct AcFswStatus {
   int initialized;
   AcFswExecutionState execution_state;
   AcFswFault fault;
   int last_stage;
   int core_status;
   uint32_t initial_work_mode_id;
   uint32_t safe_work_mode_id;
   uint32_t requested_work_mode_id;
   uint32_t work_mode_id;
   uint32_t previous_work_mode_id;
   /* Destination work mode of the slew leg that the active transition rule
    * declared, latched by AcWorkMode when the rule fired. AC_FSW_INVALID_MODE_ID
    * until a mission rule latches one; the mission reads it to publish the
    * destination signals and to build the reference for the next slew. */
   uint32_t slew_destination_mode_id;
   uint32_t determination_mode_id;
   uint32_t guidance_mode_id;
   uint32_t control_plan_id;
   uint32_t determination_strategy;
   uint32_t determination_attitude_mode;
   uint32_t determination_rate_mode;
   uint64_t determination_valid_mask;
   uint32_t work_mode_rule_id;
   int32_t work_mode_rule_priority;
   int work_mode_transitioned;
   int work_mode_entered;
   uint64_t cycle_index;
   uint64_t mode_entry_tick;
   uint64_t mode_elapsed_ticks;
   uint64_t condition_flags;
   uint64_t fault_flags;
   uint64_t health_flags;
   uint32_t control_inhibit_mask;
   int control_fallback_active;
   AcMomentumUnloadPhase momentum_unload_phase;
   uint32_t momentum_unload_inhibit_mask;
   int momentum_unload_requested;
   double momentum_unload_dipole_b_a_m2[3];
   gnc_magnetic_control_phase magnetic_phase;
   uint64_t magnetic_cycle_index;
   int magnetic_read_request;
   int magnetic_read_allowed;
   int magnetic_cycle_completed;
   uint32_t work_word;
   uint32_t determination_word;
   uint32_t guidance_word;
   uint32_t control_word;
   int command_rejected;
   int64_t rejected_command;
   int maneuver_command_active;
   int maneuver_reference_complete;
} AcFswStatus;

typedef struct AcFswTelemetry {
   int valid;
   long spacecraft_id;
   double time_j2000_s;
   AcFswExecutionState execution_state;
   AcFswFault fault;
   int last_stage;
   uint32_t work_mode_id;
   uint32_t previous_work_mode_id;
   uint32_t determination_mode_id;
   uint32_t guidance_mode_id;
   uint32_t control_plan_id;
   uint32_t determination_strategy;
   uint32_t determination_attitude_mode;
   uint32_t determination_rate_mode;
   uint64_t determination_valid_mask;
   uint32_t work_mode_rule_id;
   int32_t work_mode_rule_priority;
   uint64_t cycle_index;
   uint64_t mode_entry_tick;
   uint64_t mode_elapsed_ticks;
   uint64_t condition_flags;
   uint64_t fault_flags;
   uint64_t health_flags;
   uint32_t work_word;
   uint32_t determination_word;
   uint32_t guidance_word;
   uint32_t control_word;
   uint32_t control_inhibit_mask;
   int control_fallback_active;
   AcMomentumUnloadPhase momentum_unload_phase;
   uint32_t momentum_unload_inhibit_mask;
   int momentum_unload_requested;
   double momentum_unload_dipole_b_a_m2[3];
   gnc_magnetic_control_phase magnetic_phase;
   uint64_t magnetic_cycle_index;
   int magnetic_read_request;
   int magnetic_read_allowed;
   int magnetic_cycle_completed;
   int work_mode_transitioned;
   int work_mode_entered;
   /* Sensor-side snapshot. A value can be a simulator fallback, so consumers
    * must also test the corresponding validity bit. */
   uint64_t measurement_valid_mask;
   double measurement_gyro_rate_b_rad_s[3];
   double measurement_magnetic_field_b_t[3];
   double measurement_sun_vector_b_unit[3];
   size_t measurement_star_tracker_count;
   uint32_t measurement_star_valid_mask;
   double measurement_star_q_bn_scalar_last[GNC_FSW_MAX_STAR_TRACKERS][4];
   size_t measurement_wheel_count;
   double measurement_wheel_speed_rpm[AC_FSW_MAX_WHEELS];
   /* Algorithm/reference/applied snapshots for diagnostics, not raw sensor
    * measurements. */
   double estimated_rate_b_rad_s[3];
   double reference_q_bn_scalar_last[4];
   double reference_rate_b_rad_s[3];
   double sun_vector_b_unit[3];
   double magnetic_field_b_t[3];
   double magnetic_field_derivative_b_t_s[3];
   double magnetic_control_field_b_t[3];
   double magnetic_desired_dipole_b_a_m2[3];
   size_t wheel_count;
   double wheel_rotor_torque_nm[AC_FSW_MAX_WHEELS];
   size_t magnetorquer_count;
   double magnetorquer_dipole_a_m2[AC_FSW_MAX_MAGNETORQUERS];
   int magnetic_switch_command[3];
   double magnetic_actual_dipole_b_a_m2[3];
   size_t thruster_count;
   double thruster_pulse_s[AC_FSW_MAX_THRUSTERS];
   double thruster_force_n[AC_FSW_MAX_THRUSTERS];
   double thruster_level[AC_FSW_MAX_THRUSTERS];
   double ideal_body_torque_b_nm[3];
   double ideal_body_force_b_n[3];
   int maneuver_command_active;
   int maneuver_reference_complete;
   size_t task_metric_count;
   double task_metric_values[AC_FSW_MAX_TASK_METRICS];
} AcFswTelemetry;

typedef struct AcFswModeInputs {
   uint64_t predicate_flags;
   uint64_t signal_valid_flags;
   double signal_values[AC_FSW_MAX_SIGNALS];
} AcFswModeInputs;

typedef struct AcFswContext {
   AcFswConfig config;
   AcFswPlatformConfig platform;
   AcFswPlatformSample sample;
   int sample_pending;
   int sample_time_initialized;
   AcFswStatus status;
   AcFswTelemetry telemetry;
   AcFswModeInputs mode_inputs;

   const AcWorkModeDefinition *work_definition;
   const AcDeterminationModeDefinition *determination_definition;
   const AcGuidanceModeDefinition *guidance_definition;
   const AcControlPlanDefinition *control_definition;

   gnc_fsw_measurement_set measurements;
   gnc_fsw_environment_state environment;
   gnc_fsw_navigation_state navigation;
   gnc_adcs_determination_output determination;
   gnc_fsw_guidance_command guidance;
   gnc_adcs_guidance_request guidance_request;
   AcGuidanceRuntimeState guidance_runtime;
   gnc_fsw_relative_navigation relative_navigation;
   gnc_pose_control_plan selected_plan;
   gnc_pose_control_plan desired_plan;
   gnc_pose_ctrl_mode_calc_output control_output;
   AcMomentumUnloadOutput momentum_unload_output;
   gnc_magnetic_control_base_output magnetic_output;
   gnc_reaction_wheel_allocator_output wheel_allocation;
   int wheel_allocation_executed;
   gnc_thruster_allocator_output thruster_allocation;
   int thruster_allocation_executed;
   AcActuatorCommand final_command;

   gnc_pose_work_mode_proc_state work_state;
   AcDeterminationPolicyState determination_state;
   gnc_pose_ctrl_mode_calc_state control_state;
   AcMomentumUnloadState momentum_unload_state;
   gnc_attitude_guidance_state attitude_guidance_state;
   gnc_target_track_guidance_state target_track_guidance_state;
   gnc_vector_frame_guidance_state vector_frame_guidance_state;
   gnc_magnetic_control_base_state magnetic_state;

   gnc_fsw_wheel_feedback wheel_feedback[AC_FSW_MAX_WHEELS];
   size_t wheel_count;
   double wheel_speed_reference_rpm[AC_FSW_MAX_WHEELS];
   size_t wheel_speed_reference_count;

   int magnetic_derivative_previous_valid;
   double magnetic_derivative_previous_time_j2000_s;
   double magnetic_derivative_previous_field_b_t[3];
   uint64_t attitude_invalid_ticks;
   int guidance_replan_required;
   int force_safe;
   int momentum_unload_enable_command;
   int momentum_unload_force_command;
   size_t task_metric_count;
   double task_metric_values[AC_FSW_MAX_TASK_METRICS];
   /* Dwell/latch memory of the declarative transition gates, indexed by gate
    * table position; the table itself is generated. */
   AcConditionGateState condition_gate_state[AC_FSW_MAX_CONDITION_GATES];
} AcFswContext;

#ifdef __cplusplus
}
#endif

#endif /* AC_FSW_TYPES_H */
