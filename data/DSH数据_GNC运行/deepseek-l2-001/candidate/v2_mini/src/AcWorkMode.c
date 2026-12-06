#include "AcFswStages.h"

#include "AcFswMath.h"
#include "AcModeTables.h"

#include <math.h>
#include <string.h>

/* This dispatcher is intentionally ordinary task-editable C. Add task actions
 * here and in the post-determination guidance action dispatcher as needed. */
static void DispatchActions(AcFswContext *context, uint32_t actions)
{
   if ((actions & AC_ENTRY_ACTION_RESET_CONTROL_STATE) != 0u) {
      AcControlLawManagerInit(&context->control_state);
      AcMomentumUnloadManagerReset(&context->momentum_unload_state);
   }
   if ((actions & AC_ENTRY_ACTION_REQUEST_MOMENTUM_UNLOAD) != 0u) {
      context->momentum_unload_enable_command = 1;
      context->momentum_unload_force_command = 1;
   }
   if ((actions & AC_ENTRY_ACTION_START_MANEUVER) != 0u)
      context->guidance_runtime.maneuver_target_valid = 0;
   context->guidance_runtime.pending_entry_actions |= actions &
      (AC_ENTRY_ACTION_CAPTURE_SUN_REFERENCE |
       AC_ENTRY_ACTION_START_MANEUVER | AC_ENTRY_ACTION_HOLD_MANEUVER_TARGET);
}

static void ResetModesForEntry(AcFswContext *context,
                               const AcWorkModeDefinition *definition)
{
   /* Do not clear pending actions here: exit requests have already been
    * queued and must survive the new mode's provider-state initialization. */
   gnc_attitude_guidance_init(&context->attitude_guidance_state);
   gnc_target_track_guidance_init(&context->target_track_guidance_state);
   gnc_vector_frame_guidance_init(&context->vector_frame_guidance_state);
   context->guidance_replan_required = 1;
   context->guidance_runtime.held_attitude_valid = 0;
   context->guidance_runtime.captured_vector_frame_valid = 0;
   context->guidance_request.direct_guidance_valid = 0;
   context->status.maneuver_reference_complete = 0;
   context->status.maneuver_command_active = 0;
   DispatchActions(context, definition->entry_actions);
   if (definition->reset_control_state_on_entry)
      DispatchActions(context, AC_ENTRY_ACTION_RESET_CONTROL_STATE);
}

static int ProtectionPending(const AcFswContext *context,
                              const AcWorkModeDefinition *definition)
{
   size_t i;
   uint64_t flags = context->status.condition_flags;
   if (context->force_safe ||
       (flags & (UINT64_C(1) << AC_MISSION_CONDITION_HARDWARE_FAULT)) != 0u)
      return 1;
   for (i = 0; i < definition->transition_count; ++i) {
      const gnc_pose_work_mode_transition *rule = &definition->transitions[i];
      if (rule->to_mode == context->config.safe_work_mode_id &&
          (flags & rule->required_all_flags) == rule->required_all_flags &&
          (rule->required_any_flags == 0u ||
           (flags & rule->required_any_flags) != 0u) &&
          (flags & rule->forbidden_flags) == 0u)
         return 1;
   }
   return 0;
}

static int AcWorkModeTaskExtension(AcFswContext *context)
{
   (void)context;
   /* BEGIN AIGNC CORELIB TASK EXTENSION: task mode transitions and actions
    *
    * Corelib does not own mission sequencing, mode transition guards, or
    * multi-step task actions. Add task-specific transition requests, action
    * dispatch, or state cleanup here. context->status.work_mode_transitioned
    * and work_mode_entered describe the result of the built-in transition.
    * Return nonzero to abort this stage.
    */
   /* END AIGNC CORELIB TASK EXTENSION: task mode transitions and actions */
   return 0;
}

int AcFswWorkModeActivate(AcFswContext *context)
{
   const AcWorkModeDefinition *work;
   size_t i;
   size_t count;

   if (context == NULL) return -1;
   work = AcModeTableFindWorkMode(context->status.work_mode_id);
   if (work == NULL) return -1;
   if (work->determination == NULL || work->guidance == NULL ||
       work->control == NULL)
      return -1;
   if (work->determination->mode_id != work->determination_mode_id ||
       work->guidance->mode_id != work->guidance_mode_id ||
       work->control->mode_id != work->control_plan_id)
      return -1;

   context->work_definition = work;
   context->determination_definition = work->determination;
   context->guidance_definition = work->guidance;
   context->control_definition = work->control;
   context->status.work_word = work->work_word;
   context->status.determination_mode_id = work->determination_mode_id;
   context->status.guidance_mode_id = work->guidance_mode_id;
   context->status.control_plan_id = work->control_plan_id;
   context->status.determination_word = work->determination_word;
   context->status.guidance_word = work->guidance_word;
   context->status.control_word = work->control_word;

   count = work->wheel_speed_reference_count;
   if (count > AC_FSW_MAX_WHEELS) return -1;
   if (count > context->wheel_count) count = context->wheel_count;
   context->wheel_speed_reference_count = count;
   memset(context->wheel_speed_reference_rpm, 0,
          sizeof(context->wheel_speed_reference_rpm));
   if (count > 0u) {
      if (work->wheel_speed_reference_rpm == NULL) return -1;
      for (i = 0u; i < count; ++i)
         context->wheel_speed_reference_rpm[i] =
            work->wheel_speed_reference_rpm[i];
   }
   return 0;
}

