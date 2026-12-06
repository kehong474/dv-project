#include "AcFswStages.h"

#include "AcFswMath.h"
#include "AcExecutionTrace.h"
#include "AcGuidanceTaskTemplate.h"
#include "AcTaskPolicy.h"

#include <math.h>
#include <string.h>

static int ValidQuaternion(const double q[4])
{
   double normalized[4];
   return AcFswNormalizeQuaternion(q, normalized);
}

static int HoldGuidance(AcFswContext *context)
{
   if (!context->guidance_runtime.held_attitude_valid) {
      if ((context->determination.valid_mask & GNC_FSW_ATTITUDE_VALID) == 0u ||
          !AcFswNormalizeQuaternion(
             context->determination.navigation.q_bn_scalar_last,
             context->guidance_runtime.held_q_bn_scalar_last))
         return 0;
      context->guidance_runtime.held_attitude_valid = 1;
   }
   context->guidance.valid_mask =
      GNC_FSW_ATTITUDE_VALID | GNC_FSW_RATE_VALID;
   memcpy(context->guidance.reference_q_bn_scalar_last,
          context->guidance_runtime.held_q_bn_scalar_last,
          sizeof(context->guidance.reference_q_bn_scalar_last));
   memset(context->guidance.reference_rate_b_rad_s, 0,
          sizeof(context->guidance.reference_rate_b_rad_s));
   return 1;
}

static int GenerateVectorFrameInput(AcFswContext *context,
                                    gnc_vector_frame_guidance_input *input)
{
   if (context->guidance_runtime.captured_vector_frame_valid) {
      *input = context->guidance_runtime.captured_vector_frame;
      return 1;
   }
   if (context->guidance_request.vector_frame_valid) {
      *input = context->guidance_request.vector_frame;
      return 1;
   }
   if ((context->environment.valid_mask & GNC_FSW_SUN_VECTOR_N_VALID) == 0u)
      return 0;
   /* Full XX mission frame: body +Z is the Sun and body +Y is the fixed
    * inertial direction in the inertial XOY plane. The template leaf fixes
    * body +Z -> primary and body +X -> secondary, so choose the secondary that
    * makes +Y = normalize(ez x sun) horizontal:
    *     x = normalize( (sun . ez) * sun - ez ),  y = sun x x.
    * This is an inertial direction; it is latched by the capture entry action
    * and the reference is otherwise static. */
   memset(input, 0, sizeof(*input));
   if (!AcFswNormalize3(context->environment.sun_vector_n_unit,
                        input->primary_reference_n))
      return 0;
   {
      const double *sun = input->primary_reference_n;
      double secondary[3] = {
         sun[0] * sun[2],
         sun[1] * sun[2],
         sun[2] * sun[2] - 1.0
      };
      if (!AcFswNormalize3(secondary, input->secondary_reference_n))
         return 0;
   }
   return 1;
}

static int PrepareManeuverTarget(AcFswContext *context)
{
   AcGuidanceRuntimeState *runtime = &context->guidance_runtime;
   if (context->guidance_request.target_attitude_valid)
      return runtime->maneuver_target_valid = AcFswNormalizeQuaternion(
         context->guidance_request.target_q_bn_scalar_last,
         runtime->maneuver_target_q_bn_scalar_last);
   else {
      const AcManeuverPolicy *policy = context->config.maneuver_policy;
      double axis[3], relative[4], current[4], half_angle;
      size_t i;
      if (policy == NULL) policy = AcManeuverPolicyDefault();
      runtime->maneuver_target_valid = 0;
      if ((context->determination.valid_mask & GNC_FSW_ATTITUDE_VALID) == 0u ||
          !AcFswNormalizeQuaternion(
             context->determination.navigation.q_bn_scalar_last, current) ||
          !AcFswNormalize3(policy->axis_reference_unit, axis) ||
          !isfinite(policy->angle_deg) || fabs(policy->angle_deg) > 180.0)
         return 0;
      half_angle = policy->angle_deg * 3.14159265358979323846 / 360.0;
      for (i = 0u; i < 3u; ++i) relative[i] = axis[i] * sin(half_angle);
      relative[3] = cos(half_angle);
      AcFswQuaternionMultiply(current, relative,
                              runtime->maneuver_target_q_bn_scalar_last);
      runtime->maneuver_target_valid = AcFswNormalizeQuaternion(
         runtime->maneuver_target_q_bn_scalar_last,
         runtime->maneuver_target_q_bn_scalar_last);
      return runtime->maneuver_target_valid;
   }
}

