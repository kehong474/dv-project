#include "AcFswManager.h"

#include "AcFswMath.h"
#include "AcExecutionTrace.h"
#include "AcFswStages.h"
#include "AcDeterminationPolicy.h"
#include "AcGncExtension.h"
#include "AcModeTables.h"

#include <math.h>
#include <string.h>

static AcFswContext AcContext;

static int PlatformConfigValid(const AcFswPlatformConfig *platform)
{
   if (platform == NULL || !isfinite(platform->sample_time_s) ||
       platform->sample_time_s <= 0.0 ||
       platform->wheel_count > AC_FSW_MAX_WHEELS ||
       platform->magnetorquer_count > AC_FSW_MAX_MAGNETORQUERS ||
       platform->thruster_count > AC_FSW_MAX_THRUSTERS)
      return 0;
   return 1;
}

static int ConfigValid(const AcFswConfig *config)
{
   return config != NULL &&
      isfinite(config->star_tracker_variance_rad2) &&
      config->star_tracker_variance_rad2 > 0.0 &&
      isfinite(config->attitude_loss_timeout_s) &&
      config->attitude_loss_timeout_s > 0.0 &&
      config->initial_work_mode_id != AC_FSW_INVALID_MODE_ID &&
      config->safe_work_mode_id != AC_FSW_INVALID_MODE_ID &&
      AcTaskPolicyValidate(
         config->mission_policy ? config->mission_policy : AcMissionPolicyDefault(),
         config->maneuver_policy ? config->maneuver_policy : AcManeuverPolicyDefault());
}

static void InitializeStateMachines(AcFswContext *context)
{
   AcWorkModeManagerInit(&context->work_state);
   AcDeterminationPolicyInit(&context->determination_state);
   AcControlLawManagerInit(&context->control_state);
   AcMomentumUnloadManagerInit(&context->momentum_unload_state);
   gnc_attitude_guidance_init(&context->attitude_guidance_state);
   gnc_target_track_guidance_init(&context->target_track_guidance_state);
   gnc_vector_frame_guidance_init(&context->vector_frame_guidance_state);
   AcMagneticCycleManagerInit(&context->magnetic_state);
}

const AcFswConfig *AcFswDefaultConfig(void)
{
   return AcModeTableDefaultConfig();
}

void AcFswContextZeroCommand(AcFswContext *context)
{
   if (context == NULL) return;
   memset(&context->final_command, 0, sizeof(context->final_command));
}

void AcFswContextRaiseFault(AcFswContext *context, AcFswFault fault,
                            int last_stage, int core_status, int fatal)
{
   if (context == NULL) return;
   context->status.fault = fault;
   context->status.last_stage = last_stage;
   context->status.core_status = core_status;
   context->status.health_flags |= UINT64_C(1) <<
      AC_MISSION_FAULT_EXECUTION;
   if (fatal) {
      AcFswContextZeroCommand(context);
      context->status.execution_state = AC_FSW_EXECUTION_HALTED;
   }
}

int AcFswManagerInit(const AcFswConfig *config,
                     const AcFswPlatformConfig *platform)
{
   AcFswContext *context = &AcContext;
   const AcWorkModeDefinition *initial;
   const AcWorkModeDefinition *safe;

   if (!ConfigValid(config) || !PlatformConfigValid(platform))
      return -1;
   memset(context, 0, sizeof(*context));
   context->task_metric_count =
      AC_TASK_TELEMETRY_SIGNAL_COUNT <= AC_FSW_MAX_TASK_METRICS
      ? AC_TASK_TELEMETRY_SIGNAL_COUNT : AC_FSW_MAX_TASK_METRICS;
   context->config = *config;
   if (!context->config.mission_policy)
      context->config.mission_policy = AcMissionPolicyDefault();
   if (!context->config.maneuver_policy)
      context->config.maneuver_policy = AcManeuverPolicyDefault();
   context->platform = *platform;
   context->status.initialized = 1;
   context->status.execution_state = AC_FSW_EXECUTION_RUNNING;
   context->status.fault = AC_FSW_FAULT_NONE;
   context->status.initial_work_mode_id = config->initial_work_mode_id;
   context->status.safe_work_mode_id = config->safe_work_mode_id;
   context->status.requested_work_mode_id = config->initial_work_mode_id;
   context->status.work_mode_id = config->initial_work_mode_id;
   context->status.previous_work_mode_id = config->initial_work_mode_id;
   context->status.slew_destination_mode_id = AC_FSW_INVALID_MODE_ID;
   InitializeStateMachines(context);
   if (AcModeTablesValidate() != 0) {
      AcFswContextRaiseFault(context, AC_FSW_FAULT_CONFIGURATION,
                             (int)AC_FSW_FAULT_CONFIGURATION, -1, 1);
      return -1;
   }
   initial = AcModeTableFindWorkMode(config->initial_work_mode_id);
   safe = AcModeTableFindWorkMode(config->safe_work_mode_id);
   if (initial == NULL || safe == NULL) {
      AcFswContextRaiseFault(context, AC_FSW_FAULT_CONFIGURATION,
                             (int)AC_FSW_FAULT_CONFIGURATION, -1, 1);
      return -1;
   }
   if (AcFswWorkModeActivate(context) != 0) {
      AcFswContextRaiseFault(context, AC_FSW_FAULT_CONFIGURATION,
                             (int)AC_FSW_FAULT_CONFIGURATION, -1, 1);
      return -1;
   }
   if (AcGncExtensionInit(context) != 0) {
      AcFswContextRaiseFault(context, AC_FSW_FAULT_CONFIGURATION,
                             (int)AC_FSW_FAULT_CONFIGURATION, -1, 1);
      return -1;
   }
   return 0;
}

