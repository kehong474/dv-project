#include "gnc/control/magnetic/magnetic_control_base.h"

#include <math.h>
#include <stddef.h>
#include <string.h>

static int BinaryFlag(int value)
{
   return value == 0 || value == 1;
}

static int Finite3(const double value[3])
{
   return isfinite(value[0]) && isfinite(value[1]) && isfinite(value[2]);
}

static int ParamsValid(const gnc_magnetic_control_base_params *params)
{
   size_t i;
   if (params == NULL || !isfinite(params->control_period_s) ||
       params->control_period_s <= 0.0 ||
       !Finite3(params->maximum_dipole_b_a_m2)) return 0;
   for (i = 0u; i < 3u; ++i)
      if (!(params->maximum_dipole_b_a_m2[i] > 0.0)) return 0;
   return 1;
}

static double Clamp(double value, double lower, double upper)
{
   if (value < lower) return lower;
   if (value > upper) return upper;
   return value;
}

static uint64_t DurationTicks(double duration_s, double control_period_s)
{
   const double ticks = ceil(duration_s/control_period_s);
   if (!isfinite(ticks) || ticks < 1.0 || ticks >= 18446744073709551616.0)
      return UINT64_MAX;
   return (uint64_t)ticks;
}

static uint64_t ElapsedTicks(uint64_t start_tick, uint64_t control_tick)
{
   return control_tick >= start_tick ? control_tick - start_tick : 0u;
}

static double TicksToSeconds(uint64_t ticks, double control_period_s)
{
   return (double)ticks*control_period_s;
}

void gnc_magnetic_control_base_init(gnc_magnetic_control_base_state *state)
{
   if (state == NULL) return;
   memset(state, 0, sizeof(*state));
   state->phase = GNC_MAGNETIC_CONTROL_IDLE;
   state->initialized = 1;
}

int gnc_magnetic_control_base_magnetometer_allowed(
   const gnc_magnetic_control_base_state *state,
   const gnc_magnetic_control_base_params *params,
   uint64_t control_tick)
{
   uint64_t elapsed_ticks;
   if (state == NULL || state->initialized != 1 || !ParamsValid(params) ||
       (state->tick_initialized && control_tick < state->last_step_tick))
      return 0;
   if (state->phase == GNC_MAGNETIC_CONTROL_IDLE ||
       state->phase == GNC_MAGNETIC_CONTROL_WAIT_FIELD)
      return 1;
   if (state->phase == GNC_MAGNETIC_CONTROL_CONTROL ||
       state->phase == GNC_MAGNETIC_CONTROL_DEMAGNETIZE) {
      elapsed_ticks = ElapsedTicks(state->cycle_start_tick, control_tick);
      return elapsed_ticks >= DurationTicks(
         GNC_MAGNETIC_CONTROL_CYCLE_PERIOD_S, params->control_period_s);
   }
   if (state->phase == GNC_MAGNETIC_CONTROL_FAULT_SETTLE)
      return ElapsedTicks(state->settle_start_tick, control_tick) >=
         DurationTicks(GNC_MAGNETIC_CONTROL_DEMAGNETIZE_PERIOD_S,
                       params->control_period_s);
   return 0;
}

static void EnterWaitField(gnc_magnetic_control_base_state *state)
{
   state->phase = GNC_MAGNETIC_CONTROL_WAIT_FIELD;
   state->held_magnetic_field_valid = 0;
   memset(state->axis_on, 0, sizeof(state->axis_on));
}

static void StartCycle(const gnc_magnetic_control_base_input *input,
                       const gnc_magnetic_control_base_params *params,
                       gnc_magnetic_control_base_state *state)
{
   size_t i;
   state->phase = GNC_MAGNETIC_CONTROL_CONTROL;
   state->cycle_start_tick = input->control_tick;
   ++state->cycle_index;
   state->held_magnetic_field_valid = 1;
   memcpy(state->held_magnetic_field_b_t, input->fresh_magnetic_field_b_t,
          sizeof(state->held_magnetic_field_b_t));
   memcpy(state->latched_desired_dipole_b_a_m2,
          input->desired_dipole_b_a_m2,
          sizeof(state->latched_desired_dipole_b_a_m2));
   memset(state->actual_on_time_s, 0, sizeof(state->actual_on_time_s));
   for (i = 0u; i < 3u; ++i) {
      const double desired = input->desired_dipole_b_a_m2[i];
      state->polarity[i] = desired > 0.0 ? 1 : (desired < 0.0 ? -1 : 0);
      state->planned_on_time_s[i] = GNC_MAGNETIC_CONTROL_ACTIVE_PERIOD_S *
         Clamp(fabs(desired) / params->maximum_dipole_b_a_m2[i], 0.0, 1.0);
      state->axis_on[i] =
         state->planned_on_time_s[i] > 1.0e-12 && state->polarity[i] != 0;
   }
}

