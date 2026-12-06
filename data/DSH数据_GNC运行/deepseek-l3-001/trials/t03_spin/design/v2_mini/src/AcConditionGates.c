#include "AcFswStages.h"

#include "AcConditionGates.h"
#include "AcModeTables.h"

#include <math.h>

/* Declarative transition gates.
 *
 * The generated table owns every mission decision: which signal a clause
 * reads, which comparator and threshold apply, which validity tokens must
 * hold, how long the predicate must dwell, whether it latches, and how gates
 * compose. This file only interprets that data, so a new mission needs new
 * configuration rather than new code.
 *
 * Missing or invalid data is never treated as satisfied: an unset signal
 * validity flag, a non-finite value, an out-of-range signal index or an
 * unreadable sample time all make the clause false. That keeps a degraded
 * sensor from silently passing a threshold check.
 *
 * A command gate is armed by its caller (ground interface or mission mode
 * action) through the gate's own predicate bit. A latching command gate takes
 * ownership of that arming: the latch becomes the memory of the request and
 * the evaluator clears the pulse, so the command stays pending until the work
 * mode changes even if the caller never clears the bit, and a still-armed bit
 * can not re-open a transition that was already taken. A non-latching command
 * gate stays level-sensitive, so its caller owns the pulse lifetime. */

static double GateSampleTime(const AcFswContext *context)
{
   if (isfinite(context->measurements.sample_time_s) &&
       context->measurements.sample_time_s > 0.0)
      return context->measurements.sample_time_s;
   if (isfinite(context->platform.sample_time_s) &&
       context->platform.sample_time_s > 0.0)
      return context->platform.sample_time_s;
   return 0.0;
}

static int ClauseHolds(const AcFswContext *context,
                       const AcConditionClause *clause)
{
   uint64_t mask;
   double value;

   if (clause->signal >= AC_FSW_MAX_SIGNALS) return 0;
   mask = UINT64_C(1) << clause->signal;
   if ((context->mode_inputs.signal_valid_flags & mask) == 0u) return 0;
   value = context->mode_inputs.signal_values[clause->signal];
   if (!isfinite(value)) return 0;
   switch (clause->comparator) {
   case AC_CONDITION_COMPARATOR_LT: return value < clause->threshold;
   case AC_CONDITION_COMPARATOR_LE: return value <= clause->threshold;
   case AC_CONDITION_COMPARATOR_GT: return value > clause->threshold;
   case AC_CONDITION_COMPARATOR_GE: return value >= clause->threshold;
   case AC_CONDITION_COMPARATOR_EQ: return value == clause->threshold;
   case AC_CONDITION_COMPARATOR_NE: return value != clause->threshold;
   default: return 0;
   }
}

static int ClauseGroupHolds(const AcFswContext *context,
                            const AcConditionClause *clauses,
                            unsigned int count)
{
   unsigned int index;

   for (index = 0u; index < count; ++index) {
      if (!ClauseHolds(context, &clauses[index])) return 0;
   }
   return 1;
}

static int ClauseGroupAnyHolds(const AcFswContext *context,
                               const AcConditionClause *clauses,
                               unsigned int count)
{
   unsigned int index;

   for (index = 0u; index < count; ++index) {
      if (ClauseHolds(context, &clauses[index])) return 1;
   }
   return 0;
}

static int SignalBitSet(const AcFswContext *context, unsigned int signal)
{
   if (signal >= AC_FSW_MAX_SIGNALS) return 0;
   return (context->mode_inputs.signal_valid_flags & (UINT64_C(1) << signal))
             != 0u &&
          context->mode_inputs.signal_values[signal] > 0.5;
}

static int ValidityHolds(const AcFswContext *context,
                         const AcConditionGate *gate)
{
   unsigned int index;

   for (index = 0u; index < gate->validity_count; ++index) {
      if (!SignalBitSet(context, gate->validity[index])) return 0;
   }
   return 1;
}

static int ReferencedGatesHold(const AcFswContext *context,
                               const AcConditionGate *gate)
{
   unsigned int index;

   for (index = 0u; index < gate->requires_all_count; ++index) {
      const uint16_t bit = gate->requires_all[index];
      if (bit > 63u || (context->status.condition_flags &
                        (UINT64_C(1) << bit)) == 0u)
         return 0;
   }
   if (gate->requires_any_count > 0u) {
      int any = 0;
      for (index = 0u; index < gate->requires_any_count; ++index) {
         const uint16_t bit = gate->requires_any[index];
         if (bit <= 63u &&
             (context->status.condition_flags & (UINT64_C(1) << bit)) != 0u)
            any = 1;
      }
      if (!any) return 0;
   }
   return 1;
}

static int TimeoutHolds(const AcFswContext *context,
                        const AcConditionGate *gate)
{
   double elapsed_s;

   if ((int32_t)context->status.work_mode_id != gate->mode_id) return 0;
   elapsed_s = (double)context->status.mode_elapsed_ticks * GateSampleTime(context);
   return isfinite(elapsed_s) && elapsed_s >= gate->seconds;
}

