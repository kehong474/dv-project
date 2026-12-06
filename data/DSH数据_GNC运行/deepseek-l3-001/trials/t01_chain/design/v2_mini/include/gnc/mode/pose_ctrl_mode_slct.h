/**
 * @file pose_ctrl_mode_slct.h
 * @brief Map work modes to protected compositional control plans.
 *
 * The selector applies sensor/actuator availability and optional forced-safe
 * fallback; it performs no control calculation or hardware command.
 */
#ifndef GNC_POSE_CTRL_MODE_SLCT_H
#define GNC_POSE_CTRL_MODE_SLCT_H

#include <stddef.h>
#include <stdint.h>

#include "gnc/fsw/gnc_fsw_types.h"
#include "gnc/gnc_types.h"
#include "gnc/mode/pose_work_mode_proc.h"

#ifdef __cplusplus
extern "C" {
#endif

#define GNC_POSE_CTRL_MODE_SLCT_STATE_SIZE 0u

typedef enum gnc_pose_magnetic_control_mode {
   GNC_POSE_MAGNETIC_CONTROL_NONE = 0,
   GNC_POSE_MAGNETIC_CONTROL_SAFE = 1,
   GNC_POSE_MAGNETIC_CONTROL_SPEED_DAMPING = 2
} gnc_pose_magnetic_control_mode;

typedef enum gnc_pose_wheel_control_mode {
   GNC_POSE_WHEEL_CONTROL_NONE = 0,
   GNC_POSE_WHEEL_CONTROL_SPEED = 1,
   GNC_POSE_WHEEL_CONTROL_ATTITUDE = 2
} gnc_pose_wheel_control_mode;

typedef enum gnc_pose_thruster_control_mode {
   GNC_POSE_THRUSTER_CONTROL_NONE = 0,
   GNC_POSE_THRUSTER_CONTROL_RATE_DAMPING = 1,
   GNC_POSE_THRUSTER_CONTROL_PHASE_PLANE = 2
} gnc_pose_thruster_control_mode;

typedef enum gnc_pose_primary_control_channel {
   GNC_POSE_PRIMARY_CONTROL_NONE = 0,
   GNC_POSE_PRIMARY_CONTROL_MAGNETIC = 1,
   GNC_POSE_PRIMARY_CONTROL_WHEEL = 2,
   GNC_POSE_PRIMARY_CONTROL_THRUSTER = 3
} gnc_pose_primary_control_channel;

enum gnc_pose_control_inhibit {
   GNC_POSE_CONTROL_INHIBIT_UNMAPPED_MODE = UINT32_C(1) << 0,
   GNC_POSE_CONTROL_INHIBIT_ATTITUDE = UINT32_C(1) << 1,
   GNC_POSE_CONTROL_INHIBIT_RATE = UINT32_C(1) << 2,
   GNC_POSE_CONTROL_INHIBIT_MAGNETIC_FIELD = UINT32_C(1) << 3,
   GNC_POSE_CONTROL_INHIBIT_WHEEL_FEEDBACK = UINT32_C(1) << 4,
   GNC_POSE_CONTROL_INHIBIT_WHEEL_COUNT = UINT32_C(1) << 5,
   GNC_POSE_CONTROL_INHIBIT_THRUSTER_COUNT = UINT32_C(1) << 6,
   GNC_POSE_CONTROL_INHIBIT_FORCED_SAFE = UINT32_C(1) << 7,
   GNC_POSE_CONTROL_INHIBIT_MAGNETIC_FIELD_DERIVATIVE = UINT32_C(1) << 8
};

typedef struct gnc_pose_control_plan {
   gnc_pose_magnetic_control_mode magnetic_mode; /**< Continuous magnetic law choice. */
   gnc_pose_wheel_control_mode wheel_mode; /**< Wheel control-law choice. */
   gnc_pose_thruster_control_mode thruster_mode; /**< Thruster control-law choice. */
   gnc_pose_primary_control_channel primary_channel; /**< Primary authority channel. */
} gnc_pose_control_plan;

typedef struct gnc_pose_ctrl_mode_map_entry {
   gnc_pose_work_mode_id work_mode; /**< Task-defined lookup key. */
   gnc_pose_control_plan desired_plan; /**< Nominal plan for that work mode. */
} gnc_pose_ctrl_mode_map_entry;

typedef struct gnc_pose_ctrl_mode_slct_params {
   const gnc_pose_ctrl_mode_map_entry *mode_map; /**< Caller-owned unique-mode map. */
   size_t mode_map_count; /**< Entries in mode_map. */
   size_t minimum_speed_wheels; /**< Wheels required for speed control. */
   size_t minimum_attitude_wheels; /**< Wheels required for attitude control. */
   size_t minimum_thrusters; /**< Thrusters required for either thruster law. */
   int enable_magnetic_safe_fallback; /**< 1 permits protected magnetic fallback. */
} gnc_pose_ctrl_mode_slct_params;

typedef struct gnc_pose_ctrl_mode_slct_input {
   gnc_pose_work_mode_id work_mode; /**< Current task work mode. */
   uint64_t valid_mask; /**< Current gnc_fsw_validity availability bits. */
   size_t wheel_count; /**< Available healthy wheel count. */
   size_t thruster_count; /**< Available healthy thruster count. */
   int force_safe; /**< 1 requests protected channel fallback. */
} gnc_pose_ctrl_mode_slct_input;

typedef struct gnc_pose_ctrl_mode_slct_output {
   gnc_pose_control_plan desired_plan; /**< Unprotected mapped plan. */
   gnc_pose_control_plan selected_plan; /**< Plan after all inhibits/fallbacks. */
   uint32_t inhibit_mask; /**< gnc_pose_control_inhibit reasons applied. */
   int fallback_active; /**< 1 iff selected_plan differs due to protection. */
} gnc_pose_ctrl_mode_slct_output;

/** Select a plan without retaining state; output commits only on success. */
int gnc_pose_ctrl_mode_slct_step(
   const gnc_pose_ctrl_mode_slct_input *input,
   const gnc_pose_ctrl_mode_slct_params *params,
   gnc_pose_ctrl_mode_slct_output *output);
int AcControlModeManagerStep(
   const gnc_pose_ctrl_mode_slct_input *input,
   const gnc_pose_ctrl_mode_slct_params *params,
   gnc_pose_ctrl_mode_slct_output *output);

#ifdef __cplusplus
}
#endif

#endif /* GNC_POSE_CTRL_MODE_SLCT_H */
