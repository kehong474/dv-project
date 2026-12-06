#include "AcFswStages.h"

#include "AcFswMath.h"
#include "AcConditionGates.h"
#include "AcGncExtension.h"
#include "AcModeTables.h"
#include "AcTaskPolicy.h"

#include <math.h>
#include <string.h>

static const double RadToDeg = 57.2957795130823208768;

/* Mission is an editable task policy. Measurements are from this tick;
 * navigation is the previous completed determination, retained by SensorIngest.
 * Do not infer attitude from a raw star valid bit or reuse previous predicates. */
static int BodyRateMaximum(const AcFswContext *context, double *maximum)
{
   const double *rate = NULL;
   size_t i;
   *maximum = 0.0;
   if ((context->measurements.valid_mask & GNC_FSW_GYRO_VALID) != 0u)
      rate = context->measurements.gyro_rate_b_rad_s;
   else if ((context->navigation.valid_mask & GNC_FSW_RATE_VALID) != 0u)
      rate = context->navigation.omega_bn_b_rad_s;
   if (rate == NULL || !AcFswFiniteVector(rate, 3u)) return 0;
   for (i = 0u; i < 3u; ++i)
      *maximum = fmax(*maximum, fabs(rate[i]) * RadToDeg);
   return isfinite(*maximum);
}

static int WheelSpeedErrorMaximum(const AcFswContext *context, double *maximum)
{
   size_t i;
   *maximum = 0.0;
   if (context->wheel_count == 0u || context->wheel_count > AC_FSW_MAX_WHEELS ||
       context->wheel_count != context->wheel_speed_reference_count ||
       (context->measurements.valid_mask & GNC_FSW_WHEEL_FEEDBACK_VALID) == 0u)
      return 0;
   for (i = 0u; i < context->wheel_count; ++i) {
      const double error = fabs(context->wheel_feedback[i].speed_rpm -
                                 context->wheel_speed_reference_rpm[i]);
      if (!isfinite(error)) return 0;
      *maximum = fmax(*maximum, error);
   }
   return 1;
}

static int SunVector(const AcFswContext *context, const double q[4],
                     int attitude_valid, double result[3])
{
   double sun_n[3];
   if ((context->measurements.valid_mask & GNC_FSW_SUN_VECTOR_B_VALID) != 0u &&
       AcFswNormalize3(context->measurements.sun_vector_b_unit, result))
      return 1;
   if (!attitude_valid ||
       (context->environment.valid_mask & GNC_FSW_SUN_VECTOR_N_VALID) == 0u ||
       !AcFswNormalize3(context->environment.sun_vector_n_unit, sun_n))
      return 0;
   /* q_bn maps N components into B (scalar last, passive convention). */
   result[0] = (q[0]*q[0]-q[1]*q[1]-q[2]*q[2]+q[3]*q[3])*sun_n[0] +
      2.0*(q[0]*q[1]+q[2]*q[3])*sun_n[1] +
      2.0*(q[0]*q[2]-q[1]*q[3])*sun_n[2];
   result[1] = 2.0*(q[0]*q[1]-q[2]*q[3])*sun_n[0] +
      (-q[0]*q[0]+q[1]*q[1]-q[2]*q[2]+q[3]*q[3])*sun_n[1] +
      2.0*(q[1]*q[2]+q[0]*q[3])*sun_n[2];
   result[2] = 2.0*(q[0]*q[2]+q[1]*q[3])*sun_n[0] +
      2.0*(q[1]*q[2]-q[0]*q[3])*sun_n[1] +
      (-q[0]*q[0]-q[1]*q[1]+q[2]*q[2]+q[3]*q[3])*sun_n[2];
   return AcFswNormalize3(result, result);
}

static void PublishSignal(AcFswContext *context, unsigned int index,
                          double value, int valid)
{
   const uint64_t bit = UINT64_C(1) << index;
   context->mode_inputs.signal_values[index] = valid ? value : 0.0;
   context->mode_inputs.signal_valid_flags &= ~bit;
   if (valid) context->mode_inputs.signal_valid_flags |= bit;
}

/* -------------------------------------------------------------------------
 * Full nominal mission sequencing (XX CubeSat).
 *
 * The task owns two condition bits that the template does not produce:
 *   bit 10 slew_command_due      : absolute 6000 s slew command after epoch
 *   bit 11 slew_profile_complete : task slew trajectory reached its target
 *
 * The 45 deg slew target is q_est(6000 s) (x) relative. The star trackers
 * publish a fresh noisy absolute attitude every control tick, so a single
 * sample at the command instant would inject that sample's noise into the
 * fixed inertial target used by the final precision hold. Sun hold is a
 * stationary inertial attitude; therefore the estimate used for the command
 * is a first-order geodesic low-pass of the template determination output,
 * which is still an estimate at the command instant (not truth) but with the
 * measurement noise averaged. The filter is only advanced in sun hold and is
 * reset on every mode change, so it never lags an acquisition slew.
 */