/* Guidance actions run after this tick's determination, and are retried when
 * their inputs are unavailable. Task code can replace/extend this dispatcher. */
static int GuidanceActions(AcFswContext *context)
{
   AcGuidanceRuntimeState *runtime = &context->guidance_runtime;
   uint32_t actions = runtime->pending_entry_actions;
   if ((actions & AC_ENTRY_ACTION_START_MANEUVER) != 0u) {
      if (!PrepareManeuverTarget(context)) return 0;
      context->guidance_replan_required = 1;
      context->status.maneuver_command_active = 1;
      context->status.maneuver_reference_complete = 0;
      runtime->pending_entry_actions &= ~AC_ENTRY_ACTION_START_MANEUVER;
   }
   if ((actions & AC_ENTRY_ACTION_HOLD_MANEUVER_TARGET) != 0u) {
      if (!runtime->maneuver_target_valid) {
         if (!context->guidance_request.target_attitude_valid ||
             !AcFswNormalizeQuaternion(
                context->guidance_request.target_q_bn_scalar_last,
                runtime->maneuver_target_q_bn_scalar_last))
            return 0;
         runtime->maneuver_target_valid = 1;
      }
      memcpy(runtime->held_q_bn_scalar_last,
             runtime->maneuver_target_q_bn_scalar_last,
             sizeof(runtime->held_q_bn_scalar_last));
      runtime->held_attitude_valid = 1;
      memset(&context->guidance_request.direct_guidance, 0,
             sizeof(context->guidance_request.direct_guidance));
      context->guidance_request.direct_guidance.valid_mask =
         GNC_FSW_ATTITUDE_VALID | GNC_FSW_RATE_VALID;
      memcpy(context->guidance_request.direct_guidance.reference_q_bn_scalar_last,
             runtime->held_q_bn_scalar_last,
             sizeof(runtime->held_q_bn_scalar_last));
      context->guidance_request.direct_guidance_valid = 1;
      runtime->pending_entry_actions &= ~AC_ENTRY_ACTION_HOLD_MANEUVER_TARGET;
   }
   if ((actions & AC_ENTRY_ACTION_CAPTURE_SUN_REFERENCE) != 0u) {
      gnc_vector_frame_guidance_input input;
      double normalized[3];
      if (!GenerateVectorFrameInput(context, &input) ||
          !AcFswNormalize3(input.primary_reference_n, normalized) ||
          !AcFswFiniteVector(input.secondary_reference_n, 3u)) return 0;
      runtime->captured_vector_frame = input;
      runtime->captured_vector_frame_valid = 1;
      runtime->pending_entry_actions &= ~AC_ENTRY_ACTION_CAPTURE_SUN_REFERENCE;
   }
   return 1;
}

/* -------------------------------------------------------------------------
 * Published-reference slew limiting.
 *
 * Some providers rebuild their reference attitude from the target vectors on
 * every sample instead of driving a trajectory, so the published reference
 * *steps* whenever the target changes. The important case is the vector-frame
 * leaf: its reference is recomputed from the reference vectors each sample, and
 * the mode profile already declares how fast such a reference is allowed to
 * move (guidance.vector_frame.maximum_reference_rate_rad_s and
 * ...maximum_reference_acceleration_rad_s2). The leaf applies those limits to
 * the rate it reports, not to the reference attitude itself, so a step still
 * reaches the control law, which answers it with a body rate set by the gain
 * ratio instead of by the declared limit.
 *
 * This stage publishes the provider's target unchanged, but drives the
 * published reference towards it along a trapezoid bounded by the same
 * declared limits. The reference therefore stays continuous, the tracking
 * error during an acquisition stays inside the profile's own rate budget
 * whatever gains the steady-state error budget needs, and the closed-loop
 * transient no longer depends on the gain ratio. Once the slew converges the
 * target itself and the provider's own reference rate are published, so a
 * settled reference is identical to the provider output and the steady-state
 * accuracy and stability metrics see exactly the reference they saw before.
 *
 * The slew state is seeded from the measured attitude on the first sample of a
 * residence and reset whenever the provider withdraws the reference or the
 * work mode changes, so a later entry never inherits a stale reference.
 */