static void BuildOutput(const gnc_magnetic_control_base_params *params,
                        const gnc_magnetic_control_base_state *state,
                        uint64_t control_tick,
                        int sample_accepted,
                        int read_requested,
                        int cycle_completed,
                        gnc_magnetic_control_base_output *output)
{
   uint64_t elapsed_ticks = 0u;
   double elapsed_s = 0.0;
   size_t i;
   memset(output, 0, sizeof(*output));
   output->phase = state->phase;
   output->cycle_index = state->cycle_index;
   output->magnetometer_sample_accepted = sample_accepted;
   output->raw_magnetometer_read_allowed =
      gnc_magnetic_control_base_magnetometer_allowed(
         state, params, control_tick);
   output->raw_magnetometer_valid = output->raw_magnetometer_read_allowed;
   output->held_magnetic_field_valid = state->held_magnetic_field_valid;
   output->magnetometer_read_request = read_requested;
   output->cycle_completed = cycle_completed;
   memcpy(output->held_magnetic_field_b_t,
          state->held_magnetic_field_b_t,
          sizeof(output->held_magnetic_field_b_t));
   memcpy(output->desired_dipole_b_a_m2,
          state->latched_desired_dipole_b_a_m2,
          sizeof(output->desired_dipole_b_a_m2));
   memcpy(output->actual_on_time_s, state->actual_on_time_s,
          sizeof(output->actual_on_time_s));
   memcpy(output->planned_on_time_s, state->planned_on_time_s,
          sizeof(output->planned_on_time_s));
   memcpy(output->polarity, state->polarity, sizeof(output->polarity));
   if (state->phase == GNC_MAGNETIC_CONTROL_CONTROL ||
       state->phase == GNC_MAGNETIC_CONTROL_DEMAGNETIZE) {
      elapsed_ticks = ElapsedTicks(state->cycle_start_tick, control_tick);
      elapsed_s = TicksToSeconds(elapsed_ticks, params->control_period_s);
      output->phase_time_s = state->phase == GNC_MAGNETIC_CONTROL_CONTROL ?
         elapsed_s : TicksToSeconds(
            elapsed_ticks - DurationTicks(GNC_MAGNETIC_CONTROL_ACTIVE_PERIOD_S,
                                          params->control_period_s),
            params->control_period_s);
      for (i = 0u; i < 3u; ++i) {
         output->switch_command[i] = state->axis_on[i] ?
            state->polarity[i] : 0;
         output->actual_dipole_b_a_m2[i] =
            output->switch_command[i] * params->maximum_dipole_b_a_m2[i];
         if (output->switch_command[i] != 0) output->coil_energized = 1;
      }
   }
   else if (state->phase == GNC_MAGNETIC_CONTROL_FAULT_SETTLE) {
      output->phase_time_s = TicksToSeconds(
         ElapsedTicks(state->settle_start_tick, control_tick),
         params->control_period_s);
   }
}