#define AC_MISSION_SLEW_COMMAND_T_S 6000.0
#define AC_MISSION_ATTITUDE_FILTER_TAU_S 20.0
#define AC_MISSION_CONDITION_SLEW_COMMAND_DUE 10u
#define AC_MISSION_CONDITION_SLEW_PROFILE_COMPLETE 11u
#define AC_MISSION_DEG_TO_RAD 0.01745329251994329577

static double SlewEstimateQ[4] = {0.0, 0.0, 0.0, 1.0};
static int SlewEstimateValid;
static uint32_t SlewEstimateMode = AC_FSW_INVALID_MODE_ID;

static void SlewEstimateReset(void)
{
   SlewEstimateQ[0] = 0.0;
   SlewEstimateQ[1] = 0.0;
   SlewEstimateQ[2] = 0.0;
   SlewEstimateQ[3] = 1.0;
   SlewEstimateValid = 0;
}

/* Low-pass the measured attitude with a fixed time constant. The update is a
 * geodesic step of gain*error towards the new sample, applied on the right so
 * the filter stays a unit q_bn with the passive scalar-last convention. */
static void SlewEstimateUpdate(const AcFswContext *context)
{
   double measured[4], inverse[4], error[4], delta[4], next[4];
   double axis[3], norm, angle, gain, half;
   double dt = context->measurements.sample_time_s;
   size_t i;

   if ((context->navigation.valid_mask & GNC_FSW_ATTITUDE_VALID) == 0u ||
       !AcFswNormalizeQuaternion(context->navigation.q_bn_scalar_last,
                                 measured))
      return;
   if (!SlewEstimateValid) {
      memcpy(SlewEstimateQ, measured, sizeof(SlewEstimateQ));
      SlewEstimateValid = 1;
      return;
   }
   if (!isfinite(dt) || dt <= 0.0) return;
   gain = dt / AC_MISSION_ATTITUDE_FILTER_TAU_S;
   if (gain > 1.0) gain = 1.0;
   if (measured[0] * SlewEstimateQ[0] + measured[1] * SlewEstimateQ[1] +
       measured[2] * SlewEstimateQ[2] + measured[3] * SlewEstimateQ[3] < 0.0)
      for (i = 0u; i < 4u; ++i) measured[i] = -measured[i];
   for (i = 0u; i < 3u; ++i) inverse[i] = -SlewEstimateQ[i];
   inverse[3] = SlewEstimateQ[3];
   AcFswQuaternionMultiply(inverse, measured, error);
   if (error[3] < 0.0)
      for (i = 0u; i < 4u; ++i) error[i] = -error[i];
   norm = sqrt(error[0] * error[0] + error[1] * error[1] +
               error[2] * error[2]);
   if (!isfinite(norm)) return;
   angle = 2.0 * atan2(norm, error[3]);
   if (!isfinite(angle) || norm <= 1.0e-12) {
      axis[0] = 1.0; axis[1] = 0.0; axis[2] = 0.0;
   }
   else {
      for (i = 0u; i < 3u; ++i) axis[i] = error[i] / norm;
   }
   half = 0.5 * gain * angle;
   for (i = 0u; i < 3u; ++i) delta[i] = axis[i] * sin(half);
   delta[3] = cos(half);
   AcFswQuaternionMultiply(SlewEstimateQ, delta, next);
   if (AcFswNormalizeQuaternion(next, next))
      memcpy(SlewEstimateQ, next, sizeof(SlewEstimateQ));
}