#define AC_REFERENCE_SLEW_CONVERGED_RAD 3.490658503988659e-4 /* 0.02 deg */
#define AC_REFERENCE_SLEW_EPSILON 1.0e-12

static uint32_t ReferenceSlewModeId;
static int ReferenceSlewValid;
static double ReferenceSlewQ[4];
static double ReferenceSlewRateRadS[3];

static void ResetReferenceSlew(void)
{
   ReferenceSlewModeId = 0u;
   ReferenceSlewValid = 0;
   ReferenceSlewQ[0] = 0.0;
   ReferenceSlewQ[1] = 0.0;
   ReferenceSlewQ[2] = 0.0;
   ReferenceSlewQ[3] = 1.0;
   memset(ReferenceSlewRateRadS, 0, sizeof(ReferenceSlewRateRadS));
}

static double ReferenceSlewNorm3(const double value[3])
{
   return sqrt(value[0] * value[0] + value[1] * value[1] +
               value[2] * value[2]);
}

/* Body-frame rotation that takes `from` to `to` (conj(q_from) * q_to), so
 * that rotating `from` by it about its own axis is exactly the geodesic step
 * towards `to` and not a conjugated rotation that can circle the target. */
static int ReferenceSlewErrorQuaternion(const double from[4], const double to[4],
                                        double error[4])
{
   double inverse[4];
   double product[4];
   size_t i;

   inverse[0] = -from[0];
   inverse[1] = -from[1];
   inverse[2] = -from[2];
   inverse[3] = from[3];
   AcFswQuaternionMultiply(inverse, to, product);
   if (!AcFswNormalizeQuaternion(product, error)) return 0;
   if (error[3] < 0.0)
      for (i = 0u; i < 4u; ++i) error[i] = -error[i];
   return 1;
}

/* Advance the published reference one accepted sample towards the provider's
 * target, then hand it to the common reference validation. */
