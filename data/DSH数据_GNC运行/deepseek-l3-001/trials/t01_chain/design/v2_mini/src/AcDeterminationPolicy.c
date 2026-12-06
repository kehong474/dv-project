#include "AcDeterminationPolicy.h"

#include "AcFswStages.h"
#include "AcFswMath.h"
#include "AcExecutionTrace.h"

#include <math.h>
#include <string.h>

static const double Identity3[9] = {
   1.0, 0.0, 0.0,
   0.0, 1.0, 0.0,
   0.0, 0.0, 1.0
};

static int FiniteVector(const double *value, size_t count)
{
   size_t i;
   for (i = 0u; i < count; ++i)
      if (!isfinite(value[i])) return 0;
   return 1;
}

static int Normalize3(const double source[3], double result[3])
{
   double norm;
   size_t i;

   if (!FiniteVector(source, 3u)) return 0;
   norm = hypot(hypot(source[0], source[1]), source[2]);
   if (!isfinite(norm) || norm <= 1.0e-12) return 0;
   for (i = 0u; i < 3u; ++i) result[i] = source[i] / norm;
   return 1;
}

static int NormalizeQuaternion(const double source[4], double result[4])
{
   double norm;
   size_t i;

   if (!FiniteVector(source, 4u)) return 0;
   norm = hypot(hypot(source[0], source[1]), hypot(source[2], source[3]));
   if (!isfinite(norm) || norm <= 1.0e-12) return 0;
   for (i = 0u; i < 4u; ++i) result[i] = source[i] / norm;
   return 1;
}

static int FilterSteadyStarAttitude(
   const gnc_fsw_determination_input *sensors,
   const gnc_ad_strgyromekf_params *params,
   AcDeterminationPolicyState *state,
   const double measurement[4],
   double filtered[4])
{
   double predicted[4];
   double aligned[4];
   double delta_q[4];
   double rotation[3];
   double angle;
   double scale;
   double process_variance;
   double measurement_variance = 0.0;
   double prior_variance;
   double gain;
   double dot = 0.0;
   double dt;
   size_t i;

   if (sensors == NULL || params == NULL || state == NULL ||
       !NormalizeQuaternion(measurement, aligned))
      return 0;
   if (!state->steady_filtered_q_valid) {
      memcpy(state->steady_filtered_q_bn_scalar_last, aligned,
             sizeof(state->steady_filtered_q_bn_scalar_last));
      state->steady_filtered_q_valid = 1;
      memcpy(filtered, aligned, sizeof(aligned));
      return 1;
   }

   dt = sensors->measurements.sample_time_s;
   if (!isfinite(dt) || dt <= 0.0 ||
       !isfinite(params->gyro_angle_random_walk_rad_sqrt_s))
      return 0;
   memcpy(predicted, state->steady_filtered_q_bn_scalar_last,
          sizeof(predicted));
   if ((sensors->valid_mask & GNC_FSW_GYRO_VALID) != 0u &&
       FiniteVector(sensors->measurements.gyro_rate_b_rad_s, 3u)) {
      for (i = 0u; i < 3u; ++i)
         rotation[i] = sensors->measurements.gyro_rate_b_rad_s[i] * dt;
      angle = hypot(hypot(rotation[0], rotation[1]), rotation[2]);
      scale = angle > 1.0e-12 ? sin(0.5 * angle) / angle : 0.5;
      for (i = 0u; i < 3u; ++i) delta_q[i] = scale * rotation[i];
      delta_q[3] = cos(0.5 * angle);
      AcFswQuaternionMultiply(
         state->steady_filtered_q_bn_scalar_last, delta_q, predicted);
      if (!NormalizeQuaternion(predicted, predicted)) return 0;
   }

   for (i = 0u; i < 3u; ++i) {
      const double variance = params->star_tracker_noise_rad[i] *
         params->star_tracker_noise_rad[i];
      if (!isfinite(variance)) return 0;
      if (variance > measurement_variance) measurement_variance = variance;
   }
   process_variance = params->gyro_angle_random_walk_rad_sqrt_s *
      params->gyro_angle_random_walk_rad_sqrt_s * dt;
   if (!(measurement_variance > 0.0) || process_variance < 0.0 ||
       !isfinite(process_variance))
      return 0;
   prior_variance = 0.5 * (process_variance +
      sqrt(process_variance * process_variance +
           4.0 * process_variance * measurement_variance));
   gain = prior_variance / (prior_variance + measurement_variance);
   if (!isfinite(gain) || gain < 0.0 || gain > 1.0) return 0;

   for (i = 0u; i < 4u; ++i) dot += predicted[i] * aligned[i];
   if (dot < 0.0)
      for (i = 0u; i < 4u; ++i) aligned[i] = -aligned[i];
   for (i = 0u; i < 4u; ++i)
      filtered[i] = (1.0 - gain) * predicted[i] + gain * aligned[i];
   if (!NormalizeQuaternion(filtered, filtered)) return 0;
   memcpy(state->steady_filtered_q_bn_scalar_last, filtered,
          sizeof(state->steady_filtered_q_bn_scalar_last));
   return 1;
}

