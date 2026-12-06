#include "gnc/mode/pose_work_mode_proc.h"

#include <math.h>
#include <string.h>

static int RuleValid(const gnc_pose_work_mode_transition *rule)
{
   return rule != NULL && rule->from_mode != rule->to_mode &&
      isfinite(rule->dwell_s) && rule->dwell_s >= 0.0 &&
      rule->cause >= GNC_POSE_WORK_MODE_CAUSE_UNSPECIFIED &&
      rule->cause <= GNC_POSE_WORK_MODE_CAUSE_FAULT;
}

static int RuleMatches(const gnc_pose_work_mode_transition *rule,
                       gnc_pose_work_mode_id mode, uint64_t flags)
{
   return rule->from_mode == mode &&
      (flags & rule->required_all_flags) == rule->required_all_flags &&
      (rule->required_any_flags == 0u ||
       (flags & rule->required_any_flags) != 0u) &&
      (flags & rule->forbidden_flags) == 0u;
}

static void ClearRuleCandidates(gnc_pose_work_mode_proc_state *state)
{
   memset(state->rule_condition_start_ticks, 0,
      sizeof(state->rule_condition_start_ticks));
   memset(state->rule_transition_dwell_ticks, 0,
      sizeof(state->rule_transition_dwell_ticks));
   memset(state->rule_pending, 0, sizeof(state->rule_pending));
}

static int HigherPriority(const gnc_pose_work_mode_transition *candidate,
                          const gnc_pose_work_mode_transition *selected)
{
   return selected == NULL || candidate->priority > selected->priority;
}

static int BinaryFlag(int value)
{
   return value == 0 || value == 1;
}

static int DurationTicks(double duration_s, double control_period_s,
                         uint64_t *result)
{
   double ticks;
   double nearest;

   if (result == NULL || !isfinite(duration_s) || duration_s < 0.0 ||
       !isfinite(control_period_s) || control_period_s <= 0.0)
      return 0;
   if (duration_s == 0.0) {
      *result = 0u;
      return 1;
   }
   ticks = duration_s / control_period_s;
   nearest = floor(ticks + 0.5);
   if (fabs(ticks - nearest) <= 1.0e-12 * fmax(1.0, fabs(ticks)))
      ticks = nearest;
   ticks = ceil(ticks);
   if (!isfinite(ticks) || ticks < 1.0 ||
       ticks >= 18446744073709551616.0)
      return 0;
   *result = (uint64_t)ticks;
   return 1;
}

static double TicksToSeconds(uint64_t ticks, double control_period_s)
{
   return (double)ticks * control_period_s;
}

static int StateValidAtTick(const gnc_pose_work_mode_proc_state *state,
                            uint64_t control_tick)
{
   size_t i;

   if (!BinaryFlag(state->initialized) ||
       !BinaryFlag(state->tick_initialized) ||
       state->initialized != state->tick_initialized)
      return 0;
   if (state->initialized &&
       (state->last_tick > control_tick ||
        state->mode_entry_tick > state->last_tick ||
        state->condition_start_tick > state->last_tick))
      return 0;
   for (i = 0u; i < GNC_POSE_WORK_MODE_PROC_MAX_TRANSITIONS; ++i) {
      if (!BinaryFlag(state->rule_pending[i]) ||
          (state->rule_pending[i] &&
           state->rule_condition_start_ticks[i] > state->last_tick))
         return 0;
   }
   return 1;
}

void gnc_pose_work_mode_proc_init(gnc_pose_work_mode_proc_state *state)
{
   if (state != NULL) memset(state, 0, sizeof(*state));
}