static int LimitPublishedReference(AcFswContext *context,
                                   double maximum_rate_rad_s,
                                   double maximum_acceleration_rad_s2)
{
   const double sample_time_s = context->measurements.sample_time_s;
   double target_q_bn[4];
   double target_rate_b_rad_s[3];
   double error[4];
   double axis[3];
   double command_rate[3];
   double delta[4];
   double step_q[4];
   double error_norm;
   double remaining_rad;
   double target_rate_norm_rad_s;
   double rate_rad_s;
   double previous_rate_rad_s;
   double acceleration_step_rad_s;
   double deceleration_rate_rad_s;
   double angular_step_rad;
   double half_step_rad;
   size_t i;

   if (!isfinite(sample_time_s) || sample_time_s <= 0.0) return 0;
   memcpy(target_q_bn, context->guidance.reference_q_bn_scalar_last,
          sizeof(target_q_bn));
   memcpy(target_rate_b_rad_s, context->guidance.reference_rate_b_rad_s,
          sizeof(target_rate_b_rad_s));
   if ((context->guidance.valid_mask & GNC_FSW_RATE_VALID) == 0u)
      memset(target_rate_b_rad_s, 0, sizeof(target_rate_b_rad_s));
   if (!ReferenceSlewValid) {
      if ((context->determination.valid_mask & GNC_FSW_ATTITUDE_VALID) == 0u ||
          !AcFswNormalizeQuaternion(
             context->determination.navigation.q_bn_scalar_last,
             ReferenceSlewQ)) {
         /* Without a measured seed there is nothing to slew away from, so the
          * provider's own reference stays in force and limiting resumes on the
          * next sample. */
         memcpy(ReferenceSlewQ, target_q_bn, sizeof(ReferenceSlewQ));
         memcpy(ReferenceSlewRateRadS, target_rate_b_rad_s,
                sizeof(ReferenceSlewRateRadS));
         if (!AcFswNormalizeQuaternion(ReferenceSlewQ, ReferenceSlewQ))
            return 0;
         ReferenceSlewValid = 1;
         return 1;
      }
      memset(ReferenceSlewRateRadS, 0, sizeof(ReferenceSlewRateRadS));
      ReferenceSlewValid = 1;
   }
   if (!ReferenceSlewErrorQuaternion(ReferenceSlewQ, target_q_bn, error))
      return 0;
   error_norm = ReferenceSlewNorm3(error);
   remaining_rad = 2.0 * atan2(error_norm, error[3]);
   if (!isfinite(remaining_rad)) return 0;
   target_rate_norm_rad_s = ReferenceSlewNorm3(target_rate_b_rad_s);
   /* Arrival criterion. The geo-desic approach is deceleration limited to
    * sqrt(2*a*remaining) while the provider's target frame turns at
    * target_rate_norm, so below the equilibrium lag omega^2/(2a) the loop can
    * never close the gap and would hold a permanent reference offset instead of
    * acquiring the frame. Acquire the target once the approach speed falls to
    * the speed at which the target itself recedes; for a static target this
    * reduces to the fixed convergence band. */
   if (remaining_rad <= AC_REFERENCE_SLEW_CONVERGED_RAD ||
       sqrt(2.0 * maximum_acceleration_rad_s2 * remaining_rad) <=
           target_rate_norm_rad_s + maximum_acceleration_rad_s2 * sample_time_s) {
      /* Acquired: publish the target itself, with the provider's own rate, so
       * a settled reference carries no slew state at all. */
      memcpy(ReferenceSlewQ, target_q_bn, sizeof(ReferenceSlewQ));
      memcpy(ReferenceSlewRateRadS, target_rate_b_rad_s,
             sizeof(ReferenceSlewRateRadS));
      if (!AcFswNormalizeQuaternion(ReferenceSlewQ, ReferenceSlewQ)) return 0;
   }
   else {
      if (error_norm <= AC_REFERENCE_SLEW_EPSILON) return 0;
      for (i = 0u; i < 3u; ++i) axis[i] = error[i] / error_norm;
      rate_rad_s = maximum_rate_rad_s;
      /* Constant-deceleration arrival bound: never leave the published
       * reference a distance it cannot stop inside without exceeding the
       * declared rate limit. */
      deceleration_rate_rad_s =
         sqrt(2.0 * maximum_acceleration_rad_s2 * remaining_rad);
      if (rate_rad_s > deceleration_rate_rad_s)
         rate_rad_s = deceleration_rate_rad_s;
      previous_rate_rad_s = ReferenceSlewNorm3(ReferenceSlewRateRadS);
      acceleration_step_rad_s = maximum_acceleration_rad_s2 * sample_time_s;
      if (rate_rad_s > previous_rate_rad_s + acceleration_step_rad_s)
         rate_rad_s = previous_rate_rad_s + acceleration_step_rad_s;
      angular_step_rad = rate_rad_s * sample_time_s;
      if (angular_step_rad > remaining_rad) angular_step_rad = remaining_rad;
      rate_rad_s = angular_step_rad / sample_time_s;
      for (i = 0u; i < 3u; ++i) command_rate[i] = axis[i] * rate_rad_s;
      half_step_rad = 0.5 * angular_step_rad;
      for (i = 0u; i < 3u; ++i) delta[i] = axis[i] * sin(half_step_rad);
      delta[3] = cos(half_step_rad);
      AcFswQuaternionMultiply(ReferenceSlewQ, delta, step_q);
      if (!AcFswNormalizeQuaternion(step_q, ReferenceSlewQ)) return 0;
      memcpy(ReferenceSlewRateRadS, command_rate,
             sizeof(ReferenceSlewRateRadS));
   }
   context->guidance.valid_mask = GNC_FSW_ATTITUDE_VALID | GNC_FSW_RATE_VALID;
   memcpy(context->guidance.reference_q_bn_scalar_last, ReferenceSlewQ,
          sizeof(context->guidance.reference_q_bn_scalar_last));
   memcpy(context->guidance.reference_rate_b_rad_s, ReferenceSlewRateRadS,
          sizeof(context->guidance.reference_rate_b_rad_s));
   return 1;
}

