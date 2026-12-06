/* Behavioural acceptance for the declarative transition gates.
 *
 * The gate table is generated from the mission's declarations by
 * generate_mode_tables.py; this driver only publishes signals and checks which
 * condition bits the evaluator sets. Signal indices come from a header the
 * test writes next to the generated table, so the driver never hand-codes an
 * index mapping. */
#include "AcConditionGates.h"
#include "AcConditionGates.generated.h"
#include "AcFswTypes.h"
#include "GateTestSignals.h"

#include <assert.h>
#include <math.h>
#include <string.h>

static AcFswContext Context;

#define SAMPLE_TIME_S 0.5

#define BIT(name) AC_CONDITION_GATE_BIT_##name

static void Publish(unsigned int signal, double value, int valid)
{
   const uint64_t mask = UINT64_C(1) << signal;
   Context.mode_inputs.signal_values[signal] = valid ? value : 0.0;
   if (valid) Context.mode_inputs.signal_valid_flags |= mask;
   else Context.mode_inputs.signal_valid_flags &= ~mask;
}

static int Bit(unsigned int bit)
{
   return (Context.status.condition_flags & (UINT64_C(1) << bit)) != 0u;
}

static void Tick(void)
{
   Context.measurements.sample_time_s = SAMPLE_TIME_S;
   Context.status.cycle_index++;
   assert(AcConditionGatesEvaluate(&Context) == 0);
}

static void Ticks(unsigned int count)
{
   unsigned int index;
   for (index = 0u; index < count; ++index) Tick();
}

/* Publish a healthy set of measurements for the three classic condition bits. */
static void Healthy(void)
{
   Publish(GT_SIG_BODY_RATE_MAX_DEG_S, 0.4, 1);
   Publish(GT_SIG_RATE_VALID, 1.0, 1);
   Publish(GT_SIG_WHEEL_SPEED_ERROR_MAX_RPM, 1.0, 1);
   Publish(GT_SIG_WHEEL_FEEDBACK_VALID, 1.0, 1);
   Publish(GT_SIG_SUN_ERROR_DEG, 2.0, 1);
   Publish(GT_SIG_SUN_VECTOR_VALID, 1.0, 1);
   Publish(GT_SIG_ATTITUDE_ERROR_DEG, 0.05, 1);
   Publish(GT_SIG_ATTITUDE_VALID, 1.0, 1);
   Publish(GT_SIG_ATTITUDE_ERROR_ARCMIN, 0.5, 1);
   Publish(GT_SIG_GPS_VALID, 1.0, 1);
   Publish(GT_SIG_STAR_TRACKER_VALID, 1.0, 1);
}

static void TestSignalValidityGatesClauses(void)
{
   memset(&Context, 0, sizeof(Context));
   Healthy();
   /* wheel_ready_dwell also needs the wheel signal validity flag; clear it. */
   Publish(GT_SIG_WHEEL_SPEED_ERROR_MAX_RPM, 1.0, 0);
   Ticks(400u);
   assert(!Bit(BIT(WHEEL_READY_DWELL)));
   Publish(GT_SIG_WHEEL_SPEED_ERROR_MAX_RPM, 1.0, 1);
   Publish(GT_SIG_WHEEL_FEEDBACK_VALID, 0.0, 1);
   Ticks(400u);
   assert(!Bit(BIT(WHEEL_READY_DWELL)));
   Publish(GT_SIG_WHEEL_FEEDBACK_VALID, 1.0, 1);
   Ticks(239u);
   assert(!Bit(BIT(WHEEL_READY_DWELL)));
   Tick();
   assert(Bit(BIT(WHEEL_READY_DWELL)));
}

static void TestDwellResetsOnViolation(void)
{
   memset(&Context, 0, sizeof(Context));
   Healthy();
   Ticks(1199u);
   assert(!Bit(BIT(RATE_GOOD_DWELL)));
   Tick();
   assert(Bit(BIT(RATE_GOOD_DWELL)));
   Publish(GT_SIG_BODY_RATE_MAX_DEG_S, 2.0, 1);
   Tick();
   assert(!Bit(BIT(RATE_GOOD_DWELL)));
   Publish(GT_SIG_BODY_RATE_MAX_DEG_S, 0.4, 1);
   Ticks(1199u);
   assert(!Bit(BIT(RATE_GOOD_DWELL)));
   Tick();
   assert(Bit(BIT(RATE_GOOD_DWELL)));
}

