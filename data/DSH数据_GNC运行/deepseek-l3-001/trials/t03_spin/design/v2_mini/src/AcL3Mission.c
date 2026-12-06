#include "AcL3Mission.h"

#include "AcFswMath.h"

#include <math.h>
#include <string.h>

#define L3_HISTORY_SAMPLES 800u
#define L3_SLEW_COMMAND_S 6000.0
#define L3_INERTIAL_EARLIEST_S 6100.0
#define L3_SQRT3 0.57735026918962576451
#define L3_HALF_SLEW_RAD 0.39269908169872415481
#define L3_TWO_PI 6.28318530717958647692
#define L3_RAD_TO_DEG 57.2957795130823208768

typedef struct AcL3MissionState {
   int initialized;
   double history[L3_HISTORY_SAMPLES][4];
   unsigned int history_head;
   unsigned int history_count;
   double last_history_q[4];
   int last_history_valid;
   int target_committed;
   double target_q_bn[4];
} AcL3MissionState;

static AcL3MissionState L3;

static void SetCondition(AcFswContext *context, unsigned int bit, int active)
{
   const uint64_t mask = UINT64_C(1) << bit;
   if (active)
      context->status.condition_flags |= mask;
   else
      context->status.condition_flags &= ~mask;
}

static double MaximumAxisRateDeg(const double rate_b_rad_s[3])
{
   double maximum = 0.0;
   size_t i;
   if (!AcFswFiniteVector(rate_b_rad_s, 3u)) return 1.0e9;
   for (i = 0u; i < 3u; ++i)
      maximum = fmax(maximum, fabs(rate_b_rad_s[i]));
   return maximum * L3_RAD_TO_DEG;
}

static double Dot4(const double left[4], const double right[4])
{
   return left[0] * right[0] + left[1] * right[1] +
      left[2] * right[2] + left[3] * right[3];
}

static void ResetHistory(void)
{
   L3.history_head = 0u;
   L3.history_count = 0u;
   L3.last_history_valid = 0;
}

static void PushAttitude(const double q_bn[4])
{
   double normalized[4];
   unsigned int index;

   if (!AcFswNormalizeQuaternion(q_bn, normalized)) return;
   if (L3.last_history_valid &&
       Dot4(L3.last_history_q, normalized) < 0.0) {
      size_t i;
      for (i = 0u; i < 4u; ++i) normalized[i] = -normalized[i];
   }
   memcpy(L3.last_history_q, normalized, sizeof(L3.last_history_q));
   L3.last_history_valid = 1;
   index = L3.history_head;
   memcpy(L3.history[index], normalized, sizeof(normalized));
   L3.history_head = (L3.history_head + 1u) % L3_HISTORY_SAMPLES;
   if (L3.history_count < L3_HISTORY_SAMPLES) ++L3.history_count;
}

/* Least-squares line through the recent attitude history, evaluated at the
 * most recent sample. The hold attitude is nearly stationary, so this removes
 * most of the per-sample star-tracker noise from the commanded target without
 * introducing the lag of a one-sided low-pass filter. */
static int FittedAttitude(double q_bn[4])
{
   double mean_q[4] = {0.0, 0.0, 0.0, 0.0};
   double slope_q[4] = {0.0, 0.0, 0.0, 0.0};
   double mean_index;
   double sxx = 0.0;
   unsigned int count = L3.history_count;
   unsigned int start;
   unsigned int i;
   size_t axis;

   if (count < 8u) {
      if (L3.last_history_valid) {
         memcpy(q_bn, L3.last_history_q, sizeof(L3.last_history_q));
         return 1;
      }
      return 0;
   }
   mean_index = 0.5 * (double)(count - 1u);
   start = (L3.history_head + L3_HISTORY_SAMPLES - count) %
      L3_HISTORY_SAMPLES;
   for (i = 0u; i < count; ++i) {
      const double *q = L3.history[(start + i) % L3_HISTORY_SAMPLES];
      const double dj = (double)i - mean_index;
      sxx += dj * dj;
      for (axis = 0u; axis < 4u; ++axis) mean_q[axis] += q[axis];
   }
   if (!(sxx > 0.0)) return 0;
   for (axis = 0u; axis < 4u; ++axis) mean_q[axis] /= (double)count;
   for (i = 0u; i < count; ++i) {
      const double *q = L3.history[(start + i) % L3_HISTORY_SAMPLES];
      const double dj = (double)i - mean_index;
      for (axis = 0u; axis < 4u; ++axis)
         slope_q[axis] += dj * (q[axis] - mean_q[axis]);
   }
   for (axis = 0u; axis < 4u; ++axis)
      q_bn[axis] = mean_q[axis] + slope_q[axis] * mean_index / sxx;
   return AcFswNormalizeQuaternion(q_bn, q_bn);
}