/* -------------------------------------------------------------------------
 * Task 45 deg slew trajectory.
 *
 * gnc_attitude_guidance composes its hold quaternion as q_target (x) q_initial,
 * which is only equivalent to the planned body-frame maneuver when the plan
 * starts at identity. The full XX nominal chain starts the 45 deg maneuver from
 * an arbitrary fixed sun-hold attitude, so the task publishes its own shortest
 * arc trapezoid instead of depending on that leaf's composition.
 *
 * The published reference is q_ref = q_start (x) exp(axis * theta(t)), with
 * theta accelerated, coasted and decelerated from the profile's declared
 * accel/coast durations. The body rate reference is the same axis times
 * theta_dot. q_start is the determination at the command sample and q_target is
 * the mission target built from the filtered estimate, so the maneuver begins
 * exactly at the commanded instant.
 */
typedef struct AcTaskSlewState {
   int valid;
   double q_start[4];
   double q_target[4];
   double axis[3];
   double angle_rad;
   double accel_time_s;
   double coast_time_s;
   double peak_rate_rad_s;
   double acceleration_rad_s2;
   double elapsed_s;
} AcTaskSlewState;

static AcTaskSlewState TaskSlew;

static void ResetTaskSlew(void)
{
   memset(&TaskSlew, 0, sizeof(TaskSlew));
   TaskSlew.q_start[3] = 1.0;
   TaskSlew.q_target[3] = 1.0;
}

static int StepTaskSlew(AcFswContext *context)
{
   const gnc_attitude_guidance_params *params =
      &context->guidance_definition->params.attitude_maneuver;
   const double dt = context->measurements.sample_time_s;
   double inverse[4], error[4], delta[4], next[4];
   double vector_norm, theta, theta_dot, half;
   size_t i;
   int complete = 0;

   if (!isfinite(dt) || dt <= 0.0) return 0;
   if (!TaskSlew.valid) {
      if ((context->determination.valid_mask & GNC_FSW_ATTITUDE_VALID) == 0u ||
          !context->guidance_runtime.maneuver_target_valid)
         return 0;
      if (!AcFswNormalizeQuaternion(
             context->determination.navigation.q_bn_scalar_last,
             TaskSlew.q_start) ||
          !AcFswNormalizeQuaternion(
             context->guidance_runtime.maneuver_target_q_bn_scalar_last,
             TaskSlew.q_target))
         return 0;
      for (i = 0u; i < 3u; ++i) inverse[i] = -TaskSlew.q_start[i];
      inverse[3] = TaskSlew.q_start[3];
      AcFswQuaternionMultiply(inverse, TaskSlew.q_target, error);
      if (error[3] < 0.0)
         for (i = 0u; i < 4u; ++i) error[i] = -error[i];
      vector_norm = sqrt(error[0] * error[0] + error[1] * error[1] +
                         error[2] * error[2]);
      TaskSlew.angle_rad = 2.0 * atan2(vector_norm, error[3]);
      if (!isfinite(TaskSlew.angle_rad)) return 0;
      if (vector_norm > 1.0e-12) {
         for (i = 0u; i < 3u; ++i)
            TaskSlew.axis[i] = error[i] / vector_norm;
      }
      else {
         TaskSlew.axis[0] = 1.0;
         TaskSlew.axis[1] = 0.0;
         TaskSlew.axis[2] = 0.0;
      }
      TaskSlew.accel_time_s =
         isfinite(params->accel_time_s) && params->accel_time_s > 0.0 ?
            params->accel_time_s : 12.0;
      TaskSlew.coast_time_s =
         isfinite(params->coast_time_s) && params->coast_time_s >= 0.0 ?
            params->coast_time_s : 15.0;
      TaskSlew.peak_rate_rad_s = TaskSlew.angle_rad /
         (TaskSlew.accel_time_s + TaskSlew.coast_time_s);
      TaskSlew.acceleration_rad_s2 = TaskSlew.peak_rate_rad_s /
         TaskSlew.accel_time_s;
      TaskSlew.elapsed_s = 0.0;
      TaskSlew.valid = 1;
   }

   {
      const double ta = TaskSlew.accel_time_s;
      const double tc = TaskSlew.coast_time_s;
      const double a = TaskSlew.acceleration_rad_s2;
      const double rate = TaskSlew.peak_rate_rad_s;
      const double duration = 2.0 * ta + tc;
      const double t = TaskSlew.elapsed_s;
      if (t <= 0.0) {
         theta = 0.0;
         theta_dot = 0.0;
      }
      else if (t <= ta) {
         theta = 0.5 * a * t * t;
         theta_dot = a * t;
      }
      else if (t <= ta + tc) {
         theta = 0.5 * a * ta * ta + rate * (t - ta);
         theta_dot = rate;
      }
      else if (t <= duration) {
         const double td = t - ta - tc;
         theta = 0.5 * a * ta * ta + rate * tc + rate * td -
            0.5 * a * td * td;
         theta_dot = rate - a * td;
      }
      else {
         theta = TaskSlew.angle_rad;
         theta_dot = 0.0;
         complete = 1;
      }
      if (theta > TaskSlew.angle_rad) theta = TaskSlew.angle_rad;
      half = 0.5 * theta;
      for (i = 0u; i < 3u; ++i)
         delta[i] = TaskSlew.axis[i] * sin(half);
      delta[3] = cos(half);
      AcFswQuaternionMultiply(TaskSlew.q_start, delta, next);
      if (!AcFswNormalizeQuaternion(next, next)) return 0;
      context->guidance.valid_mask =
         GNC_FSW_ATTITUDE_VALID | GNC_FSW_RATE_VALID;
      memcpy(context->guidance.reference_q_bn_scalar_last, next,
             sizeof(context->guidance.reference_q_bn_scalar_last));
      for (i = 0u; i < 3u; ++i)
         context->guidance.reference_rate_b_rad_s[i] =
            TaskSlew.axis[i] * theta_dot;
      context->status.maneuver_command_active = complete ? 0 : 1;
      context->status.maneuver_reference_complete = complete;
      TaskSlew.elapsed_s += dt;
   }
   return 1;
}