static void Transform(const double matrix[9], const double input[3],
                      double output[3])
{
   size_t row;
   for (row = 0u; row < 3u; ++row)
      output[row] = matrix[3u * row] * input[0] +
                    matrix[3u * row + 1u] * input[1] +
                    matrix[3u * row + 2u] * input[2];
}

static void QuaternionToDcm(const double q[4], double matrix[9])
{
   (void)AcFswQuaternionToDcm(q, matrix); /* caller supplies normalized q_bn */
}

static void PrepareFrameInput(gnc_fsw_determination_input *input)
{
   if ((input->valid_mask & GNC_FSW_FRAME_ON_VALID) == 0u ||
       !FiniteVector(input->environment.c_on_row_major, 9u)) {
      memcpy(input->environment.c_on_row_major, Identity3,
             sizeof(Identity3));
   }
   input->valid_mask |= GNC_FSW_FRAME_ON_VALID;
   if ((input->valid_mask & GNC_FSW_ORBIT_RATE_VALID) == 0u ||
       !FiniteVector(
          input->environment.orbit_angular_rate_on_o_rad_s, 3u)) {
      memset(input->environment.orbit_angular_rate_on_o_rad_s, 0,
             sizeof(input->environment.orbit_angular_rate_on_o_rad_s));
   }
   input->valid_mask |= GNC_FSW_ORBIT_RATE_VALID;
}

static int IndependentPair(const double first[3], const double second[3])
{
   double a[3];
   double b[3];
   double cross[3];
   double norm;

   if (!Normalize3(first, a) || !Normalize3(second, b)) return 0;
   cross[0] = a[1] * b[2] - a[2] * b[1];
   cross[1] = a[2] * b[0] - a[0] * b[2];
   cross[2] = a[0] * b[1] - a[1] * b[0];
   norm = cross[0] * cross[0] + cross[1] * cross[1] +
      cross[2] * cross[2];
   return norm > 1.0e-8;
}

static int StarAvailable(const gnc_fsw_determination_input *sensors)
{
   size_t index;

   if ((sensors->valid_mask & GNC_FSW_STAR_TRACKER_VALID) == 0u)
      return 0;
   for (index = 0u;
        index < sensors->measurements.star_tracker_count &&
        index < GNC_FSW_MAX_STAR_TRACKERS;
        ++index) {
      double q[4];
      if ((sensors->measurements.star_valid_mask & (1u << index)) != 0u &&
          NormalizeQuaternion(
             sensors->measurements.star_q_bn_scalar_last[index], q))
         return 1;
   }
   return 0;
}

static int DoubleVectorAvailable(
   const gnc_fsw_determination_input *sensors)
{
   const uint64_t required =
      GNC_FSW_MAGNETIC_FIELD_B_VALID |
      GNC_FSW_MAGNETIC_FIELD_N_VALID |
      GNC_FSW_SUN_VECTOR_B_VALID |
      GNC_FSW_SUN_VECTOR_N_VALID;
   return (sensors->valid_mask & required) == required &&
      IndependentPair(sensors->measurements.magnetic_field_b_t,
                      sensors->measurements.sun_vector_b_unit) &&
      IndependentPair(sensors->environment.magnetic_field_n_t,
                      sensors->environment.sun_vector_n_unit);
}

static int GyroAvailable(
   const gnc_fsw_determination_input *sensors,
   const AcDeterminationPolicyState *state)
{
   return state->gyro_integrator_seed_valid &&
      (sensors->valid_mask & GNC_FSW_GYRO_VALID) != 0u &&
      FiniteVector(sensors->measurements.gyro_rate_b_rad_s, 3u);
}

static int MekfAvailable(
   const gnc_fsw_determination_input *sensors,
   const AcDeterminationPolicyState *state,
   int star_available)
{
   return (sensors->valid_mask & GNC_FSW_GYRO_VALID) != 0u &&
      FiniteVector(sensors->measurements.gyro_rate_b_rad_s, 3u) &&
      (star_available || state->mekf.initialized);
}