int AcFswManagerSetSample(const AcFswPlatformSample *sample)
{
   AcFswContext *context = &AcContext;

   if (!context->status.initialized) return -1;
   context->sample_pending = 0;
   AcTraceBegin(context->status.cycle_index);
   if (sample == NULL ||
       sample->spacecraft_id != context->platform.spacecraft_id ||
       sample->wheel_count > context->platform.wheel_count ||
       sample->thruster_count > context->platform.thruster_count ||
       sample->star_tracker_count > AC_FSW_MAX_STAR_TRACKERS ||
       !isfinite(sample->sample_time_s) || sample->sample_time_s <= 0.0 ||
       !isfinite(sample->time_j2000_s) ||
       fabs(sample->sample_time_s - context->platform.sample_time_s) >
          1e-9 * context->platform.sample_time_s ||
       (context->sample_time_initialized &&
        sample->time_j2000_s <= context->sample.time_j2000_s)) {
      AcFswContextZeroCommand(context);
      AcFswContextRaiseFault(context, AC_FSW_FAULT_SENSOR_INPUT, 1, -1, 0);
      (void)AcTelemetryPublish(context);
      return -1;
   }
   context->sample = *sample;
   context->sample_pending = 1;
   context->sample_time_initialized = 1;
   if (context->status.fault == AC_FSW_FAULT_SENSOR_INPUT &&
       context->status.execution_state == AC_FSW_EXECUTION_RUNNING)
      context->status.fault = AC_FSW_FAULT_NONE;
   return 0;
}

int AcFswManagerStep(void)
{
   AcFswContext *context = &AcContext;
   int rc;
   int stage;

   if (!context->status.initialized) return -1;
   if (!context->sample_pending) {
      AcFswContextZeroCommand(context);
      (void)AcTelemetryPublish(context);
      return -1;
   }
   context->sample_pending = 0;
   if (context->status.execution_state == AC_FSW_EXECUTION_HALTED) {
      (void)AcTelemetryPublish(context);
      return -1;
   }

   context->status.work_mode_transitioned = 0;
   context->status.work_mode_entered = 0;
   context->status.command_rejected = 0;
   context->status.rejected_command = 0;
   context->status.core_status = 0;
   context->status.last_stage = 0;
   AcFswContextZeroCommand(context);

   stage = 1;
   rc = AcSensorIngest(context);
   if (rc != 0) {
      AcFswContextRaiseFault(context, AC_FSW_FAULT_SENSOR_INPUT,
                             stage, rc, 1);
      (void)AcTelemetryPublish(context);
      return -1;
   }
   stage = 2;
   rc = AcMissionMode(context);
   if (rc != 0) {
      AcFswContextRaiseFault(context, AC_FSW_FAULT_MISSION_MODE,
                             stage, rc, 1);
      (void)AcTelemetryPublish(context);
      return -1;
   }
   stage = 3;
   rc = AcWorkMode(context);
   if (rc != 0) {
      AcFswContextRaiseFault(context, AC_FSW_FAULT_WORK_MODE,
                             stage, rc, 1);
      (void)AcTelemetryPublish(context);
      return -1;
   }
   stage = 4;
   rc = AcDetermination(context);
   if (rc != 0) {
      AcFswContextRaiseFault(context, AC_FSW_FAULT_DETERMINATION,
                             stage, rc, 1);
      (void)AcTelemetryPublish(context);
      return -1;
   }
   stage = 5;
   rc = AcGuidance(context);
   if (rc != 0) {
      AcFswContextRaiseFault(context, AC_FSW_FAULT_GUIDANCE,
                             stage, rc, 1);
      (void)AcTelemetryPublish(context);
      return -1;
   }
   stage = 6;
   AcTraceAccept(5);
   rc = AcControlMode(context);
   if (rc != 0) {
      AcFswContextRaiseFault(context, AC_FSW_FAULT_CONTROL_MODE,
                             stage, rc, 1);
      (void)AcTelemetryPublish(context);
      return -1;
   }
   stage = 7;
   rc = AcControlCalc(context);
   if (rc != 0) {
      AcFswContextRaiseFault(context, AC_FSW_FAULT_CONTROL,
                             stage, rc, 1);
      (void)AcTelemetryPublish(context);
      return -1;
   }
   stage = 8;
   AcTraceAccept(7);
   rc = AcActuatorAllocate(context);
   if (rc != 0) {
      AcFswContextRaiseFault(context, AC_FSW_FAULT_ACTUATOR_ALLOCATION,
                             stage, rc, 1);
      (void)AcTelemetryPublish(context);
      return -1;
   }
   stage = 9;
   rc = AcActuatorCommit(context);
   if (rc != 0) {
      AcFswContextRaiseFault(context, AC_FSW_FAULT_ACTUATOR_COMMIT,
                             stage, rc, 1);
      (void)AcTelemetryPublish(context);
      return -1;
   }
   stage = 10;
   rc = AcTelemetryPublish(context);
   if (rc != 0) {
      AcFswContextRaiseFault(context, AC_FSW_FAULT_TELEMETRY,
                             stage, rc, 1);
      return -1;
   }
   context->status.cycle_index++;
   AcTraceEnd(1);
   return 0;
}

