/**
 * @file pose_work_mode_proc.h
 * @brief Deterministic prioritized work-mode transition state machine.
 *
 * Mission code defines mode IDs and condition/fault bits. Every matching rule
 * accumulates integer control-tick dwell independently. Ready rules are arbitrated by
 * priority, with declaration order breaking ties.
 */
#ifndef GNC_POSE_WORK_MODE_PROC_H
#define GNC_POSE_WORK_MODE_PROC_H

#include <stddef.h>
#include <stdint.h>

#include "gnc/gnc_types.h"

#ifdef __cplusplus
extern "C" {
#endif

#define GNC_POSE_WORK_MODE_PROC_MAX_TRANSITIONS 64u
#define GNC_POSE_WORK_MODE_PROC_STATE_SIZE 202u

typedef uint32_t gnc_pose_work_mode_id;

typedef enum gnc_pose_work_mode_transition_reason {
   GNC_POSE_WORK_MODE_TRANSITION_NONE = 0,
   GNC_POSE_WORK_MODE_TRANSITION_AUTONOMOUS = 1,
   GNC_POSE_WORK_MODE_TRANSITION_FAULT = 2
} gnc_pose_work_mode_transition_reason;

typedef enum gnc_pose_work_mode_entry_reason {
   GNC_POSE_WORK_MODE_ENTRY_NONE = 0,
   GNC_POSE_WORK_MODE_ENTRY_INITIAL = 1,
   GNC_POSE_WORK_MODE_ENTRY_TRANSITION = 2
} gnc_pose_work_mode_entry_reason;

typedef enum gnc_pose_work_mode_transition_cause {
   GNC_POSE_WORK_MODE_CAUSE_UNSPECIFIED = 0,
   GNC_POSE_WORK_MODE_CAUSE_NORMAL_COMPLETE = 1,
   GNC_POSE_WORK_MODE_CAUSE_TIMEOUT = 2,
   GNC_POSE_WORK_MODE_CAUSE_HEALTH = 3,
   GNC_POSE_WORK_MODE_CAUSE_COMMAND = 4,
   GNC_POSE_WORK_MODE_CAUSE_FAULT = 5
} gnc_pose_work_mode_transition_cause;

typedef struct gnc_pose_work_mode_transition {
   gnc_pose_work_mode_id from_mode; /**< Source mode that enables this rule. */
   gnc_pose_work_mode_id to_mode; /**< Destination mode after dwell completes. */
   uint64_t required_all_flags; /**< Condition bits all required to match. */
   uint32_t rule_id; /**< Stable ID; zero remains valid for compatible tables. */
   int32_t priority; /**< Larger value wins same-cycle conflicts. */
   gnc_pose_work_mode_transition_cause cause; /**< Mission meaning for telemetry. */
   uint64_t required_any_flags; /**< At least one condition bit required; zero disables. */
   uint64_t forbidden_flags; /**< Any set condition bit inhibits the rule. */
   double dwell_s; /**< Continuous match time required before transition [s]. */
} gnc_pose_work_mode_transition;

typedef struct gnc_pose_work_mode_proc_params {
   double sample_time_s; /**< Positive fixed Manager control period [s]. */
   gnc_pose_work_mode_id initial_mode; /**< Mode selected by init/first step. */
   gnc_pose_work_mode_id safe_mode; /**< Destination for matched FDIR faults. */
   uint64_t fault_to_safe_mask; /**< Fault bits forcing safe-mode selection. */
   const gnc_pose_work_mode_transition *transitions; /**< Caller-owned rule table. */
   size_t transition_count; /**< Entries in transitions. */
} gnc_pose_work_mode_proc_params;

typedef struct gnc_pose_work_mode_proc_input {
   uint64_t control_tick; /**< Monotonic Manager tick for this invocation. */
   uint64_t condition_flags; /**< Current task-defined normal condition bits. */
   uint64_t fault_flags; /**< Current task-defined FDIR bits. */
} gnc_pose_work_mode_proc_input;

typedef struct gnc_pose_work_mode_proc_state {
   gnc_pose_work_mode_id current_mode; /**< Mode active after last successful step. */
   gnc_pose_work_mode_id previous_mode; /**< Source of most recent transition. */
   gnc_pose_work_mode_id pending_mode; /**< Destination whose dwell is accumulating. */
   uint32_t pending_rule_id; /**< Rule currently owning dwell accumulation. */
   uint64_t condition_start_tick; /**< Tick that started the pending match. */
   uint64_t last_tick; /**< Last accepted Manager control tick. */
   uint64_t transition_dwell_ticks; /**< Pending-rule elapsed ticks. */
   uint64_t mode_entry_tick; /**< Tick that entered current_mode. */
   uint64_t rule_condition_start_ticks[GNC_POSE_WORK_MODE_PROC_MAX_TRANSITIONS]; /**< Per-rule match start ticks. */
   uint64_t rule_transition_dwell_ticks[GNC_POSE_WORK_MODE_PROC_MAX_TRANSITIONS]; /**< Per-rule elapsed ticks. */
   int rule_pending[GNC_POSE_WORK_MODE_PROC_MAX_TRANSITIONS]; /**< Per-rule active match flags. */
   int tick_initialized; /**< 1 after accepting the first Manager tick. */
   int initialized; /**< 1 after the first successful step installs initial_mode. */
} gnc_pose_work_mode_proc_state;

typedef struct gnc_pose_work_mode_proc_output {
   gnc_pose_work_mode_id current_mode; /**< Mode selected for this cycle. */
   gnc_pose_work_mode_id transition_from_mode; /**< Event source mode. */
   gnc_pose_work_mode_id transition_to_mode; /**< Event destination mode. */
   gnc_pose_work_mode_id previous_mode; /**< Source of most recent transition. */
   gnc_pose_work_mode_id pending_mode; /**< Current pending destination. */
   uint64_t transition_dwell_ticks; /**< Pending-rule accumulated dwell [ticks]. */
   uint64_t condition_start_tick; /**< Tick that started the pending match. */
   uint64_t transition_tick; /**< Tick of the transition event. */
   uint64_t mode_entry_tick; /**< Tick that entered the current mode. */
   uint64_t mode_elapsed_ticks; /**< Current-mode residence [ticks]. */
   uint64_t source_mode_elapsed_ticks; /**< Source residence at entry [ticks]. */
   double transition_dwell_s; /**< Pending-rule accumulated dwell [s]. */
   double condition_start_s; /**< Manager-relative pending-match start [s]. */
   double transition_time_s; /**< Manager-relative transition event time [s]. */
   double mode_entry_time_s; /**< Manager-relative current-mode entry time [s]. */
   double mode_elapsed_s; /**< Current-mode elapsed time after this step [s]. */
   double source_mode_elapsed_s; /**< Source-mode elapsed time at entry event [s]. */
   uint64_t active_fault_flags; /**< Input fault flags echoed for telemetry. */
   gnc_pose_work_mode_transition_reason transition_reason; /**< Normal/fault/none. */
   uint32_t selected_rule_id; /**< Winning or pending normal rule ID. */
   int32_t selected_rule_priority; /**< Winning or pending priority. */
   gnc_pose_work_mode_transition_cause selected_cause; /**< Winning/pending cause. */
   int transitioned; /**< One-call pulse when current_mode changed. */
   int entered; /**< One-call pulse on initial or transitioned mode entry. */
   gnc_pose_work_mode_id entered_mode; /**< Mode entered by this event. */
   gnc_pose_work_mode_entry_reason entry_reason; /**< Initial/transition/none. */
   int initial_entry; /**< Initial install pulse, retained through same-call transition. */
   gnc_pose_work_mode_id initial_mode; /**< Initial mode installed by this call. */
} gnc_pose_work_mode_proc_output;

/** Reset caller-owned mode state. A NULL state is ignored. */
void gnc_pose_work_mode_proc_init(gnc_pose_work_mode_proc_state *state);
void AcWorkModeManagerInit(gnc_pose_work_mode_proc_state *state);

/* Matching rules accumulate dwell independently. Once one or more rules are
 * ready, highest priority wins and table order is the deterministic tie-breaker.
 * Pending fields expose the highest-priority currently matching rule. */
int gnc_pose_work_mode_proc_step(
   const gnc_pose_work_mode_proc_input *input,
   const gnc_pose_work_mode_proc_params *params,
   gnc_pose_work_mode_proc_state *state,
   gnc_pose_work_mode_proc_output *output);
int AcWorkModeManagerStep(
   const gnc_pose_work_mode_proc_input *input,
   const gnc_pose_work_mode_proc_params *params,
   gnc_pose_work_mode_proc_state *state,
   gnc_pose_work_mode_proc_output *output);

#ifdef __cplusplus
}
#endif

#endif /* GNC_POSE_WORK_MODE_PROC_H */