static int AcGuidanceTaskExtension(AcFswContext *context)
{
   const gnc_vector_frame_guidance_params *limits;

   /* BEGIN AIGNC CORELIB TASK EXTENSION: task guidance composition
    *
    * Corelib provides guidance leaf algorithms, but not target schedules,
    * imaging profiles, multi-stage pointing plans, or task-specific reference
    * arbitration. Add that logic here after the built-in provider runs and
    * before the common reference validation. Populate context->guidance and
    * its valid_mask as needed. Return GNC_STATUS_OK on success.
    */
   if (context->guidance_definition == NULL) {
      ResetReferenceSlew();
      ResetTaskSlew();
      return GNC_STATUS_OK;
   }
   if (context->guidance_definition->provider ==
       GNC_POSE_GUIDANCE_ATTITUDE_MANEUVER) {
      ResetReferenceSlew();
      if (!StepTaskSlew(context)) return GNC_STATUS_OK;
      return GNC_STATUS_OK;
   }
   ResetTaskSlew();
   if (context->guidance_definition->provider !=
       GNC_POSE_GUIDANCE_VECTOR_FRAME) {
      ResetReferenceSlew();
      return GNC_STATUS_OK;
   }
   if ((context->guidance.valid_mask & GNC_FSW_ATTITUDE_VALID) == 0u) {
      ResetReferenceSlew();
      return GNC_STATUS_OK;
   }
   if (context->status.work_mode_id != ReferenceSlewModeId) {
      ResetReferenceSlew();
      ReferenceSlewModeId = context->status.work_mode_id;
   }
   limits = &context->guidance_definition->params.vector_frame;
   if (!isfinite(limits->maximum_reference_rate_rad_s) ||
       limits->maximum_reference_rate_rad_s <= 0.0 ||
       !isfinite(limits->maximum_reference_acceleration_rad_s2) ||
       limits->maximum_reference_acceleration_rad_s2 <= 0.0)
      return GNC_STATUS_OK;
   if (!LimitPublishedReference(context, limits->maximum_reference_rate_rad_s,
                                limits->maximum_reference_acceleration_rad_s2))
      return GNC_STATUS_BAD_ARGUMENT;
   /* END AIGNC CORELIB TASK EXTENSION: task guidance composition */
   return GNC_STATUS_OK;
}