static int StarDifferenceAvailable(
   const AcDeterminationPolicyState *state,
   int star_available)
{
   return star_available && state->previous_fused_star_valid;
}

static int FuseStarTrackers(
   const gnc_fsw_determination_input *sensors,
   const gnc_ad_dualstartrackerdetermine_params *params,
   gnc_ad_dualstartrackerdetermine_state *state,
   double fused[4])
{
   gnc_ad_dualstartrackerdetermine_input input;
   gnc_ad_dualstartrackerdetermine_output output;
   size_t index;
   size_t selected = 0u;

   memset(&input, 0, sizeof(input));
   if ((sensors->valid_mask & GNC_FSW_STAR_TRACKER_VALID) == 0u)
      return 0;
   for (index = 0u;
        index < sensors->measurements.star_tracker_count &&
        index < GNC_FSW_MAX_STAR_TRACKERS &&
        selected < GNC_AD_DUALSTARTRACKER_COUNT;
        ++index) {
      if ((sensors->measurements.star_valid_mask & (1u << index)) == 0u ||
          !NormalizeQuaternion(
             sensors->measurements.star_q_bn_scalar_last[index],
             input.q_bn_scalar_last[selected]))
         continue;
      input.attitude_variance_rad2[selected] =
         sensors->measurements.star_variance_rad2[index];
      input.valid[selected] = 1;
      ++selected;
   }
   if (selected == 0u) return 0;
   AcTraceCall("AD_DualStarTrackerDetermine", "corelib", "gnc_ad_dualstartrackerdetermine_step", 4);
   if (gnc_ad_dualstartrackerdetermine_step(
          &input, params, state, &output) != GNC_STATUS_OK)
      return 0;
   return NormalizeQuaternion(output.q_bn_scalar_last, fused);
}

static int StepDoubleVector(
   const gnc_fsw_determination_input *sensors,
   const gnc_ad_doublevectordetermine_params *params,
   gnc_ad_doublevectordetermine_state *state,
   double q_bn[4])
{
   gnc_fsw_determination_input prepared;
   gnc_ad_doublevectordetermine_input input;
   gnc_ad_doublevectordetermine_output output;

   prepared = *sensors;
   PrepareFrameInput(&prepared);
   if ((prepared.valid_mask &
        (GNC_FSW_MAGNETIC_FIELD_B_VALID |
         GNC_FSW_SUN_VECTOR_B_VALID |
         GNC_FSW_MAGNETIC_FIELD_N_VALID |
         GNC_FSW_SUN_VECTOR_N_VALID)) !=
       (GNC_FSW_MAGNETIC_FIELD_B_VALID |
        GNC_FSW_SUN_VECTOR_B_VALID |
        GNC_FSW_MAGNETIC_FIELD_N_VALID |
        GNC_FSW_SUN_VECTOR_N_VALID))
      return 0;
   memset(&input, 0, sizeof(input));
   memcpy(input.magnetic_field_b_t, prepared.measurements.magnetic_field_b_t,
          sizeof(input.magnetic_field_b_t));
   memcpy(input.sun_vector_b_unit, prepared.measurements.sun_vector_b_unit,
          sizeof(input.sun_vector_b_unit));
   memcpy(input.magnetic_field_i_t, prepared.environment.magnetic_field_n_t,
          sizeof(input.magnetic_field_i_t));
   memcpy(input.sun_vector_i_unit, prepared.environment.sun_vector_n_unit,
          sizeof(input.sun_vector_i_unit));
   memcpy(input.c_oi_row_major, prepared.environment.c_on_row_major,
          sizeof(input.c_oi_row_major));
   AcTraceCall("AD_DoubleVectorDetermine", "corelib", "gnc_ad_doublevectordetermine_step", 4);
   if (gnc_ad_doublevectordetermine_step(
          &input, params, state, &output) != GNC_STATUS_OK)
      return 0;
   return NormalizeQuaternion(
      output.q_bi_scalar_last, q_bn);
}