static int SpinupReady(const AcFswContext *context)
{
   double net_momentum_b[3] = {0.0, 0.0, 0.0};
   size_t i;

   if (context->wheel_count != 4u ||
       (context->measurements.valid_mask & GNC_FSW_WHEEL_FEEDBACK_VALID) == 0u)
      return 0;
   for (i = 0u; i < 4u; ++i) {
      const double speed_rpm = context->wheel_feedback[i].speed_rpm;
      if (!isfinite(speed_rpm) || fabs(fabs(speed_rpm) - 200.0) > 5.0) return 0;
      if (!isfinite(context->wheel_feedback[i].momentum_nms)) return 0;
      net_momentum_b[0] += context->wheel_feedback[i].axis_b_unit[0] *
         context->wheel_feedback[i].momentum_nms;
      net_momentum_b[1] += context->wheel_feedback[i].axis_b_unit[1] *
         context->wheel_feedback[i].momentum_nms;
      net_momentum_b[2] += context->wheel_feedback[i].axis_b_unit[2] *
         context->wheel_feedback[i].momentum_nms;
   }
   return sqrt(AcFswDot3(net_momentum_b, net_momentum_b)) < 0.0015;
}

static int SunReady(const AcFswContext *context)
{
   double q_bn[4];
   double sun_b[3];
   double error_deg;
   double rate_deg_s;

   if ((context->navigation.valid_mask &
        (GNC_FSW_ATTITUDE_VALID | GNC_FSW_RATE_VALID)) !=
       (GNC_FSW_ATTITUDE_VALID | GNC_FSW_RATE_VALID) ||
       (context->environment.valid_mask & GNC_FSW_SUN_VECTOR_N_VALID) == 0u)
      return 0;
   if (!AcFswNormalizeQuaternion(
          context->navigation.q_bn_scalar_last, q_bn) ||
       !AcFswRotateNToB(q_bn, context->environment.sun_vector_n_unit, sun_b) ||
       !AcFswNormalize3(sun_b, sun_b))
      return 0;
   error_deg = acos(AcFswClamp(sun_b[2], -1.0, 1.0)) * L3_RAD_TO_DEG;
   rate_deg_s = MaximumAxisRateDeg(context->navigation.omega_bn_b_rad_s);
   return error_deg <= 0.8 && rate_deg_s <= 0.05;
}

static void BuildSlewTarget(AcFswContext *context)
{
   double base[4];
   double relative[4];
   double target[4];
   size_t i;

   if (L3.target_committed) return;
   if (!FittedAttitude(base)) {
      if ((context->navigation.valid_mask & GNC_FSW_ATTITUDE_VALID) == 0u ||
          !AcFswNormalizeQuaternion(
             context->navigation.q_bn_scalar_last, base))
         return;
   }
   for (i = 0u; i < 3u; ++i)
      relative[i] = L3_SQRT3 * sin(L3_HALF_SLEW_RAD);
   relative[3] = cos(L3_HALF_SLEW_RAD);
   AcFswQuaternionMultiply(base, relative, target);
   if (!AcFswNormalizeQuaternion(target, target)) return;
   memcpy(L3.target_q_bn, target, sizeof(L3.target_q_bn));
   memcpy(context->guidance_request.target_q_bn_scalar_last, target,
          sizeof(context->guidance_request.target_q_bn_scalar_last));
   context->guidance_request.target_attitude_valid = 1;
   context->guidance_request.replan_requested = 1;
   context->guidance_replan_required = 1;
   L3.target_committed = 1;
}

static int InertialReady(const AcFswContext *context)
{
   double q_bn[4];
   double error_rad;
   double error_deg;
   double rate_deg_s;

   if (!L3.target_committed ||
       !context->status.maneuver_reference_complete)
      return 0;
   if ((context->navigation.valid_mask &
        (GNC_FSW_ATTITUDE_VALID | GNC_FSW_RATE_VALID)) !=
       (GNC_FSW_ATTITUDE_VALID | GNC_FSW_RATE_VALID))
      return 0;
   if (!AcFswNormalizeQuaternion(
          context->navigation.q_bn_scalar_last, q_bn) ||
       !AcFswPrincipalQuaternionError(q_bn, L3.target_q_bn, &error_rad))
      return 0;
   error_deg = error_rad * L3_RAD_TO_DEG;
   rate_deg_s = MaximumAxisRateDeg(context->navigation.omega_bn_b_rad_s);
   return error_deg <= 0.003 && rate_deg_s <= 0.003;
}