static int AcMissionModeTaskExtension(AcFswContext *context)
{
   uint64_t bits = 0u;
   const uint32_t mode = context->status.work_mode_id;

   /* BEGIN AIGNC CORELIB TASK EXTENSION: mission conditions and fault policy */
   if (mode != SlewEstimateMode) {
      SlewEstimateReset();
      SlewEstimateMode = mode;
   }
   if (mode == 4u && SlewEstimateMode == 4u)
      SlewEstimateUpdate(context);

   /* Absolute-time slew command. Sun hold has already been established for
    * more than the required pre-maneuver window when this bit first sets. */
   if (mode == 4u && SlewEstimateValid &&
       isfinite(context->sample.time_j2000_s) &&
       context->sample.time_j2000_s >=
          AC_MISSION_SLEW_COMMAND_T_S - 1.0e-9) {
      const double axis_component =
         0.57735026918962576451 * sin(22.5 * AC_MISSION_DEG_TO_RAD);
      const double relative[4] = {
         axis_component, axis_component, axis_component,
         cos(22.5 * AC_MISSION_DEG_TO_RAD)
      };
      double target[4];
      AcFswQuaternionMultiply(SlewEstimateQ, relative, target);
      if (AcFswNormalizeQuaternion(target, target)) {
         memcpy(context->guidance_request.target_q_bn_scalar_last, target,
                sizeof(context->guidance_request.target_q_bn_scalar_last));
         context->guidance_request.target_attitude_valid = 1;
         bits |= UINT64_C(1) << AC_MISSION_CONDITION_SLEW_COMMAND_DUE;
      }
   }
   /* The task slew trajectory reports completion through the template's
    * maneuver_reference_complete status, which the guidance extension owns for
    * the custom profile. */
   if (mode == 5u && context->status.maneuver_reference_complete)
      bits |= UINT64_C(1) << AC_MISSION_CONDITION_SLEW_PROFILE_COMPLETE;
   context->status.condition_flags |= bits;
   /* END AIGNC CORELIB TASK EXTENSION: mission conditions and fault policy */
   return 0;
}