static int StepGyro(
   const gnc_fsw_determination_input *sensors,
   const gnc_ad_gyro_jifen_qbinew_params *params,
   gnc_ad_gyro_jifen_qbinew_state *state,
   int seed_valid,
   double q_bn[4],
   double rate_b[3])
{
   gnc_ad_gyro_jifen_qbinew_input input;
   gnc_ad_gyro_jifen_qbinew_output output;
   gnc_ad_gyro_jifen_qbinew_params runtime_params = *params;

   if ((sensors->valid_mask & GNC_FSW_GYRO_VALID) == 0u || !seed_valid)
      return 0;
   if (isfinite(sensors->measurements.sample_time_s) && sensors->measurements.sample_time_s > 0.0)
      runtime_params.sample_time_s = sensors->measurements.sample_time_s;
   memset(&input, 0, sizeof(input));
   memcpy(input.reference_q_bi_scalar_last,
          state->gyro_integrated_q_bi_scalar_last,
          sizeof(input.reference_q_bi_scalar_last));
   memcpy(input.gyro_rate_b_rad_s,
          sensors->measurements.gyro_rate_b_rad_s,
          sizeof(input.gyro_rate_b_rad_s));
   memcpy(input.c_oi_row_major, Identity3, sizeof(Identity3));
   AcTraceCall("AD_Gyro_Jifen_QbiNew", "corelib", "gnc_ad_gyro_jifen_qbinew_step", 4);
   if (gnc_ad_gyro_jifen_qbinew_step(
          &input, &runtime_params, state, &output) != GNC_STATUS_OK)
      return 0;
   if (!NormalizeQuaternion(output.q_bi_scalar_last, q_bn))
      return 0;
   memcpy(rate_b, output.angular_rate_b_rad_s[0], sizeof(double) * 3u);
   return 1;
}

static int StepStarDifference(
   const gnc_fsw_determination_input *sensors,
   const double current_q[4],
   const double previous_q[4],
   const gnc_ad_onlybystr_params *params,
   gnc_ad_onlybystr_state *state,
   double rate_b[3])
{
   gnc_ad_onlybystr_input input;
   gnc_ad_onlybystr_output output;
   gnc_ad_onlybystr_params runtime_params = *params;

   if (isfinite(sensors->measurements.sample_time_s) && sensors->measurements.sample_time_s > 0.0)
      runtime_params.sample_time_s = sensors->measurements.sample_time_s;
   memset(&input, 0, sizeof(input));
   memcpy(input.previous_q_bi_scalar_last, previous_q,
          sizeof(input.previous_q_bi_scalar_last));
   memcpy(input.current_q_bi_scalar_last, current_q,
          sizeof(input.current_q_bi_scalar_last));
   memcpy(input.c_oi_row_major, Identity3, sizeof(Identity3));
   input.orbit_angular_rate_rad_s =
      sensors->environment.orbit_angular_rate_on_o_rad_s[1];
   AcTraceCall("AD_OnlyBySTR", "corelib", "gnc_ad_onlybystr_step", 4);
   if (gnc_ad_onlybystr_step(
          &input, &runtime_params, state, &output) != GNC_STATUS_OK)
      return 0;
   if (!FiniteVector(output.angular_rate_b_rad_s[0], 3u))
      return 0;
   memcpy(rate_b, output.angular_rate_b_rad_s[0], sizeof(double) * 3u);
   return 1;
}

static int StepMekf(
   const gnc_fsw_determination_input *sensors,
   const double fused_star[4],
   int star_valid,
   const gnc_ad_strgyromekf_params *params,
   gnc_ad_strgyromekf_state *state,
   double q_bn[4],
   double rate_b[3],
   double bias_b[3])
{
   gnc_ad_strgyromekf_input input;
   gnc_ad_strgyromekf_output output;
   gnc_ad_strgyromekf_params runtime_params = *params;

   if ((sensors->valid_mask & GNC_FSW_GYRO_VALID) == 0u)
      return 0;
   if (!star_valid && !state->initialized) return 0;
   if (isfinite(sensors->measurements.sample_time_s) && sensors->measurements.sample_time_s > 0.0)
      runtime_params.sample_time_s = sensors->measurements.sample_time_s;
   memset(&input, 0, sizeof(input));
   memcpy(input.star_q_bn_scalar_last, fused_star,
          sizeof(input.star_q_bn_scalar_last));
   memcpy(input.gyro_rate_b_rad_s,
          sensors->measurements.gyro_rate_b_rad_s,
          sizeof(input.gyro_rate_b_rad_s));
   input.star_tracker_valid = star_valid;
   AcTraceCall("AD_STRGyroMEKF", "corelib", "gnc_ad_strgyromekf_step", 4);
   if (gnc_ad_strgyromekf_step(
          &input, &runtime_params, state, &output) != GNC_STATUS_OK)
      return 0;
   if (!NormalizeQuaternion(output.q_bn_scalar_last, q_bn))
      return 0;
   memcpy(rate_b, output.angular_rate_b_rad_s, sizeof(double) * 3u);
   memcpy(bias_b, output.gyro_bias_b_rad_s, sizeof(double) * 3u);
   return 1;
}