static void TestOrGateAndDegradationPath(void)
{
   memset(&Context, 0, sizeof(Context));
   Healthy();
   /* The star-tracker branch of the OR gate is enough on its own. */
   Publish(GT_SIG_SUN_ERROR_DEG, 40.0, 0);
   Publish(GT_SIG_ATTITUDE_ERROR_DEG, 0.1, 1);
   Ticks(2u);
   assert(Bit(BIT(SUN_OR_STAR_FALLBACK)));
   /* Losing the Sun vector and the wheel feedback marks the mission degraded
    * after its dwell. */
   assert(!Bit(BIT(SENSOR_DEGRADED)));
   Publish(GT_SIG_SUN_VECTOR_VALID, 0.0, 1);
   Publish(GT_SIG_WHEEL_FEEDBACK_VALID, 0.0, 1);
   Ticks(19u);
   assert(!Bit(BIT(SENSOR_DEGRADED)));
   Tick();
   assert(Bit(BIT(SENSOR_DEGRADED)));
   assert(!Bit(BIT(NO_SENSOR_DEGRADATION)));
   Publish(GT_SIG_SUN_VECTOR_VALID, 1.0, 1);
   Publish(GT_SIG_WHEEL_FEEDBACK_VALID, 1.0, 1);
   Tick();
   assert(!Bit(BIT(SENSOR_DEGRADED)));
   assert(Bit(BIT(NO_SENSOR_DEGRADATION)));
}

static void TestDwellWithoutResetAndLatch(void)
{
   memset(&Context, 0, sizeof(Context));
   Healthy();
   Context.status.work_mode_id = 4u;
   Ticks(40u); /* 20 s held */
   assert(!Bit(BIT(SUN_REACQUIRED_LATCHED)));
   Publish(GT_SIG_SUN_ERROR_DEG, 30.0, 1);
   Ticks(10u); /* violation does not clear the accumulated dwell */
   assert(!Bit(BIT(SUN_REACQUIRED_LATCHED)));
   Publish(GT_SIG_SUN_ERROR_DEG, 2.0, 1);
   Ticks(20u); /* 30 s total */
   assert(Bit(BIT(SUN_REACQUIRED_LATCHED)));
   /* Latch holds through a violation ... */
   Publish(GT_SIG_SUN_ERROR_DEG, 30.0, 1);
   Ticks(4u);
   assert(Bit(BIT(SUN_REACQUIRED_LATCHED)));
   /* ... until the work mode changes, i.e. the transition was taken. */
   Context.status.work_mode_id = 5u;
   Tick();
   assert(!Bit(BIT(SUN_REACQUIRED_LATCHED)));
}

static void TestCompositionAndCommand(void)
{
   memset(&Context, 0, sizeof(Context));
   Healthy();
   Context.status.work_mode_id = 3u;
   Context.status.condition_flags |= UINT64_C(1) << 6; /* recovery_ready */
   assert(!Bit(BIT(MANUAL_RECOVERY_AUTHORIZED)));
   Context.mode_inputs.predicate_flags |= UINT64_C(1) << 26; /* cmd_recovery */
   Tick();
   assert(Bit(BIT(CMD_RECOVERY)));
   assert(Bit(BIT(MANUAL_RECOVERY_AUTHORIZED)));
   Context.status.fault_flags |= UINT64_C(1) << 0; /* sensor loss */
   Tick();
   assert(!Bit(BIT(MANUAL_RECOVERY_AUTHORIZED)));
   Context.status.fault_flags = 0u;
   Tick();
   assert(Bit(BIT(MANUAL_RECOVERY_AUTHORIZED)));
   /* A command gate is a caller-owned pulse: clearing the predicate clears the
    * bit without any runtime state. */
   Context.mode_inputs.predicate_flags = 0u;
   Tick();
   assert(!Bit(BIT(CMD_RECOVERY)));
}