static void PublishSunFrameRequest(AcFswContext *context)
{
   const uint32_t mode = context->status.work_mode_id;
   double sun_n[3];
   double secondary[3];

   if ((mode == 3u || mode == 4u) &&
       (context->environment.valid_mask & GNC_FSW_SUN_VECTOR_N_VALID) != 0u &&
       AcFswNormalize3(context->environment.sun_vector_n_unit, sun_n)) {
      /* +Z tracks the Sun and +Y is the horizontal direction perpendicular to
       * the Sun line, so +Y stays exactly in the inertial XOY plane. */
      secondary[0] = sun_n[1];
      secondary[1] = -sun_n[0];
      secondary[2] = 0.0;
      if (AcFswNormalize3(secondary, secondary)) {
         memcpy(context->guidance_request.vector_frame.primary_reference_n,
                sun_n,
                sizeof(context->guidance_request.vector_frame.primary_reference_n));
         memcpy(context->guidance_request.vector_frame.secondary_reference_n,
                secondary,
                sizeof(context->guidance_request.vector_frame.secondary_reference_n));
         context->guidance_request.vector_frame_valid = 1;
         return;
      }
   }
   context->guidance_request.vector_frame_valid = 0;
}

void AcL3MissionInit(AcFswContext *context)
{
   (void)context;
   memset(&L3, 0, sizeof(L3));
   L3.initialized = 1;
}

int AcL3MissionMissionMode(AcFswContext *context)
{
   double sample_time_s;
   double time_s;
   double navigation_sample_s;
   uint32_t mode;
   int navigation_valid;

   if (context == NULL) return -1;
   if (!L3.initialized) AcL3MissionInit(context);
   sample_time_s = context->measurements.sample_time_s;
   if (!isfinite(sample_time_s) || sample_time_s <= 0.0)
      sample_time_s = context->platform.sample_time_s;
   if (!isfinite(sample_time_s) || sample_time_s <= 0.0) return 0;
   mode = context->status.work_mode_id;
   time_s = (double)context->status.cycle_index * sample_time_s;
   navigation_sample_s = time_s - sample_time_s;
   navigation_valid =
      (context->navigation.valid_mask & GNC_FSW_ATTITUDE_VALID) != 0u;

   /* Keep the recent estimated attitude for the commanded-target fit. The
    * sample stored at control time t is the previous completed determination,
    * so at 6000+dt this history owns the 6000.0 estimate exactly. */
   if (navigation_valid &&
       (mode == 4u ||
        (mode == 5u && !L3.target_committed &&
         navigation_sample_s <= L3_SLEW_COMMAND_S + 1.0e-9)))
      PushAttitude(context->navigation.q_bn_scalar_last);

   SetCondition(context, 10u, mode == 2u && SpinupReady(context));
   SetCondition(context, 12u, mode == 3u && SunReady(context));
   SetCondition(context, 11u,
      mode == 4u && time_s >= L3_SLEW_COMMAND_S - 1.0e-9);

   if (mode == 5u && !L3.target_committed &&
       time_s >= L3_SLEW_COMMAND_S + sample_time_s - 1.0e-9)
      BuildSlewTarget(context);
   SetCondition(context, 13u,
      mode == 5u && time_s >= L3_INERTIAL_EARLIEST_S - 1.0e-9 &&
      InertialReady(context));

   PublishSunFrameRequest(context);
   return 0;
}

int AcL3MissionWorkMode(AcFswContext *context)
{
   if (context == NULL) return -1;
   if (!L3.initialized) AcL3MissionInit(context);
   if (context->status.work_mode_entered) {
      if (context->status.work_mode_id == 4u) {
         ResetHistory();
      }
      else if (context->status.work_mode_id == 7u) {
         const double *target = NULL;
         if (context->guidance_runtime.maneuver_target_valid)
            target = context->guidance_runtime.maneuver_target_q_bn_scalar_last;
         else if (L3.target_committed)
            target = L3.target_q_bn;
         if (target != NULL &&
             AcFswNormalizeQuaternion(
                target, context->guidance_runtime.held_q_bn_scalar_last)) {
            context->guidance_runtime.held_attitude_valid = 1;
         }
      }
   }
   return 0;
}