static void SeedGyro(AcDeterminationPolicyState *state, const double q_bn[4])
{
   memcpy(state->gyro_integrator.gyro_integrated_q_bi_scalar_last, q_bn,
          sizeof(state->gyro_integrator.gyro_integrated_q_bi_scalar_last));
   state->gyro_integrator.initialization_count = 2;
   state->gyro_integrator_seed_valid = 1;
}

static void ResetForClass(AcDeterminationPolicyState *state,
                          AcDeterminationClass next)
{
   if (state->active_class == next) return;
   if (state->active_class == AC_DETERMINATION_OBSERVATION ||
       next == AC_DETERMINATION_OBSERVATION)
      gnc_ad_strgyromekf_init(&state->mekf);
   gnc_ad_gyro_jifen_qbinew_init(&state->gyro_integrator);
   gnc_ad_onlybystr_init(&state->star_difference);
   state->gyro_integrator_seed_valid = 0;
   state->active_class = next;
}

void AcDeterminationPolicyInit(AcDeterminationPolicyState *state)
{
   if (state == NULL) return;
   memset(state, 0, sizeof(*state));
   gnc_ad_doublevectordetermine_init(&state->double_vector);
   gnc_ad_dualstartrackerdetermine_init(&state->dual_star);
   gnc_ad_gyro_jifen_qbinew_init(&state->gyro_integrator);
   gnc_ad_onlybystr_init(&state->star_difference);
   gnc_ad_strgyromekf_init(&state->mekf);
   state->last_q_bn_scalar_last[3] = 1.0;
   state->previous_fused_star_q_bn_scalar_last[3] = 1.0;
   state->active_class = AC_DETERMINATION_NORMAL;
   state->initialized = 1;
}

static void SelectAuxiliaryVectors(
   AcFswContext *context,
   const double q_bn[4],
   int attitude_valid)
{
   double c_bn[9];

   context->determination.magnetic_field_b_source =
      GNC_FSW_MAGNETIC_FIELD_SOURCE_INVALID;
   context->determination.sun_vector_b_source =
      GNC_FSW_SUN_VECTOR_SOURCE_INVALID;
   if ((context->measurements.valid_mask &
        GNC_FSW_MAGNETIC_FIELD_B_VALID) != 0u) {
      memcpy(context->determination.magnetic_field_b_t,
             context->measurements.magnetic_field_b_t,
             sizeof(context->determination.magnetic_field_b_t));
      context->determination.magnetic_field_b_source =
         GNC_FSW_MAGNETIC_FIELD_SOURCE_MAGNETOMETER;
      context->determination.valid_mask |= GNC_FSW_MAGNETIC_FIELD_B_VALID;
   }
   else if (attitude_valid &&
            (context->environment.valid_mask &
             GNC_FSW_MAGNETIC_FIELD_N_VALID) != 0u) {
      QuaternionToDcm(q_bn, c_bn);
      Transform(c_bn, context->environment.magnetic_field_n_t,
                context->determination.magnetic_field_b_t);
      context->determination.magnetic_field_b_source =
         GNC_FSW_MAGNETIC_FIELD_SOURCE_ATTITUDE;
      context->determination.valid_mask |= GNC_FSW_MAGNETIC_FIELD_B_VALID;
   }
   if ((context->measurements.valid_mask &
        GNC_FSW_MAGNETIC_FIELD_DERIVATIVE_B_VALID) != 0u &&
       FiniteVector(context->measurements.magnetic_field_derivative_b_t_s, 3u)) {
      memcpy(context->determination.magnetic_field_derivative_b_t_s,
             context->measurements.magnetic_field_derivative_b_t_s,
             sizeof(context->determination.magnetic_field_derivative_b_t_s));
      context->determination.valid_mask |=
         GNC_FSW_MAGNETIC_FIELD_DERIVATIVE_B_VALID;
   }
   if ((context->measurements.valid_mask &
        GNC_FSW_SUN_VECTOR_B_VALID) != 0u) {
      memcpy(context->determination.sun_vector_b_unit,
             context->measurements.sun_vector_b_unit,
             sizeof(context->determination.sun_vector_b_unit));
      context->determination.sun_vector_b_source =
         GNC_FSW_SUN_VECTOR_SOURCE_SENSOR;
      context->determination.valid_mask |= GNC_FSW_SUN_VECTOR_B_VALID;
   }
   else if (attitude_valid &&
            (context->environment.valid_mask &
             GNC_FSW_SUN_VECTOR_N_VALID) != 0u) {
      QuaternionToDcm(q_bn, c_bn);
      Transform(c_bn, context->environment.sun_vector_n_unit,
                context->determination.sun_vector_b_unit);
      context->determination.sun_vector_b_source =
         GNC_FSW_SUN_VECTOR_SOURCE_ATTITUDE;
      context->determination.valid_mask |= GNC_FSW_SUN_VECTOR_B_VALID;
   }
}