static int CommandHolds(const AcFswContext *context,
                        const AcConditionGate *gate)
{
   /* Commands are caller-owned pulses: the ground interface sets the gate's
    * own condition bit as a predicate, and the caller clears it once the
    * transition is observed. */
   if (gate->bit > 63u) return 0;
   return (context->mode_inputs.predicate_flags &
           (UINT64_C(1) << gate->bit)) != 0u;
}

static int FlagHolds(const AcFswContext *context,
                     const AcConditionGate *gate)
{
   int active = 0;

   switch ((AcConditionFlag)gate->flag) {
   case AC_CONDITION_FLAG_MANEUVER_REFERENCE_COMPLETE:
      active = context->status.maneuver_reference_complete != 0;
      if (active && gate->match_destination > 0)
         active = (int32_t)context->status.requested_work_mode_id ==
                  gate->match_destination;
      break;
   case AC_CONDITION_FLAG_MOMENTUM_UNLOAD_REQUESTED:
      active = context->status.momentum_unload_requested != 0;
      break;
   default:
      active = 0;
      break;
   }
   return active;
}

static int RecoveryHolds(const AcFswContext *context,
                         const AcConditionGate *gate)
{
   if (gate->required_ready != 0u &&
       (context->status.condition_flags &
        (UINT64_C(1) << AC_MISSION_CONDITION_RECOVERY_READY)) == 0u)
      return 0;
   if (gate->forbidden_fault_mask != 0u &&
       (context->status.fault_flags & gate->forbidden_fault_mask) != 0u)
      return 0;
   return 1;
}

static int GatePredicateHolds(const AcFswContext *context,
                              const AcConditionGate *gate)
{
   if (!ReferencedGatesHold(context, gate)) return 0;
   switch ((AcConditionPrimitive)gate->primitive) {
   case AC_CONDITION_PRIMITIVE_THRESHOLD:
      if (!ValidityHolds(context, gate)) return 0;
      if (!ClauseGroupHolds(context, gate->all_of, gate->all_of_count))
         return 0;
      if (gate->any_of_count > 0u &&
          !ClauseGroupAnyHolds(context, gate->any_of, gate->any_of_count))
         return 0;
      if (gate->none_of_count > 0u &&
          ClauseGroupAnyHolds(context, gate->none_of, gate->none_of_count))
         return 0;
      return 1;
   case AC_CONDITION_PRIMITIVE_TIMEOUT:
      return TimeoutHolds(context, gate);
   case AC_CONDITION_PRIMITIVE_COMMAND:
      return CommandHolds(context, gate);
   case AC_CONDITION_PRIMITIVE_FLAG:
      return FlagHolds(context, gate);
   case AC_CONDITION_PRIMITIVE_RECOVERY:
      return RecoveryHolds(context, gate);
   default:
      return 0;
   }
}

int AcConditionGatesEvaluate(struct AcFswContext *context)
{
   const AcConditionGate *table;
   size_t count = 0u;
   size_t index;
   double sample_time_s;

   if (context == NULL) return -1;
   table = AcConditionGateTable(&count);
   if (count == 0u) return 0;
   if (table == NULL) return -1;
   if (count > AC_CONDITION_GATE_STATE_LIMIT) return -1;
   sample_time_s = GateSampleTime(context);
   for (index = 0u; index < count; ++index) {
      const AcConditionGate *gate = &table[index];
      AcConditionGateState *state = &context->condition_gate_state[index];
      const uint64_t mask = UINT64_C(1) << gate->bit;
      int holds;
      int dwell_ready;

      if (gate->bit > 63u) return -1;
      if (gate->primitive == AC_CONDITION_PRIMITIVE_EXTENSION) continue;
      /* A latched gate holds until the work mode changes, i.e. until the
       * transition it authorized has been taken. */
      if (state->latched != 0u &&
          (int32_t)context->status.work_mode_id != state->armed_mode) {
         state->latched = 0u;
         state->armed_mode = 0;
         state->held_s = 0.0;
      }
      holds = GatePredicateHolds(context, gate);
      if (holds && sample_time_s > 0.0) state->held_s += sample_time_s;
      else if (!holds && gate->reset_on_violation != 0u &&
               state->latched == 0u)
         state->held_s = 0.0;
      dwell_ready = gate->dwell_s <= 0.0 || state->held_s >= gate->dwell_s;
      if (holds && dwell_ready) {
         state->active = 1u;
         if (gate->latch != 0u) {
            state->latched = 1u;
            state->armed_mode = (int32_t)context->status.work_mode_id;
            /* The latch is now the memory of a caller-owned command pulse:
             * consume the bit so a stale arming can not retrigger the gate
             * after the transition it authorized clears the latch. */
            if (gate->primitive == AC_CONDITION_PRIMITIVE_COMMAND)
               context->mode_inputs.predicate_flags &= ~mask;
         }
      }
      else if (state->latched == 0u)
         state->active = 0u;
      if (state->active != 0u) context->status.condition_flags |= mask;
      else context->status.condition_flags &= ~mask;
   }
   return 0;
}
