#include "AcFswStages.h"

#include "AcFswMath.h"
#include "AcGncExtension.h"

#include <math.h>
#include <string.h>

static void MarkHealth(AcFswContext *context, uint64_t flag)
{
   if (context != NULL) context->status.health_flags |= flag;
}

int AcSensorIngest(AcFswContext *context)
{
   const AcFswPlatformSample *sample;
   gnc_fsw_measurement_set *measurements;
   gnc_fsw_environment_state *environment;
   size_t i;
   size_t count;
   gnc_magnetic_control_base_params magnetic_params;
   int magnetic_sample_allowed;

   if (context == NULL) return -1;
   sample = &context->sample;
   measurements = &context->measurements;
   environment = &context->environment;
   if (!isfinite(sample->sample_time_s) || sample->sample_time_s <= 0.0 ||
       !isfinite(sample->time_j2000_s) ||
       sample->wheel_count > AC_FSW_MAX_WHEELS ||
       sample->thruster_count > AC_FSW_MAX_THRUSTERS ||
       sample->star_tracker_count > AC_FSW_MAX_STAR_TRACKERS)
      return -1;

   memset(&magnetic_params, 0, sizeof(magnetic_params));
   magnetic_params.control_period_s = sample->sample_time_s;
   memcpy(magnetic_params.maximum_dipole_b_a_m2,
          context->platform.maximum_dipole_b_a_m2,
          sizeof(magnetic_params.maximum_dipole_b_a_m2));
   magnetic_sample_allowed = AcMagneticCycleManagerMagnetometerAllowed(
      &context->magnetic_state, &magnetic_params, context->status.cycle_index);

   memset(measurements, 0, sizeof(*measurements));
   memset(environment, 0, sizeof(*environment));
   measurements->spacecraft_id = sample->spacecraft_id;
   measurements->sample_time_s = sample->sample_time_s;
   measurements->time_j2000_s = sample->time_j2000_s;
   measurements->valid_mask = GNC_FSW_TIME_VALID;
   measurements->time_meta.valid = 1;
   measurements->time_meta.source = 1u;
   measurements->time_meta.sample_time_j2000_s = sample->time_j2000_s;
   environment->time_j2000_s = sample->time_j2000_s;
   environment->valid_mask = GNC_FSW_TIME_VALID;

   if (AcFswFiniteVector(sample->gyro_rate_b_rad_s, 3u)) {
      memcpy(measurements->gyro_rate_b_rad_s, sample->gyro_rate_b_rad_s,
             sizeof(measurements->gyro_rate_b_rad_s));
      if (sample->gyro_valid) {
         measurements->gyro_meta.valid = 1;
         measurements->gyro_meta.source = 1u;
         measurements->gyro_meta.sample_time_j2000_s = sample->time_j2000_s;
         measurements->valid_mask |= GNC_FSW_GYRO_VALID | GNC_FSW_RATE_VALID;
      }
      else {
         MarkHealth(context, UINT64_C(1) << AC_MISSION_FAULT_SENSOR_LOSS);
      }
   }
   else {
      MarkHealth(context, UINT64_C(1) << AC_MISSION_FAULT_SENSOR_LOSS);
   }

   if (magnetic_sample_allowed &&
       AcFswFiniteVector(sample->magnetic_field_b_t, 3u)) {
      memcpy(measurements->magnetic_field_b_t, sample->magnetic_field_b_t,
             sizeof(measurements->magnetic_field_b_t));
      if (sample->magnetic_field_valid) {
         measurements->magnetic_field_b_meta.valid = 1;
         measurements->magnetic_field_b_meta.source = 1u;
         measurements->magnetic_field_b_meta.sample_time_j2000_s =
            sample->time_j2000_s;
         measurements->valid_mask |= GNC_FSW_MAGNETIC_FIELD_B_VALID;
         if (context->magnetic_derivative_previous_valid &&
             sample->time_j2000_s >
                context->magnetic_derivative_previous_time_j2000_s) {
            const double elapsed =
               sample->time_j2000_s -
               context->magnetic_derivative_previous_time_j2000_s;
            for (i = 0u; i < 3u; ++i)
               measurements->magnetic_field_derivative_b_t_s[i] =
                  (sample->magnetic_field_b_t[i] -
                   context->magnetic_derivative_previous_field_b_t[i]) /
                  elapsed;
            if (AcFswFiniteVector(
                   measurements->magnetic_field_derivative_b_t_s, 3u)) {
               measurements->magnetic_field_derivative_b_meta.valid = 1;
               measurements->magnetic_field_derivative_b_meta.source = 1u;
               measurements->magnetic_field_derivative_b_meta.
                  sample_time_j2000_s = sample->time_j2000_s;
               measurements->valid_mask |=
                  GNC_FSW_MAGNETIC_FIELD_DERIVATIVE_B_VALID;
            }
         }
         memcpy(context->magnetic_derivative_previous_field_b_t,
                sample->magnetic_field_b_t,
                sizeof(context->magnetic_derivative_previous_field_b_t));
         context->magnetic_derivative_previous_time_j2000_s =
            sample->time_j2000_s;
         context->magnetic_derivative_previous_valid = 1;
      }
      else {
         context->magnetic_derivative_previous_valid = 0;
      }
   }
   else if (magnetic_sample_allowed) {
      /* A missing admissible sample breaks the difference history. A closed
       * actuator gate does not: the next accepted sample spans the full cycle. */
      context->magnetic_derivative_previous_valid = 0;
   }

   if (AcFswNormalize3(sample->sun_vector_b_unit,
                       measurements->sun_vector_b_unit)) {
      if (sample->sun_vector_valid) {
         measurements->sun_vector_b_meta.valid = 1;
         measurements->sun_vector_b_meta.source = 1u;
         measurements->sun_vector_b_meta.sample_time_j2000_s =
            sample->time_j2000_s;
         measurements->valid_mask |= GNC_FSW_SUN_VECTOR_B_VALID;
      }
   }

   count = sample->star_tracker_count;
   if (count > GNC_FSW_MAX_STAR_TRACKERS) count = GNC_FSW_MAX_STAR_TRACKERS;
   measurements->star_tracker_count = count;
   for (i = 0u; i < count; ++i) {
      if (!AcFswNormalizeQuaternion(sample->star_q_bn_scalar_last[i],
                                    measurements->
                                       star_q_bn_scalar_last[i]))
         continue;
      if ((sample->star_valid_mask & (UINT32_C(1) << i)) == 0u) continue;
      measurements->star_variance_rad2[i] =
         sample->star_variance_rad2[i] > 0.0 ?
            sample->star_variance_rad2[i] :
            context->config.star_tracker_variance_rad2;
      if (!isfinite(measurements->star_variance_rad2[i]) ||
          measurements->star_variance_rad2[i] <= 0.0)
         continue;
      measurements->star_valid_mask |= UINT32_C(1) << i;
      measurements->star_tracker_meta[i].valid = 1;
      measurements->star_tracker_meta[i].source = 1u;
      measurements->star_tracker_meta[i].sample_time_j2000_s =
         sample->time_j2000_s;
   }
   if (measurements->star_valid_mask != 0u)
      measurements->valid_mask |= GNC_FSW_STAR_TRACKER_VALID;

   if (sample->magnetic_field_n_valid &&
       AcFswFiniteVector(sample->magnetic_field_n_t, 3u)) {
      memcpy(environment->magnetic_field_n_t, sample->magnetic_field_n_t,
             sizeof(environment->magnetic_field_n_t));
      environment->magnetic_field_n_meta.valid = 1;
      environment->magnetic_field_n_meta.source = 1u;
      environment->magnetic_field_n_meta.sample_time_j2000_s =
         sample->time_j2000_s;
      environment->valid_mask |= GNC_FSW_MAGNETIC_FIELD_N_VALID;
   }
   if (sample->sun_vector_n_valid &&
       AcFswNormalize3(sample->sun_vector_n_unit,
                       environment->sun_vector_n_unit)) {
      environment->sun_vector_n_meta.valid = 1;
      environment->sun_vector_n_meta.source = 1u;
      environment->sun_vector_n_meta.sample_time_j2000_s =
         sample->time_j2000_s;
      environment->valid_mask |= GNC_FSW_SUN_VECTOR_N_VALID;
   }
   if (sample->ephemeris_valid &&
       AcFswFiniteVector(sample->position_n_m, 3u) &&
       AcFswFiniteVector(sample->velocity_n_m_s, 3u)) {
      memcpy(environment->position_n_m, sample->position_n_m,
             sizeof(environment->position_n_m));
      memcpy(environment->velocity_n_m_s, sample->velocity_n_m_s,
             sizeof(environment->velocity_n_m_s));
      environment->ephemeris_meta.valid = 1;
      environment->ephemeris_meta.source = 1u;
      environment->ephemeris_meta.sample_time_j2000_s = sample->time_j2000_s;
      environment->valid_mask |= GNC_FSW_EPHEMERIS_VALID;
   }
   if (sample->frame_valid && AcFswFiniteVector(sample->c_on_row_major, 9u)) {
      memcpy(environment->c_on_row_major, sample->c_on_row_major,
             sizeof(environment->c_on_row_major));
      environment->frame_on_meta.valid = 1;
      environment->frame_on_meta.source = 1u;
      environment->frame_on_meta.sample_time_j2000_s = sample->time_j2000_s;
      environment->valid_mask |= GNC_FSW_FRAME_ON_VALID;
   }
   if (sample->orbit_rate_valid &&
       AcFswFiniteVector(sample->orbit_angular_rate_on_o_rad_s, 3u)) {
      memcpy(environment->orbit_angular_rate_on_o_rad_s,
             sample->orbit_angular_rate_on_o_rad_s,
             sizeof(environment->orbit_angular_rate_on_o_rad_s));
      environment->orbit_rate_meta.valid = 1;
      environment->orbit_rate_meta.source = 1u;
      environment->orbit_rate_meta.sample_time_j2000_s = sample->time_j2000_s;
      environment->valid_mask |= GNC_FSW_ORBIT_RATE_VALID;
   }

   memset(context->wheel_feedback, 0, sizeof(context->wheel_feedback));
   context->wheel_count = sample->wheel_count;
   for (i = 0u; i < context->wheel_count; ++i) {
      gnc_fsw_wheel_feedback *feedback = &context->wheel_feedback[i];
      memcpy(feedback->axis_b_unit,
             context->platform.wheel_axis_b[i],
             sizeof(feedback->axis_b_unit));
      feedback->momentum_nms = sample->wheel_momentum_nms[i];
      feedback->inertia_kg_m2 = context->platform.wheel_inertia_kg_m2[i];
      feedback->torque_limit_nm =
         context->platform.wheel_torque_limit_nm[i];
      feedback->momentum_limit_nms =
         context->platform.wheel_momentum_limit_nms[i];
      if (feedback->inertia_kg_m2 > 0.0)
         feedback->speed_rad_s =
            feedback->momentum_nms / feedback->inertia_kg_m2;
      feedback->speed_rpm = feedback->speed_rad_s * 30.0 /
         3.14159265358979323846;
      if (!AcFswFiniteVector(feedback->axis_b_unit, 3u) ||
          !isfinite(feedback->momentum_nms))
         return -1;
   }
   if (context->wheel_count > 0u)
      measurements->valid_mask |= GNC_FSW_WHEEL_FEEDBACK_VALID;

   /* Mission consumes the last completed estimator solution. Raw gyro/star
    * availability does not constitute a new estimator output, and tracker 0
    * is not necessarily the valid tracker. Current orbit data stays explicit. */
   context->navigation = context->determination.navigation;
   context->navigation.valid_mask &= ~GNC_FSW_EPHEMERIS_VALID;
   if ((environment->valid_mask & GNC_FSW_EPHEMERIS_VALID) != 0u) {
      memcpy(context->navigation.position_n_m, environment->position_n_m,
             sizeof(context->navigation.position_n_m));
      memcpy(context->navigation.velocity_n_m_s,
             environment->velocity_n_m_s,
             sizeof(context->navigation.velocity_n_m_s));
      context->navigation.valid_mask |= GNC_FSW_EPHEMERIS_VALID;
   }

   context->status.health_flags |= context->status.fault_flags;
   if (AcGncExtensionSensorAdapt(context) != 0) return -1;
   return 0;
}