static void TestLatchedCommandConsumesPulse(void)
{
   const uint64_t armed = UINT64_C(1) << BIT(CMD_SLEW_A);

   memset(&Context, 0, sizeof(Context));
   Healthy();
   Context.status.work_mode_id = 2u;
   /* The caller arms the command once and never clears the bit. */
   Context.mode_inputs.predicate_flags |= armed;
   Tick();
   assert(Bit(BIT(CMD_SLEW_A)));
   /* The latch took over the request, so the pulse is consumed... */
   assert((Context.mode_inputs.predicate_flags & armed) == 0u);
   Ticks(4u);
   assert(Bit(BIT(CMD_SLEW_A)));
   /* ... and the command stays pending until its transition is taken. */
   Context.status.work_mode_id = 7u;
   Tick();
   assert(!Bit(BIT(CMD_SLEW_A)));
   Ticks(2u);
   assert(!Bit(BIT(CMD_SLEW_A)));
}

static void TestFlagAndTimeout(void)
{
   memset(&Context, 0, sizeof(Context));
   Healthy();
   Context.status.maneuver_reference_complete = 1;
   Context.status.requested_work_mode_id = 7u;
   Tick();
   assert(Bit(BIT(SLEW_A_REFERENCE_DONE)));
   assert(!Bit(BIT(SLEW_B_REFERENCE_DONE)));
   Context.status.requested_work_mode_id = 8u;
   Tick();
   assert(!Bit(BIT(SLEW_A_REFERENCE_DONE)));
   assert(Bit(BIT(SLEW_B_REFERENCE_DONE)));

   Context.status.work_mode_id = 5u;
   Context.status.mode_elapsed_ticks = 400u; /* 200 s in the wrong mode */
   Tick();
   assert(!Bit(BIT(SLEW_A_TIMEOUT)));
   Context.status.work_mode_id = 7u;
   Context.status.mode_elapsed_ticks = 179u; /* 89.5 s */
   Tick();
   assert(!Bit(BIT(SLEW_A_TIMEOUT)));
   Context.status.mode_elapsed_ticks = 180u;
   Tick();
   assert(Bit(BIT(SLEW_A_TIMEOUT)));
}

static void TestExtensionGateIsTaskOwned(void)
{
   memset(&Context, 0, sizeof(Context));
   Healthy();
   /* Extension gates are produced by task code; the evaluator must not clear
    * the bit the task set. */
   Context.status.condition_flags |=
      UINT64_C(1) << AC_CONDITION_GATE_BIT_MISSION_EXTENSION_PULSE;
   Ticks(3u);
   assert(Bit(AC_CONDITION_GATE_BIT_MISSION_EXTENSION_PULSE));
}

/* A validity token the mission invented: the fixture declares a
 * ``star_tracker_valid`` signal and the obs_a gate requires token
 * ``star_tracker``, which is not in the builtin catalogue. */
static void TestMissionDefinedValidityToken(void)
{
   memset(&Context, 0, sizeof(Context));
   Healthy();
   Context.status.work_mode_id = 4u;
   Publish(GT_SIG_ATTITUDE_ERROR_ARCMIN, 0.5, 1);
   Publish(GT_SIG_STAR_TRACKER_VALID, 0.0, 1);
   Ticks(1800u); /* 900 s with the star tracker unavailable */
   assert(!Bit(BIT(OBS_A_DWELL)));
   Publish(GT_SIG_STAR_TRACKER_VALID, 1.0, 1);
   Ticks(1799u);
   assert(!Bit(BIT(OBS_A_DWELL)));
   Tick();
   assert(Bit(BIT(OBS_A_DWELL)));
}

int main(void)
{
   TestSignalValidityGatesClauses();
   TestDwellResetsOnViolation();
   TestOrGateAndDegradationPath();
   TestDwellWithoutResetAndLatch();
   TestCompositionAndCommand();
   TestLatchedCommandConsumesPulse();
   TestFlagAndTimeout();
   TestMissionDefinedValidityToken();
   TestExtensionGateIsTaskOwned();
   return 0;
}