int AcDeterminationPolicyStep(AcFswContext *context)
{
   const AcDeterminationModeDefinition *definition;
   gnc_fsw_determination_input sensors;
   double fused_star[4] = {0.0, 0.0, 0.0, 1.0};
   double double_vector_q[4] = {0.0, 0.0, 0.0, 1.0};
   double gyro_q[4] = {0.0, 0.0, 0.0, 1.0};
   double mekf_q[4] = {0.0, 0.0, 0.0, 1.0};
   double selected_q[4] = {0.0, 0.0, 0.0, 1.0};
   double gyro_rate[3] = {0.0, 0.0, 0.0};
   double star_difference_rate[3] = {0.0, 0.0, 0.0};
   double mekf_rate[3] = {0.0, 0.0, 0.0};
   double mekf_bias[3] = {0.0, 0.0, 0.0};
   int star_available;
   int double_vector_available;
   int gyro_available;
   int mekf_available;
   int star_difference_available;
   int fused_star_valid = 0;
   int attitude_valid = 0;
   int rate_valid = 0;
   AcDeterminationAttitudeSource attitude_source =
      AC_DETERMINATION_ATTITUDE_INVALID;
   AcDeterminationRateSource rate_source =
      AC_DETERMINATION_RATE_INVALID;

   if (context == NULL || context->determination_definition == NULL)
      return -1;
   definition = context->determination_definition;
   ResetForClass(&context->determination_state, definition->policy);
   if (context->determination_state.active_work_mode_id !=
       context->status.work_mode_id) {
      /* The observation hold modes begin from a fresh absolute star fix.
       * Mode 6 retains its continuous filter state while slewing. */
      if (context->status.work_mode_id == 7u ||
          context->status.work_mode_id == 8u)
         gnc_ad_strgyromekf_init(&context->determination_state.mekf);
      context->determination_state.steady_filtered_q_valid = 0;
      context->determination_state.active_work_mode_id =
         context->status.work_mode_id;
   }
   /* Output validity belongs to this invocation; estimator memory is separate. */
   memset(&context->determination, 0, sizeof(context->determination));

   memset(&sensors, 0, sizeof(sensors));
   sensors.valid_mask =
      context->measurements.valid_mask | context->environment.valid_mask;
   sensors.measurements = context->measurements;
   sensors.environment = context->environment;

   star_available = StarAvailable(&sensors);
   double_vector_available = DoubleVectorAvailable(&sensors);
   gyro_available = GyroAvailable(
      &sensors, &context->determination_state);
   mekf_available = MekfAvailable(
      &sensors, &context->determination_state, star_available);
   star_difference_available = StarDifferenceAvailable(
      &context->determination_state, star_available);

   if (definition->policy == AC_DETERMINATION_ORBIT_ENTRY) {
      if (double_vector_available)
         attitude_source = AC_DETERMINATION_ATTITUDE_DOUBLE_VECTOR;
      else if (star_available)
         attitude_source = AC_DETERMINATION_ATTITUDE_STAR;
      else if (gyro_available)
         attitude_source = AC_DETERMINATION_ATTITUDE_GYRO_INTEGRATED;
   }
   else if (definition->policy == AC_DETERMINATION_OBSERVATION) {
      if (mekf_available)
         attitude_source = AC_DETERMINATION_ATTITUDE_MEKF;
      else if (star_available)
         attitude_source = AC_DETERMINATION_ATTITUDE_STAR;
      else if (gyro_available)
         attitude_source = AC_DETERMINATION_ATTITUDE_GYRO_INTEGRATED;
   }
   else {
      if (star_available)
         attitude_source = AC_DETERMINATION_ATTITUDE_STAR;
      else if (gyro_available)
         attitude_source = AC_DETERMINATION_ATTITUDE_GYRO_INTEGRATED;
      else if (double_vector_available)
         attitude_source = AC_DETERMINATION_ATTITUDE_DOUBLE_VECTOR;
   }

   switch (attitude_source) {
   case AC_DETERMINATION_ATTITUDE_DOUBLE_VECTOR:
      attitude_valid = StepDoubleVector(
         &sensors, &definition->params.double_vector,
         &context->determination_state.double_vector, double_vector_q);
      if (attitude_valid)
         memcpy(selected_q, double_vector_q, sizeof(selected_q));
      break;
   case AC_DETERMINATION_ATTITUDE_STAR:
      fused_star_valid = FuseStarTrackers(
         &sensors, &definition->params.dual_star,
         &context->determination_state.dual_star, fused_star);
      attitude_valid = fused_star_valid;
      if (attitude_valid)
         memcpy(selected_q, fused_star, sizeof(selected_q));
      break;
   case AC_DETERMINATION_ATTITUDE_GYRO_INTEGRATED:
      attitude_valid = StepGyro(
         &sensors, &definition->params.gyro_integrator,
         &context->determination_state.gyro_integrator,
         context->determination_state.gyro_integrator_seed_valid,
         gyro_q, gyro_rate);
      if (attitude_valid)
         memcpy(selected_q, gyro_q, sizeof(selected_q));
      break;
   case AC_DETERMINATION_ATTITUDE_MEKF:
      if (star_available)
         fused_star_valid = FuseStarTrackers(
            &sensors, &definition->params.dual_star,
            &context->determination_state.dual_star, fused_star);
      attitude_valid = StepMekf(
         &sensors, fused_star, fused_star_valid,
         &definition->params.mekf,
         &context->determination_state.mekf,
         mekf_q, mekf_rate, mekf_bias);
      if (attitude_valid) {
         /* Observation modes propagate between absolute star fixes with the
          * declared gyro/star noise model. */
         if ((context->status.work_mode_id == 7u ||
              context->status.work_mode_id == 8u) &&
             fused_star_valid &&
             FilterSteadyStarAttitude(
                &sensors, &definition->params.mekf,
                &context->determination_state, fused_star, selected_q)) {
            /* filtered solution selected */
         }
         else if (fused_star_valid)
            memcpy(selected_q, fused_star, sizeof(selected_q));
         else
            memcpy(selected_q, mekf_q, sizeof(selected_q));
      }
      break;
   default:
      break;
   }

   if (attitude_valid) {
      if (attitude_source == AC_DETERMINATION_ATTITUDE_DOUBLE_VECTOR)
         AcTraceAcceptAlgorithm("AD_DoubleVectorDetermine");
      else if (attitude_source == AC_DETERMINATION_ATTITUDE_STAR)
         AcTraceAcceptAlgorithm("AD_DualStarTrackerDetermine");
      else if (attitude_source == AC_DETERMINATION_ATTITUDE_GYRO_INTEGRATED)
         AcTraceAcceptAlgorithm("AD_Gyro_Jifen_QbiNew");
      else if (attitude_source == AC_DETERMINATION_ATTITUDE_MEKF) {
         AcTraceAcceptAlgorithm("AD_STRGyroMEKF");
         if (fused_star_valid) AcTraceAcceptAlgorithm("AD_DualStarTrackerDetermine");
      }
      NormalizeQuaternion(selected_q, selected_q);
      if (attitude_source != AC_DETERMINATION_ATTITUDE_GYRO_INTEGRATED)
         SeedGyro(&context->determination_state, selected_q);
      memcpy(context->determination_state.last_q_bn_scalar_last,
             selected_q, sizeof(selected_q));
      context->determination_state.last_q_valid = 1;
   }
   else {
      context->status.determination_attitude_mode = 0u;
   }

   /* The 42 adapter supplies passive N-to-B attitude and physical body gyro
    * rate.  Keep the MEKF for observation attitude, but use that valid gyro
    * rate directly so control and mission completion share one convention. */
   if ((sensors.valid_mask & GNC_FSW_GYRO_VALID) != 0u &&
       FiniteVector(sensors.measurements.gyro_rate_b_rad_s, 3u)) {
      rate_source = AC_DETERMINATION_RATE_GYRO;
   }
   else if (definition->policy == AC_DETERMINATION_OBSERVATION &&
            attitude_source == AC_DETERMINATION_ATTITUDE_MEKF &&
            attitude_valid) {
      rate_source = AC_DETERMINATION_RATE_EKF;
   }
   else if (definition->policy != AC_DETERMINATION_OBSERVATION &&
            star_difference_available) {
      rate_source = AC_DETERMINATION_RATE_STAR_DIFFERENCE;
   }

   if (rate_source == AC_DETERMINATION_RATE_EKF) {
      memcpy(context->determination.navigation.omega_bn_b_rad_s,
             mekf_rate, sizeof(mekf_rate));
      context->determination.angular_rate_b_source =
         GNC_FSW_ANGULAR_RATE_SOURCE_EKF;
      rate_valid = 1;
   }
   else if (rate_source == AC_DETERMINATION_RATE_GYRO) {
      memcpy(context->determination.navigation.omega_bn_b_rad_s,
             sensors.measurements.gyro_rate_b_rad_s,
             sizeof(sensors.measurements.gyro_rate_b_rad_s));
      context->determination.angular_rate_b_source =
         GNC_FSW_ANGULAR_RATE_SOURCE_GYRO;
      rate_valid = 1;
   }
   else if (rate_source == AC_DETERMINATION_RATE_STAR_DIFFERENCE) {
      if (!fused_star_valid && star_available)
         fused_star_valid = FuseStarTrackers(
            &sensors, &definition->params.dual_star,
            &context->determination_state.dual_star,
            fused_star);
      if (fused_star_valid &&
          StepStarDifference(
             &sensors, fused_star,
             context->determination_state.
                previous_fused_star_q_bn_scalar_last,
             &definition->params.star_difference,
             &context->determination_state.star_difference,
             star_difference_rate)) {
         AcTraceAcceptAlgorithm("AD_OnlyBySTR");
         AcTraceAcceptAlgorithm("AD_DualStarTrackerDetermine");
         memcpy(context->determination.navigation.omega_bn_b_rad_s,
                star_difference_rate, sizeof(star_difference_rate));
         context->determination.angular_rate_b_source =
            GNC_FSW_ANGULAR_RATE_SOURCE_ATTITUDE_DIFFERENCE;
         rate_valid = 1;
      }
   }
   else {
      context->determination.angular_rate_b_source =
         GNC_FSW_ANGULAR_RATE_SOURCE_B_DOT;
   }

   context->determination.valid_mask = GNC_FSW_TIME_VALID;
   if (attitude_valid)
      context->determination.valid_mask |= GNC_FSW_ATTITUDE_VALID;
   if (rate_valid) context->determination.valid_mask |= GNC_FSW_RATE_VALID;
   if ((sensors.valid_mask & GNC_FSW_EPHEMERIS_VALID) != 0u)
      context->determination.valid_mask |= GNC_FSW_EPHEMERIS_VALID;
   if ((sensors.valid_mask & GNC_FSW_FRAME_ON_VALID) != 0u)
      context->determination.valid_mask |= GNC_FSW_FRAME_ON_VALID;
   if ((sensors.valid_mask & GNC_FSW_ORBIT_RATE_VALID) != 0u)
      context->determination.valid_mask |= GNC_FSW_ORBIT_RATE_VALID;

   if (attitude_valid) {
      memcpy(context->determination.navigation.q_bn_scalar_last,
             selected_q, sizeof(selected_q));
      context->determination.navigation.valid_mask |=
         GNC_FSW_ATTITUDE_VALID;
   }
   if (rate_valid)
      context->determination.navigation.valid_mask |= GNC_FSW_RATE_VALID;
   if (attitude_source == AC_DETERMINATION_ATTITUDE_MEKF) {
      memcpy(context->determination.navigation.gyro_bias_b_rad_s,
             mekf_bias, sizeof(mekf_bias));
   }
   if ((sensors.valid_mask & GNC_FSW_EPHEMERIS_VALID) != 0u) {
      memcpy(context->determination.navigation.position_n_m,
             context->environment.position_n_m,
             sizeof(context->determination.navigation.position_n_m));
      memcpy(context->determination.navigation.velocity_n_m_s,
             context->environment.velocity_n_m_s,
             sizeof(context->determination.navigation.velocity_n_m_s));
      context->determination.navigation.valid_mask |=
         GNC_FSW_EPHEMERIS_VALID;
   }
   SelectAuxiliaryVectors(context, selected_q, attitude_valid);
   context->navigation = context->determination.navigation;

   context->status.determination_strategy =
      (uint32_t)definition->policy;
   context->status.determination_attitude_mode = (uint32_t)attitude_source;
   context->status.determination_rate_mode = (uint32_t)rate_source;
   context->status.determination_valid_mask = context->determination.valid_mask;

   if (fused_star_valid) {
      memcpy(
         context->determination_state.previous_fused_star_q_bn_scalar_last,
         fused_star, sizeof(fused_star));
      context->determination_state.previous_fused_star_valid = 1;
   }
   else {
      context->determination_state.previous_fused_star_valid = 0;
   }
   if (!attitude_valid)
      context->status.health_flags |= UINT64_C(1) <<
         AC_MISSION_FAULT_SENSOR_LOSS;
   return 0;
}