int gnc_pose_work_mode_proc_step(
   const gnc_pose_work_mode_proc_input *input,
   const gnc_pose_work_mode_proc_params *params,
   gnc_pose_work_mode_proc_state *state,
   gnc_pose_work_mode_proc_output *output)
{
   gnc_pose_work_mode_proc_state next;
   gnc_pose_work_mode_proc_output candidate;
   const gnc_pose_work_mode_transition *matched = NULL;
   const gnc_pose_work_mode_transition *ready = NULL;
   size_t matched_index = 0u;
   uint64_t active_faults;
   size_t i;
   int initialized_this_step = 0;

   if (input == NULL || params == NULL || state == NULL || output == NULL ||
       !isfinite(params->sample_time_s) || params->sample_time_s <= 0.0 ||
       params->transition_count > GNC_POSE_WORK_MODE_PROC_MAX_TRANSITIONS ||
       (params->transition_count > 0u && params->transitions == NULL))
      return GNC_STATUS_BAD_ARGUMENT;
   for (i = 0u; i < params->transition_count; ++i) {
      uint64_t unused_ticks;
      if (!RuleValid(&params->transitions[i]) ||
          !DurationTicks(params->transitions[i].dwell_s,
                         params->sample_time_s, &unused_ticks))
         return GNC_STATUS_BAD_ARGUMENT;
   }
   if (!StateValidAtTick(state, input->control_tick))
      return GNC_STATUS_BAD_ARGUMENT;

   next = *state;
   memset(&candidate, 0, sizeof(candidate));
   if (!next.initialized) {
      next.current_mode = params->initial_mode;
      next.previous_mode = params->initial_mode;
      next.pending_rule_id = 0u;
      next.pending_mode = params->initial_mode;
      next.transition_dwell_ticks = 0u;
      next.condition_start_tick = input->control_tick;
      next.mode_entry_tick = input->control_tick;
      next.last_tick = input->control_tick;
      next.tick_initialized = 1;
      next.initialized = 1;
      initialized_this_step = 1;
      candidate.initial_entry = 1;
      candidate.initial_mode = next.current_mode;
      candidate.entered = 1;
      candidate.entered_mode = next.current_mode;
      candidate.entry_reason = GNC_POSE_WORK_MODE_ENTRY_INITIAL;
   }

   active_faults = input->fault_flags & params->fault_to_safe_mask;
   if (active_faults != 0u) {
      if (next.current_mode != params->safe_mode) {
         candidate.source_mode_elapsed_ticks =
            input->control_tick - next.mode_entry_tick;
         next.previous_mode = next.current_mode;
         candidate.transition_from_mode = next.current_mode;
         candidate.transition_to_mode = params->safe_mode;
         candidate.transition_tick = input->control_tick;
         candidate.selected_rule_priority = INT32_MAX;
         candidate.selected_cause = GNC_POSE_WORK_MODE_CAUSE_FAULT;
         candidate.selected_rule_id = 0u;
         next.current_mode = params->safe_mode;
         next.mode_entry_tick = input->control_tick;
         candidate.transitioned = 1;
         candidate.entered = 1;
         candidate.entered_mode = next.current_mode;
         candidate.entry_reason = GNC_POSE_WORK_MODE_ENTRY_TRANSITION;
         candidate.transition_reason = GNC_POSE_WORK_MODE_TRANSITION_FAULT;
      }
      next.pending_mode = next.current_mode;
      next.transition_dwell_ticks = 0u;
      next.pending_rule_id = 0u;
      next.condition_start_tick = input->control_tick;
      ClearRuleCandidates(&next);
   }
   else {
      for (i = 0u; i < params->transition_count; ++i) {
         const gnc_pose_work_mode_transition *rule = &params->transitions[i];
         if (RuleMatches(rule, next.current_mode, input->condition_flags)) {
            uint64_t required_ticks;
            (void)DurationTicks(rule->dwell_s, params->sample_time_s,
                                &required_ticks);
            if (!next.rule_pending[i]) {
               next.rule_pending[i] = 1;
               next.rule_condition_start_ticks[i] = input->control_tick;
               next.rule_transition_dwell_ticks[i] = 0u;
            }
            else {
               next.rule_transition_dwell_ticks[i] =
                  input->control_tick - next.rule_condition_start_ticks[i];
            }
            if (HigherPriority(rule, matched)) {
               matched = rule;
               matched_index = i;
            }
            if (next.rule_transition_dwell_ticks[i] >= required_ticks &&
                HigherPriority(rule, ready)) {
               ready = rule;
            }
         }
         else {
            next.rule_pending[i] = 0;
            next.rule_condition_start_ticks[i] = 0u;
            next.rule_transition_dwell_ticks[i] = 0u;
         }
      }
      if (matched == NULL) {
         next.pending_mode = next.current_mode;
         next.transition_dwell_ticks = 0u;
         next.pending_rule_id = 0u;
         next.condition_start_tick = input->control_tick;
      }
      else {
         candidate.selected_rule_id = matched->rule_id;
         candidate.selected_rule_priority = matched->priority;
         candidate.selected_cause = matched->cause;
         next.pending_mode = matched->to_mode;
         next.pending_rule_id = matched->rule_id;
         next.condition_start_tick =
            next.rule_condition_start_ticks[matched_index];
         next.transition_dwell_ticks =
            next.rule_transition_dwell_ticks[matched_index];
         if (ready != NULL) {
            candidate.selected_rule_id = ready->rule_id;
            candidate.selected_rule_priority = ready->priority;
            candidate.selected_cause = ready->cause;
            candidate.source_mode_elapsed_ticks =
               input->control_tick - next.mode_entry_tick;
            next.previous_mode = next.current_mode;
            candidate.transition_from_mode = next.current_mode;
            candidate.transition_to_mode = ready->to_mode;
            candidate.transition_tick = input->control_tick;
            next.current_mode = ready->to_mode;
            next.mode_entry_tick = input->control_tick;
            next.pending_mode = next.current_mode;
            next.pending_rule_id = 0u;
            next.transition_dwell_ticks = 0u;
            next.condition_start_tick = input->control_tick;
            ClearRuleCandidates(&next);
            candidate.transitioned = 1;
            candidate.entered = 1;
            candidate.entered_mode = next.current_mode;
            candidate.entry_reason = GNC_POSE_WORK_MODE_ENTRY_TRANSITION;
            candidate.transition_reason =
               GNC_POSE_WORK_MODE_TRANSITION_AUTONOMOUS;
         }
      }
   }

   candidate.current_mode = next.current_mode;
   candidate.previous_mode = next.previous_mode;
   candidate.pending_mode = next.pending_mode;
   candidate.transition_dwell_ticks = next.transition_dwell_ticks;
   candidate.condition_start_tick = next.condition_start_tick;
   candidate.mode_entry_tick = next.mode_entry_tick;
   candidate.mode_elapsed_ticks = input->control_tick - next.mode_entry_tick;
   candidate.transition_dwell_s = TicksToSeconds(
      candidate.transition_dwell_ticks, params->sample_time_s);
   candidate.condition_start_s = TicksToSeconds(
      candidate.condition_start_tick, params->sample_time_s);
   candidate.transition_time_s = TicksToSeconds(
      candidate.transition_tick, params->sample_time_s);
   candidate.mode_entry_time_s = TicksToSeconds(
      candidate.mode_entry_tick, params->sample_time_s);
   candidate.mode_elapsed_s = TicksToSeconds(
      candidate.mode_elapsed_ticks, params->sample_time_s);
   candidate.source_mode_elapsed_s = TicksToSeconds(
      candidate.source_mode_elapsed_ticks, params->sample_time_s);
   if (initialized_this_step && !candidate.transitioned)
      candidate.source_mode_elapsed_s = 0.0;
   candidate.active_fault_flags = active_faults;
   next.last_tick = input->control_tick;
   *state = next;
   *output = candidate;
   return GNC_STATUS_OK;
}

void AcWorkModeManagerInit(gnc_pose_work_mode_proc_state *state)
{
   gnc_pose_work_mode_proc_init(state);
}

int AcWorkModeManagerStep(
   const gnc_pose_work_mode_proc_input *input,
   const gnc_pose_work_mode_proc_params *params,
   gnc_pose_work_mode_proc_state *state,
   gnc_pose_work_mode_proc_output *output)
{
   return gnc_pose_work_mode_proc_step(input, params, state, output);
}