int gnc_magnetic_control_base_step(
   const gnc_magnetic_control_base_input *input,
   const gnc_magnetic_control_base_params *params,
   gnc_magnetic_control_base_state *state,
   gnc_magnetic_control_base_output *output)
{
   gnc_magnetic_control_base_state next;
   uint64_t elapsed_ticks;
   double elapsed_s;
   int sample_accepted = 0;
   int read_requested = 0;
   int cycle_completed = 0;
   size_t i;

   if (input == NULL || !ParamsValid(params) || state == NULL || output == NULL ||
       state->initialized != 1 ||
       !BinaryFlag(input->enabled) || !BinaryFlag(input->faulted) ||
       !BinaryFlag(input->fresh_magnetic_field_valid) ||
       !Finite3(input->desired_dipole_b_a_m2) ||
       (input->fresh_magnetic_field_valid &&
        !Finite3(input->fresh_magnetic_field_b_t)) ||
       (state->tick_initialized && input->control_tick < state->last_step_tick))
      return GNC_STATUS_BAD_ARGUMENT;

   next = *state;
   next.last_step_tick = input->control_tick;
   next.tick_initialized = 1;

   if (input->faulted || !input->enabled) {
      if (next.phase == GNC_MAGNETIC_CONTROL_CONTROL ||
          next.phase == GNC_MAGNETIC_CONTROL_DEMAGNETIZE) {
         elapsed_ticks = ElapsedTicks(next.cycle_start_tick,
                                      input->control_tick);
         elapsed_s = TicksToSeconds(elapsed_ticks, params->control_period_s);
         for (i = 0u; i < 3u; ++i) {
            if (!next.axis_on[i]) continue;
            next.actual_on_time_s[i] = elapsed_s;
            next.axis_on[i] = 0;
         }
         next.phase = GNC_MAGNETIC_CONTROL_FAULT_SETTLE;
         next.settle_start_tick = input->control_tick;
      }
      else if (next.phase == GNC_MAGNETIC_CONTROL_FAULT_SETTLE &&
               ElapsedTicks(next.settle_start_tick, input->control_tick) >=
                  DurationTicks(GNC_MAGNETIC_CONTROL_DEMAGNETIZE_PERIOD_S,
                                params->control_period_s)) {
         EnterWaitField(&next);
         read_requested = 1;
      }
      BuildOutput(params, &next, input->control_tick, 0, read_requested, 0,
                  output);
      *state = next;
      return GNC_STATUS_OK;
   }

   if (next.phase == GNC_MAGNETIC_CONTROL_IDLE) {
      EnterWaitField(&next);
      read_requested = 1;
   }
   if (next.phase == GNC_MAGNETIC_CONTROL_FAULT_SETTLE &&
       ElapsedTicks(next.settle_start_tick, input->control_tick) >=
          DurationTicks(GNC_MAGNETIC_CONTROL_DEMAGNETIZE_PERIOD_S,
                        params->control_period_s)) {
      EnterWaitField(&next);
      read_requested = 1;
   }
   if (next.phase == GNC_MAGNETIC_CONTROL_CONTROL ||
       next.phase == GNC_MAGNETIC_CONTROL_DEMAGNETIZE) {
      elapsed_ticks = ElapsedTicks(next.cycle_start_tick,
                                   input->control_tick);
      elapsed_s = TicksToSeconds(elapsed_ticks, params->control_period_s);
      if (elapsed_ticks >= DurationTicks(GNC_MAGNETIC_CONTROL_CYCLE_PERIOD_S,
                                        params->control_period_s)) {
         for (i = 0u; i < 3u; ++i) {
            if (!next.axis_on[i]) continue;
            next.actual_on_time_s[i] = elapsed_s;
            next.axis_on[i] = 0;
         }
         EnterWaitField(&next);
         read_requested = 1;
         cycle_completed = 1;
      }
      else {
         if (elapsed_ticks >= DurationTicks(GNC_MAGNETIC_CONTROL_ACTIVE_PERIOD_S,
                                            params->control_period_s))
            next.phase = GNC_MAGNETIC_CONTROL_DEMAGNETIZE;
         for (i = 0u; i < 3u; ++i) {
            if (!next.axis_on[i] ||
                (elapsed_ticks < DurationTicks(next.planned_on_time_s[i],
                                               params->control_period_s) &&
                 elapsed_ticks < DurationTicks(GNC_MAGNETIC_CONTROL_ACTIVE_PERIOD_S,
                                               params->control_period_s)))
               continue;
            next.actual_on_time_s[i] = elapsed_s;
            next.axis_on[i] = 0;
         }
      }
   }
   if (next.phase == GNC_MAGNETIC_CONTROL_WAIT_FIELD &&
       read_requested == 0 &&
       (!state->tick_initialized ||
        input->control_tick > state->last_step_tick) &&
       input->fresh_magnetic_field_valid) {
      StartCycle(input, params, &next);
      sample_accepted = 1;
   }
   BuildOutput(params, &next, input->control_tick, sample_accepted,
               read_requested, cycle_completed, output);
   *state = next;
   return GNC_STATUS_OK;
}

void AcMagneticCycleManagerInit(gnc_magnetic_control_base_state *state)
{
   gnc_magnetic_control_base_init(state);
}

int AcMagneticCycleManagerMagnetometerAllowed(
   const gnc_magnetic_control_base_state *state,
   const gnc_magnetic_control_base_params *params,
   uint64_t control_tick)
{
   return gnc_magnetic_control_base_magnetometer_allowed(
      state, params, control_tick);
}

int AcMagneticCycleManagerStep(
   const gnc_magnetic_control_base_input *input,
   const gnc_magnetic_control_base_params *params,
   gnc_magnetic_control_base_state *state,
   gnc_magnetic_control_base_output *output)
{
   return gnc_magnetic_control_base_step(input, params, state, output);
}