int AcFswManagerSetRequestedMode(long requested_mode)
{
   AcFswContext *context = &AcContext;

   if (requested_mode <= 0)
      return -1;
   if (!context->status.initialized) return -1;
   if (AcModeTableFindWorkMode((uint32_t)requested_mode) == NULL) {
      context->status.command_rejected = 1;
      context->status.rejected_command = requested_mode;
      return -1;
   }
   context->status.requested_work_mode_id = (uint32_t)requested_mode;
   return 0;
}

int AcFswManagerSetMomentumUnloadRequest(int enabled, int force)
{
   AcFswContext *context = &AcContext;

   if ((enabled != 0 && enabled != 1) || (force != 0 && force != 1))
      return -1;
   if (!context->status.initialized) return -1;
   context->momentum_unload_enable_command = enabled;
   context->momentum_unload_force_command = enabled ? force : 0;
   return 0;
}

int AcFswManagerSetPredicate(unsigned int bit, int active)
{
   AcFswContext *context = &AcContext;
   uint64_t mask;

   if (bit >= 64u ||
       (active != 0 && active != 1))
      return -1;
   if (!context->status.initialized) return -1;
   mask = UINT64_C(1) << bit;
   if (active) context->mode_inputs.predicate_flags |= mask;
   else context->mode_inputs.predicate_flags &= ~mask;
   return 0;
}

int AcFswManagerSetSignal(unsigned int index, double value, int valid)
{
   AcFswContext *context = &AcContext;
   uint64_t mask;

   if (index >= AC_FSW_MAX_SIGNALS || !isfinite(value) ||
       (valid != 0 && valid != 1))
      return -1;
   if (!context->status.initialized) return -1;
   mask = UINT64_C(1) << index;
   context->mode_inputs.signal_values[index] = valid ? value : 0.0;
   if (valid) context->mode_inputs.signal_valid_flags |= mask;
   else context->mode_inputs.signal_valid_flags &= ~mask;
   return 0;
}

int AcFswManagerRequestManeuver(const double axis_reference_unit[3],
                                double angle_deg)
{
   AcFswContext *context = &AcContext;
   double axis[3];
   double half_angle;
   double relative[4];
   double target[4];
   double norm;
   size_t i;

   if (axis_reference_unit == NULL || !isfinite(angle_deg) ||
       fabs(angle_deg) > 180.0)
      return -1;
   if (!context->status.initialized) return -1;
   if (!AcFswNormalize3(axis_reference_unit, axis)) return -1;
   norm = sqrt(AcFswDot3(axis, axis));
   if (!isfinite(norm) || norm <= 1.0e-12) return -1;
   if ((context->determination.valid_mask & GNC_FSW_ATTITUDE_VALID) == 0u)
      return -1;
   half_angle = 0.5 * angle_deg * 3.14159265358979323846 / 180.0;
   for (i = 0u; i < 3u; ++i)
      relative[i] = axis[i] * sin(half_angle);
   relative[3] = cos(half_angle);
   AcFswQuaternionMultiply(
      context->determination.navigation.q_bn_scalar_last, relative, target);
   if (!AcFswNormalizeQuaternion(target, target)) return -1;
   memcpy(context->guidance_request.target_q_bn_scalar_last, target,
          sizeof(context->guidance_request.target_q_bn_scalar_last));
   context->guidance_request.target_attitude_valid = 1;
   context->guidance_request.replan_requested = 1;
   context->guidance_runtime.maneuver_target_valid = 0;
   context->status.maneuver_command_active = 1;
   context->status.maneuver_reference_complete = 0;
   return 0;
}

int AcFswManagerGetStatus(AcFswStatus *status)
{
   AcFswContext *context = &AcContext;

   if (status == NULL) return -1;
   if (!context->status.initialized) return -1;
   *status = context->status;
   return 0;
}

int AcFswManagerGetTelemetry(AcFswTelemetry *telemetry)
{
   AcFswContext *context = &AcContext;

   if (telemetry == NULL) return -1;
   if (!context->telemetry.valid) return -1;
   *telemetry = context->telemetry;
   return 0;
}

int AcFswManagerGetFinalCommand(AcActuatorCommand *command)
{
   AcFswContext *context = &AcContext;

   if (command == NULL) return -1;
   if (!context->status.initialized) return -1;
   *command = context->final_command;
   return 0;
}