int AcMissionMode(AcFswContext *context)
{
   const AcMissionPolicy *policy;
   uint64_t conditions = 0u;
   uint64_t faults = 0u;
   const uint64_t hardware_fault_mask =
      (UINT64_C(1) << AC_MISSION_FAULT_ACTUATOR_LOSS) |
      (UINT64_C(1) << AC_MISSION_FAULT_CONFIGURATION) |
      (UINT64_C(1) << AC_MISSION_FAULT_EXECUTION);
   double rate_max, wheel_error, q[4], sun[3], axis[3];
   double sun_error = 0.0, attitude_error = 0.0;
   int rate_valid, wheel_valid, attitude_valid, sun_valid, sun_error_valid;
   int attitude_error_valid, target_error_valid, timeout = 0, recovery;
   const double *target;
   uint32_t requested;

   if (context == NULL) return -1;
   policy = context->config.mission_policy != NULL ?
      context->config.mission_policy : AcMissionPolicyDefault();
   rate_valid = BodyRateMaximum(context, &rate_max);
   wheel_valid = WheelSpeedErrorMaximum(context, &wheel_error);
   attitude_valid =
      (context->navigation.valid_mask & GNC_FSW_ATTITUDE_VALID) != 0u &&
      AcFswNormalizeQuaternion(context->navigation.q_bn_scalar_last, q);
   sun_valid = SunVector(context, q, attitude_valid, sun);
   sun_error_valid = sun_valid &&
      AcFswNormalize3(policy->target_sun_axis_b_unit, axis);
   if (sun_error_valid)
      sun_error = acos(AcFswClamp(AcFswDot3(sun, axis), -1.0, 1.0)) * RadToDeg;
   /* Slew completion tests its fixed terminal target.  Final moving-frame
    * modes report error against their current guidance reference. */
   if (context->status.work_mode_id == 8u &&
       (context->guidance.valid_mask & GNC_FSW_ATTITUDE_VALID) != 0u)
      target = context->guidance.reference_q_bn_scalar_last;
   else if (context->guidance_runtime.maneuver_target_valid)
      target = context->guidance_runtime.maneuver_target_q_bn_scalar_last;
   else if (context->guidance_request.target_attitude_valid)
      target = context->guidance_request.target_q_bn_scalar_last;
   else target = NULL;
   target_error_valid = attitude_valid && target != NULL &&
      AcFswPrincipalQuaternionError(q, target, &attitude_error);
   attitude_error_valid = target_error_valid;
   if (attitude_error_valid) attitude_error *= RadToDeg;
   else if (attitude_valid &&
            (context->guidance.valid_mask & GNC_FSW_ATTITUDE_VALID) != 0u) {
      attitude_error_valid = AcFswPrincipalQuaternionError(q,
         context->guidance.reference_q_bn_scalar_last, &attitude_error);
      if (attitude_error_valid) attitude_error *= RadToDeg;
   }

   if (rate_valid && rate_max <= policy->detumble_rate_max_deg_s)
      conditions |= UINT64_C(1) << AC_MISSION_CONDITION_BODY_RATE_GOOD;
   if (wheel_valid && wheel_error <= policy->wheel_speed_error_max_rpm &&
       attitude_valid && sun_valid)
      conditions |= UINT64_C(1) << AC_MISSION_CONDITION_WHEEL_SPINUP_COMPLETE;
   if (rate_valid && rate_max <= policy->sun_capture_rate_max_deg_s &&
       attitude_valid && sun_error_valid &&
       sun_error <= policy->sun_capture_error_max_deg)
      conditions |= UINT64_C(1) << AC_MISSION_CONDITION_SUN_ACQUIRED;
   if (context->status.maneuver_reference_complete &&
       target_error_valid && rate_valid &&
       rate_max <= policy->maneuver_rate_max_deg_s &&
       attitude_error <= policy->maneuver_error_max_deg)
      conditions |= UINT64_C(1) << AC_MISSION_CONDITION_MANEUVER_COMPLETE;

   if (!attitude_valid)
      faults |= UINT64_C(1) << AC_MISSION_FAULT_SENSOR_LOSS;
   if (context->platform.wheel_count > context->wheel_count)
      faults |= UINT64_C(1) << AC_MISSION_FAULT_ACTUATOR_LOSS;
   if (context->status.fault != AC_FSW_FAULT_NONE)
      faults |= UINT64_C(1) << AC_MISSION_FAULT_EXECUTION;
   /* Attitude loss has its own timeout. It is not an immediate hardware fault. */
   if ((faults & hardware_fault_mask) != 0u)
      conditions |= UINT64_C(1) << AC_MISSION_CONDITION_HARDWARE_FAULT;
   if (!attitude_valid) {
      if (context->attitude_invalid_ticks != UINT64_MAX)
         context->attitude_invalid_ticks++;
   }
   else context->attitude_invalid_ticks = 0u;
   if (context->config.attitude_loss_timeout_s > 0.0 &&
       isfinite(context->config.attitude_loss_timeout_s) &&
       context->measurements.sample_time_s > 0.0 &&
       isfinite(context->measurements.sample_time_s))
      timeout = (double)context->attitude_invalid_ticks >=
         context->config.attitude_loss_timeout_s /
            context->measurements.sample_time_s;
   if (timeout)
      conditions |= UINT64_C(1) << AC_MISSION_CONDITION_ATTITUDE_TIMEOUT;
   /* Model field can support recovery during the magnetic actuation interval;
    * requiring a magnetometer sample every tick prevents a continuous dwell. */
   recovery = (context->measurements.valid_mask & GNC_FSW_SUN_VECTOR_B_VALID) != 0u &&
      (context->environment.valid_mask &
         (GNC_FSW_SUN_VECTOR_N_VALID | GNC_FSW_MAGNETIC_FIELD_N_VALID)) ==
         (GNC_FSW_SUN_VECTOR_N_VALID | GNC_FSW_MAGNETIC_FIELD_N_VALID) &&
      (faults & hardware_fault_mask) == 0u;
   if (recovery)
      conditions |= UINT64_C(1) << AC_MISSION_CONDITION_RECOVERY_READY;
   /* This field is caller-owned input, not feedback from last cycle. */
   conditions |= context->mode_inputs.predicate_flags;

   requested = context->status.requested_work_mode_id;
   if (requested != AC_FSW_INVALID_MODE_ID &&
       AcModeTableFindWorkMode(requested) == NULL) {
      context->status.command_rejected = 1;
      context->status.rejected_command = (int64_t)requested;
      context->status.requested_work_mode_id = AC_FSW_INVALID_MODE_ID;
   }
   context->status.condition_flags = conditions;
   context->status.fault_flags = faults;
   context->status.health_flags |= faults;
   if (AcMissionModeTaskExtension(context) != 0) return -1;
   /* IDs 0..9 have the work_mode_table.json semantics; 10+ remain task-owned. */
   PublishSignal(context, 0u, rate_max, rate_valid);
   PublishSignal(context, 1u, wheel_error, wheel_valid);
   PublishSignal(context, 2u, attitude_valid ? 1.0 : 0.0, 1);
   PublishSignal(context, 3u, sun_valid ? 1.0 : 0.0, 1);
   PublishSignal(context, 4u, sun_error, sun_error_valid);
   PublishSignal(context, 5u, context->status.maneuver_reference_complete ? 1.0 : 0.0, 1);
   PublishSignal(context, 6u, attitude_error, attitude_error_valid);
   PublishSignal(context, 7u,
      (conditions & (UINT64_C(1) << AC_MISSION_CONDITION_HARDWARE_FAULT)) ? 1.0 : 0.0, 1);
   PublishSignal(context, 8u,
      (conditions & (UINT64_C(1) << AC_MISSION_CONDITION_RECOVERY_READY)) ? 1.0 : 0.0, 1);
   PublishSignal(context, 9u,
      (conditions & (UINT64_C(1) << AC_MISSION_CONDITION_ATTITUDE_TIMEOUT)) ? 1.0 : 0.0, 1);
   if (AcGncExtensionMissionMode(context) != 0) return -1;
   /* Declarative transition gates run last: they consume the signals that the
    * builtin conditions and any task extension published this cycle. */
   return AcConditionGatesEvaluate(context) == 0 ? 0 : -1;
}