/* Transition actions.
 *
 * A transition rule may declare side effects next to the predicate that fires
 * it. The mission declares them in the work mode table, the generator compiles
 * them, and this dispatcher executes them, so no hand-written runtime code
 * knows which rule latches which destination. */
static void ApplyTransitionActions(AcFswContext *context, uint32_t rule_id)
{
   const AcWorkModeTransitionAction *action =
      AcModeTableTransitionAction(rule_id);

   if (action == NULL) return;
   switch (action->kind) {
   case AC_WORK_MODE_ACTION_LATCH_SLEW_DESTINATION:
      context->status.slew_destination_mode_id = action->destination_mode_id;
      /* The published reference belonged to the previous destination. The
       * mission republishes the reference for the latched destination on the
       * next cycle, and the maneuver entry action stays pending until that
       * reference exists. */
      context->guidance_request.target_attitude_valid = 0;
      break;
   default:
      break;
   }
}

int AcWorkMode(AcFswContext *context)
{
   gnc_pose_work_mode_proc_input input;
   gnc_pose_work_mode_proc_params params;
   gnc_pose_work_mode_proc_output output;
   gnc_pose_work_mode_transition forced;
   const gnc_pose_work_mode_transition *transition_table;
   const AcWorkModeDefinition *current_definition;
   size_t transition_count;
   uint32_t current;
   int rc;
   int protection_pending;

   if (context == NULL) return -1;
   current = context->status.work_mode_id;
   if (current == AC_FSW_INVALID_MODE_ID) {
      current = context->config.initial_work_mode_id;
      context->status.work_mode_id = current;
   }
   current_definition = AcModeTableFindWorkMode(current);
   if (current_definition == NULL) return -1;
   if (AcFswWorkModeActivate(context) != 0) return -1;

   transition_table = current_definition->transitions;
   transition_count = current_definition->transition_count;
   if ((transition_count > 0u && transition_table == NULL) ||
       transition_count > GNC_POSE_WORK_MODE_PROC_MAX_TRANSITIONS)
      return -1;

   memset(&params, 0, sizeof(params));
   params.sample_time_s = context->measurements.sample_time_s;
   params.initial_mode = current;
   params.safe_mode = context->config.safe_work_mode_id;
   params.fault_to_safe_mask = 0u;
   params.transitions = transition_table;
   params.transition_count = transition_count;
   protection_pending = ProtectionPending(context, current_definition);

   if (context->status.requested_work_mode_id != AC_FSW_INVALID_MODE_ID &&
       context->status.requested_work_mode_id != current &&
       AcModeTableFindWorkMode(context->status.requested_work_mode_id) != NULL) {
      if (protection_pending && context->status.requested_work_mode_id !=
          context->config.safe_work_mode_id) {
         context->status.command_rejected = 1;
         context->status.rejected_command =
            (int64_t)context->status.requested_work_mode_id;
         context->status.requested_work_mode_id = AC_FSW_INVALID_MODE_ID;
      }
      else {
         memset(&forced, 0, sizeof(forced));
         forced.from_mode = current;
         forced.to_mode = context->status.requested_work_mode_id;
         forced.required_all_flags = UINT64_C(0);
         forced.rule_id = UINT32_C(0);
         forced.priority = INT32_MAX;
         forced.cause = GNC_POSE_WORK_MODE_CAUSE_COMMAND;
         forced.dwell_s = 0.0;
         params.transitions = &forced;
         params.transition_count = 1u;
      }
   }

   memset(&input, 0, sizeof(input));
   input.control_tick = context->status.cycle_index;
   input.condition_flags = context->status.condition_flags;
   input.fault_flags = context->status.fault_flags;
   /* Explicit safe latch is independent of measurement validity. Keep safe
    * mode latched during a hardware fault even if recovery also matches. */
   if (context->force_safe ||
       (current == context->config.safe_work_mode_id && protection_pending)) {
      params.fault_to_safe_mask = UINT64_C(1) << 63;
      input.fault_flags |= UINT64_C(1) << 63;
   }
   memset(&output, 0, sizeof(output));
   rc = AcWorkModeManagerStep(&input, &params,
                             &context->work_state, &output);
   if (rc != 0) return -1;
   context->status.previous_work_mode_id = current;
   context->status.work_mode_id = output.current_mode;
   context->status.work_mode_transitioned = output.transitioned;
   context->status.work_mode_entered = output.entered;
   context->status.work_mode_rule_id = output.selected_rule_id;
   context->status.work_mode_rule_priority =
      output.selected_rule_priority;
   context->status.mode_entry_tick = output.mode_entry_tick;
   context->status.mode_elapsed_ticks = output.mode_elapsed_ticks;
   if (output.transitioned)
      ApplyTransitionActions(context, output.selected_rule_id);
   if (context->status.requested_work_mode_id ==
       context->status.work_mode_id)
      context->status.requested_work_mode_id = AC_FSW_INVALID_MODE_ID;

   if (output.entered) {
      /* Discard unfinished requests from the old residence, then dispatch
       * its exit actions. Reference actions from exit and entry execute in
       * AcGuidance after the new mode's first valid determination. Immediate
       * control/unload actions execute here, exit before entry. */
      context->guidance_runtime.pending_entry_actions = 0u;
      if (output.transitioned)
         DispatchActions(context, current_definition->exit_actions);
   }
   if (AcFswWorkModeActivate(context) != 0) return -1;
   if (output.entered)
      ResetModesForEntry(context, context->work_definition);
   return AcWorkModeTaskExtension(context) == 0 ? 0 : -1;
}