int AcGuidance(AcFswContext *context)
{
   const AcGuidanceModeDefinition *definition;
   gnc_pose_guidance_params params;
   gnc_pose_guidance_provider provider;
   int rc;
   int maneuver_request_consumed = 1;

   if (context == NULL || context->guidance_definition == NULL) return -1;
   definition = context->guidance_definition;
   params = definition->params;
   /* Default scheduler calls all stages once per accepted platform sample.
    * A multirate task should adapt this point together with its scheduler. */
   if (isfinite(context->measurements.sample_time_s) &&
       context->measurements.sample_time_s > 0.0) {
      params.attitude_maneuver.sample_time_s = context->measurements.sample_time_s;
      params.target_track.sample_time_s = context->measurements.sample_time_s;
      params.vector_frame.sample_time_s = context->measurements.sample_time_s;
   }
   provider = definition->provider;
   memset(&context->guidance, 0, sizeof(context->guidance));
   if (!GuidanceActions(context)) {
      context->status.health_flags |= UINT64_C(1) << AC_MISSION_FAULT_EXECUTION;
      return 0;
   }
   if ((definition->flags & AC_GUIDANCE_FLAG_TASK_TEMPLATE) != 0u) {
      rc = AcGuidanceTaskTemplateStep(context);
      if (rc != GNC_STATUS_OK) return -1;
   }

   switch (provider) {
   case GNC_POSE_GUIDANCE_NONE:
      rc = GNC_STATUS_OK;
      break;
   case GNC_POSE_GUIDANCE_HOLD:
      rc = HoldGuidance(context) ? GNC_STATUS_OK : GNC_STATUS_BAD_ARGUMENT;
      break;
   case GNC_POSE_GUIDANCE_ATTITUDE_MANEUVER:
      if (context->guidance_request.replan_requested ||
          (!context->guidance_runtime.maneuver_target_valid &&
           context->guidance_request.target_attitude_valid)) {
         context->status.maneuver_reference_complete = 0;
         if (!PrepareManeuverTarget(context)) {
            rc = GNC_STATUS_BAD_ARGUMENT;
            break;
         }
      }
      if (!context->guidance_runtime.maneuver_target_valid ||
          (context->determination.valid_mask & GNC_FSW_ATTITUDE_VALID) == 0u) {
         maneuver_request_consumed = 0;
         rc = HoldGuidance(context) ? GNC_STATUS_OK : GNC_STATUS_BAD_ARGUMENT;
         context->status.health_flags |= UINT64_C(1) <<
            AC_MISSION_FAULT_EXECUTION;
      }
      else {
         gnc_attitude_guidance_input input;
         gnc_attitude_guidance_output output;
         memset(&input, 0, sizeof(input));
         memcpy(input.q_initial_bn,
                context->determination.navigation.q_bn_scalar_last,
                sizeof(input.q_initial_bn));
         memcpy(input.q_target_bn,
                context->guidance_runtime.maneuver_target_q_bn_scalar_last,
                sizeof(input.q_target_bn));
         input.replan_requested = context->guidance_replan_required ||
            context->guidance_request.replan_requested;
         AcTraceCall("Attitude_Guidance", "corelib", "gnc_attitude_guidance_step_command", 5);
         rc = gnc_attitude_guidance_step_command(
            &params.attitude_maneuver, &input,
            &context->attitude_guidance_state, &output);
         if (rc == GNC_STATUS_OK) {
            context->status.maneuver_command_active = 1;
            context->guidance.valid_mask =
               GNC_FSW_ATTITUDE_VALID | GNC_FSW_RATE_VALID;
            memcpy(context->guidance.reference_q_bn_scalar_last,
                   output.q_ref_bn,
                   sizeof(context->guidance.reference_q_bn_scalar_last));
            memcpy(context->guidance.reference_rate_b_rad_s,
                   output.w_ref_rad_s,
                   sizeof(context->guidance.reference_rate_b_rad_s));
            if (output.replan_accepted)
               context->status.maneuver_reference_complete = 0;
            if (output.maneuver_completed_event)
               context->status.maneuver_reference_complete = 1;
         }
      }
      break;
   case GNC_POSE_GUIDANCE_TARGET_TRACK:
      if ((context->relative_navigation.valid_mask &
           (GNC_FSW_TIME_VALID | GNC_FSW_EPHEMERIS_VALID)) !=
           (GNC_FSW_TIME_VALID | GNC_FSW_EPHEMERIS_VALID)) {
         rc = HoldGuidance(context) ? GNC_STATUS_OK : GNC_STATUS_BAD_ARGUMENT;
         context->status.health_flags |= UINT64_C(1) <<
            AC_MISSION_FAULT_EXECUTION;
      }
      else {
         gnc_target_track_guidance_input input;
         gnc_target_track_guidance_output output;
         memset(&input, 0, sizeof(input));
         input.sample_time_s = context->relative_navigation.sample_time_s;
         memcpy(input.relative_position_n_m,
                context->relative_navigation.relative_position_n_m,
                sizeof(input.relative_position_n_m));
         AcTraceCall("TargetTrackGuidance", "corelib", "gnc_target_track_guidance_step", 5);
         rc = gnc_target_track_guidance_step(
            &input, &params.target_track,
            &context->target_track_guidance_state, &output);
         if (rc == GNC_STATUS_OK) {
            context->guidance.valid_mask =
               GNC_FSW_ATTITUDE_VALID | GNC_FSW_RATE_VALID;
            memcpy(context->guidance.reference_q_bn_scalar_last,
                   output.target_q_i2_scalar_last,
                   sizeof(context->guidance.reference_q_bn_scalar_last));
            memcpy(context->guidance.reference_rate_b_rad_s,
                   output.target_rate_i2_rad_s,
                   sizeof(context->guidance.reference_rate_b_rad_s));
         }
      }
      break;
   case GNC_POSE_GUIDANCE_DIRECT:
      if (!context->guidance_request.direct_guidance_valid ||
          (context->guidance_request.direct_guidance.valid_mask &
           GNC_FSW_ATTITUDE_VALID) == 0u ||
          !ValidQuaternion(context->guidance_request.direct_guidance.
                           reference_q_bn_scalar_last)) {
         rc = HoldGuidance(context) ? GNC_STATUS_OK : GNC_STATUS_BAD_ARGUMENT;
         context->status.health_flags |= UINT64_C(1) <<
            AC_MISSION_FAULT_EXECUTION;
      }
      else {
         context->guidance = context->guidance_request.direct_guidance;
         rc = GNC_STATUS_OK;
      }
      break;
   case GNC_POSE_GUIDANCE_VECTOR_FRAME:
   {
      gnc_vector_frame_guidance_input input;
      if (!GenerateVectorFrameInput(context, &input))
         rc = GNC_STATUS_BAD_ARGUMENT;
      else {
         gnc_vector_frame_guidance_output output;
         AcTraceCall("VectorFrameGuidance", "corelib", "gnc_vector_frame_guidance_step", 5);
         rc = gnc_vector_frame_guidance_step(
            &input,
            &params.vector_frame,
            &context->vector_frame_guidance_state, &output);
         if (rc == GNC_STATUS_OK) {
            context->guidance.valid_mask =
               GNC_FSW_ATTITUDE_VALID | GNC_FSW_RATE_VALID;
            memcpy(context->guidance.reference_q_bn_scalar_last,
                   output.reference_q_bn_scalar_last,
                   sizeof(context->guidance.reference_q_bn_scalar_last));
            memcpy(context->guidance.reference_rate_b_rad_s,
                   output.reference_rate_b_rad_s,
                   sizeof(context->guidance.reference_rate_b_rad_s));
         }
      }
      break;
   }
   default:
      rc = GNC_STATUS_BAD_ARGUMENT;
      break;
   }
   if (rc == GNC_STATUS_OK)
      rc = AcGuidanceTaskExtension(context);
   if (rc == GNC_STATUS_OK &&
       !AcFswNormalizeQuaternion(context->guidance.reference_q_bn_scalar_last,
                                context->guidance.reference_q_bn_scalar_last) &&
       (context->guidance.valid_mask & GNC_FSW_ATTITUDE_VALID) != 0u)
      rc = GNC_STATUS_BAD_ARGUMENT;
   if (rc == GNC_STATUS_OK &&
       !AcFswFiniteVector(context->guidance.reference_rate_b_rad_s, 3u) &&
       (context->guidance.valid_mask & GNC_FSW_RATE_VALID) != 0u)
      rc = GNC_STATUS_BAD_ARGUMENT;
   if (rc != GNC_STATUS_OK) {
      context->status.health_flags |= UINT64_C(1) <<
         AC_MISSION_FAULT_EXECUTION;
      memset(&context->guidance, 0, sizeof(context->guidance));
   }
   if (rc == GNC_STATUS_OK && maneuver_request_consumed) {
      context->guidance_replan_required = 0;
      context->guidance_request.replan_requested = 0;
   }
   return 0;
}
