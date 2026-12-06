#include "gnc/guidance/attitude_guidance.h"

#include <math.h>
#include <stddef.h>
#include <string.h>

static void SlerpShortest(const double q0[4], const double q1_input[4],
                          double fraction, double result[4])
{
    double q1[4];
    double dot = 0.0;
    double norm = 0.0;
    double weight0;
    double weight1;
    double angle;
    double sine_angle;
    size_t i;

    for (i = 0u; i < 4u; ++i) {
        q1[i] = q1_input[i];
        dot += q0[i] * q1[i];
    }
    if (dot < 0.0) {
        dot = -dot;
        for (i = 0u; i < 4u; ++i) q1[i] = -q1[i];
    }
    if (dot > 1.0) dot = 1.0;
    if (fraction < 0.0) fraction = 0.0;
    if (fraction > 1.0) fraction = 1.0;
    if (dot > 1.0 - 1.0e-12) {
        weight0 = 1.0 - fraction;
        weight1 = fraction;
    }
    else {
        angle = acos(dot);
        sine_angle = sin(angle);
        weight0 = sin((1.0 - fraction) * angle) / sine_angle;
        weight1 = sin(fraction * angle) / sine_angle;
    }
    for (i = 0u; i < 4u; ++i) {
        result[i] = weight0 * q0[i] + weight1 * q1[i];
        norm += result[i] * result[i];
    }
    norm = sqrt(norm);
    if (norm > 0.0) {
        for (i = 0u; i < 4u; ++i) result[i] /= norm;
    }
}

static void OmegaByDifference(const double q[4], const double previous[4],
                              double sample_time_s, double omega[3])
{
    double derivative[4];
    double matrix[4][4];

    derivative[0] = (q[0] - previous[0]) / sample_time_s;
    derivative[1] = (q[1] - previous[1]) / sample_time_s;
    derivative[2] = (q[2] - previous[2]) / sample_time_s;
    derivative[3] = (q[3] - previous[3]) / sample_time_s;

    matrix[0][0] = q[3];
    matrix[0][1] = q[2];
    matrix[0][2] = -q[1];
    matrix[0][3] = -q[0];
    matrix[1][0] = -q[2];
    matrix[1][1] = q[3];
    matrix[1][2] = q[0];
    matrix[1][3] = -q[1];
    matrix[2][0] = q[1];
    matrix[2][1] = -q[0];
    matrix[2][2] = q[3];
    matrix[2][3] = -q[2];
    matrix[3][0] = q[0];
    matrix[3][1] = q[1];
    matrix[3][2] = q[2];
    matrix[3][3] = q[3];

    omega[0] = 2.0 * (matrix[0][0] * derivative[0] +
                      matrix[0][1] * derivative[1] +
                      matrix[0][2] * derivative[2] +
                      matrix[0][3] * derivative[3]);
    omega[1] = 2.0 * (matrix[1][0] * derivative[0] +
                      matrix[1][1] * derivative[1] +
                      matrix[1][2] * derivative[2] +
                      matrix[1][3] * derivative[3]);
    omega[2] = 2.0 * (matrix[2][0] * derivative[0] +
                      matrix[2][1] * derivative[1] +
                      matrix[2][2] * derivative[2] +
                      matrix[2][3] * derivative[3]);
}

static uint64_t DurationTicks(double duration_s, double sample_time_s)
{
    double raw_ticks;
    double nearest;

    if (duration_s <= 0.0) return 0u;
    raw_ticks = duration_s / sample_time_s;
    nearest = floor(raw_ticks + 0.5);
    if (fabs(raw_ticks - nearest) <= 1.0e-12 * fmax(1.0, raw_ticks)) {
        raw_ticks = nearest;
    }
    if (raw_ticks >= (double)UINT64_MAX) return UINT64_MAX;
    return (uint64_t)ceil(raw_ticks);
}

static void ComputeGuidance(const double q_initial_bn[4],
                            const double q_target_bn[4],
                            const double params[3],
                            gnc_attitude_guidance_state *state,
                            double guide_q[4],
                            double guide_rate[3],
                            double phase[3],
                            double debug[8])
{
    double q_initial[4];
    double q_target[4];
    double axis[3];
    double initial_angle;
    double angle_now;
    double accel_time_s;
    double coast_time_s;
    double maximum_rate;
    double acceleration;
    double phase_flag;
    double plan_flag;
    double sample_time_s;
    double elapsed_s;
    double local_time;
    double last_q[4];
    double qt[4];
    double generated_q[4];
    double generated_q_body[4];
    double hold_q[4];
    double rotation_matrix[4][4];
    double norm;
    size_t i;

    for (i = 0u; i < 4u; ++i) {
        q_initial[i] = q_initial_bn[i];
        q_target[i] = q_target_bn[i];
    }

    sample_time_s = params[0];
    accel_time_s = params[1];
    coast_time_s = params[2];
    phase_flag = (double)state->phase_flag;
    plan_flag = (double)state->secondary_phase_flag;
    elapsed_s = (double)state->elapsed_ticks * sample_time_s;

    if (phase_flag == 0.0) {
        if (plan_flag == 0.0 || plan_flag == 1.0) {
            for (i = 0u; i < 4u; ++i) last_q[i] = q_initial[i];

            rotation_matrix[0][0] = -q_target[3];
            rotation_matrix[0][1] = q_target[2];
            rotation_matrix[0][2] = q_target[1];
            rotation_matrix[0][3] = q_target[0];
            rotation_matrix[1][0] = q_target[2];
            rotation_matrix[1][1] = -q_target[3];
            rotation_matrix[1][2] = -q_target[0];
            rotation_matrix[1][3] = q_target[1];
            rotation_matrix[2][0] = -q_target[1];
            rotation_matrix[2][1] = q_target[0];
            rotation_matrix[2][2] = -q_target[3];
            rotation_matrix[2][3] = q_target[2];
            rotation_matrix[3][0] = q_target[0];
            rotation_matrix[3][1] = q_target[1];
            rotation_matrix[3][2] = q_target[2];
            rotation_matrix[3][3] = q_target[3];

            for (i = 0u; i < 4u; ++i) {
                hold_q[i] =
                    rotation_matrix[i][0] * q_initial[0] +
                    rotation_matrix[i][1] * q_initial[1] +
                    rotation_matrix[i][2] * q_initial[2] +
                    rotation_matrix[i][3] * q_initial[3];
            }

            if (hold_q[3] < 0.0) {
                for (i = 0u; i < 4u; ++i) hold_q[i] = -hold_q[i];
            }
            if (hold_q[3] > 1.0) hold_q[3] = 1.0;
            initial_angle = 2.0 * acos(hold_q[3]);
            if (fabs(initial_angle) < 1.0e-12) {
                axis[0] = 1.0;
                axis[1] = 0.0;
                axis[2] = 0.0;
            }
            else {
                axis[0] = hold_q[0] / sin(initial_angle / 2.0);
                axis[1] = hold_q[1] / sin(initial_angle / 2.0);
                axis[2] = hold_q[2] / sin(initial_angle / 2.0);
            }

            maximum_rate = initial_angle / (accel_time_s + coast_time_s);
            acceleration = maximum_rate / accel_time_s;

            for (i = 0u; i < 4u; ++i) {
                state->last_quaternion[i] = q_initial[i];
                state->hold_quaternion[i] = q_initial[i];
                guide_q[i] = q_initial[i];
            }
            state->phase_flag = (int)phase_flag;
            state->maneuver_rate_rad_s = maximum_rate;
            state->maneuver_acceleration_rad_s2 = acceleration;
            for (i = 0u; i < 3u; ++i) {
                state->maneuver_axis[i] = axis[i];
                guide_rate[i] = 0.0;
            }
            state->initial_angle_rad = initial_angle;
            state->secondary_phase_flag = (int)(plan_flag + 1.0);
        }
        else {
            for (i = 0u; i < 4u; ++i) {
                last_q[i] = state->last_quaternion[i];
                q_initial[i] = state->hold_quaternion[i];
                guide_q[i] = q_initial[i];
            }
            phase_flag = 1.0;
            state->phase_flag = (int)phase_flag;
            for (i = 0u; i < 3u; ++i) guide_rate[i] = 0.0;
        }
    }
    else if (phase_flag == 1.0) {
        for (i = 0u; i < 4u; ++i) last_q[i] = state->last_quaternion[i];
        local_time = elapsed_s;
        maximum_rate = state->maneuver_rate_rad_s;
        acceleration = state->maneuver_acceleration_rad_s2;
        for (i = 0u; i < 3u; ++i) axis[i] = state->maneuver_axis[i];
        initial_angle = state->initial_angle_rad;
        for (i = 0u; i < 4u; ++i) hold_q[i] = state->hold_quaternion[i];

        if (local_time <= accel_time_s * 2.0 + coast_time_s) {
            if (local_time <= accel_time_s) {
                angle_now = 0.5 * acceleration * local_time * local_time;
                phase_flag = 1.0;
            }
            else if (local_time <= accel_time_s + coast_time_s) {
                angle_now = 0.5 * acceleration * accel_time_s * accel_time_s +
                            maximum_rate * (local_time - accel_time_s);
                phase_flag = 1.0;
            }
            else if (local_time <= accel_time_s + coast_time_s +
                                     accel_time_s) {
                angle_now = 0.5 * acceleration * accel_time_s * accel_time_s +
                            maximum_rate * coast_time_s +
                            maximum_rate * (local_time - accel_time_s -
                                            coast_time_s) -
                            0.5 * acceleration *
                            (local_time - accel_time_s - coast_time_s) *
                            (local_time - accel_time_s - coast_time_s);
                phase_flag = 1.0;
            }
            else {
                angle_now = initial_angle;
                phase_flag = 2.0;
            }

            for (i = 0u; i < 3u; ++i) {
                generated_q[i] = sin(angle_now / 2.0) * axis[i];
            }
            generated_q[3] = cos(angle_now / 2.0);
            for (i = 0u; i < 4u; ++i) {
                generated_q_body[i] = generated_q[i];
            }

            rotation_matrix[0][0] = hold_q[3];
            rotation_matrix[0][1] = -hold_q[2];
            rotation_matrix[0][2] = hold_q[1];
            rotation_matrix[0][3] = hold_q[0];
            rotation_matrix[1][0] = hold_q[2];
            rotation_matrix[1][1] = hold_q[3];
            rotation_matrix[1][2] = -hold_q[0];
            rotation_matrix[1][3] = hold_q[1];
            rotation_matrix[2][0] = -hold_q[1];
            rotation_matrix[2][1] = hold_q[0];
            rotation_matrix[2][2] = hold_q[3];
            rotation_matrix[2][3] = hold_q[2];
            rotation_matrix[3][0] = -hold_q[0];
            rotation_matrix[3][1] = -hold_q[1];
            rotation_matrix[3][2] = -hold_q[2];
            rotation_matrix[3][3] = hold_q[3];

            for (i = 0u; i < 4u; ++i) {
                qt[i] = rotation_matrix[i][0] * generated_q_body[0] +
                        rotation_matrix[i][1] * generated_q_body[1] +
                        rotation_matrix[i][2] * generated_q_body[2] +
                        rotation_matrix[i][3] * generated_q_body[3];
            }
            norm = sqrt(qt[0] * qt[0] + qt[1] * qt[1] +
                        qt[2] * qt[2] + qt[3] * qt[3]);
            for (i = 0u; i < 4u; ++i) qt[i] /= norm;

            elapsed_s += sample_time_s;
            state->phase_flag = (int)phase_flag;
            for (i = 0u; i < 4u; ++i) guide_q[i] = qt[i];
            OmegaByDifference(qt, last_q, sample_time_s, guide_rate);
        }
        else {
            for (i = 0u; i < 4u; ++i) qt[i] = q_target[i];
            phase_flag = 2.0;
            for (i = 0u; i < 4u; ++i) guide_q[i] = qt[i];
            OmegaByDifference(qt, last_q, sample_time_s, guide_rate);
        }
        state->phase_flag = (int)phase_flag;
    }
    else {
        for (i = 0u; i < 4u; ++i) guide_q[i] = q_target[i];
        for (i = 0u; i < 3u; ++i) guide_rate[i] = 0.0;
    }

    if (phase_flag >= 1.0) {
        double elapsed = elapsed_s - sample_time_s;
        double progress_angle;
        double fraction;

        if (phase_flag >= 2.0) {
            elapsed = 2.0 * accel_time_s + coast_time_s;
        }
        if (elapsed < 0.0) elapsed = 0.0;
        if (elapsed <= accel_time_s) {
            progress_angle =
                0.5 * state->maneuver_acceleration_rad_s2 * elapsed * elapsed;
        }
        else if (elapsed <= accel_time_s + coast_time_s) {
            progress_angle =
                0.5 * state->maneuver_acceleration_rad_s2 * accel_time_s *
                    accel_time_s +
                state->maneuver_rate_rad_s * (elapsed - accel_time_s);
        }
        else if (elapsed <= 2.0 * accel_time_s + coast_time_s) {
            const double decel_time = elapsed - accel_time_s - coast_time_s;
            progress_angle =
                0.5 * state->maneuver_acceleration_rad_s2 * accel_time_s *
                    accel_time_s +
                state->maneuver_rate_rad_s * coast_time_s +
                state->maneuver_rate_rad_s * decel_time -
                0.5 * state->maneuver_acceleration_rad_s2 *
                    decel_time * decel_time;
        }
        else {
            progress_angle = state->initial_angle_rad;
        }
        fraction = state->initial_angle_rad > 1.0e-12 ?
            progress_angle / state->initial_angle_rad : 1.0;
        SlerpShortest(state->hold_quaternion, q_target, fraction, guide_q);
        if (phase_flag < 2.0) {
            OmegaByDifference(guide_q, last_q, sample_time_s, guide_rate);
        }
        else {
            for (i = 0u; i < 3u; ++i) guide_rate[i] = 0.0;
        }
        for (i = 0u; i < 4u; ++i) {
            state->last_quaternion[i] = guide_q[i];
        }
    }

    phase[0] = phase_flag;
    phase[1] = 0.0;
    phase[2] = 0.0;
    for (i = 0u; i < 4u; ++i) debug[i] = last_q[i];
    debug[4] = 0.0;
    debug[5] = 0.0;
    debug[6] = 0.0;
    debug[7] = 0.0;
}

void gnc_attitude_guidance_init(gnc_attitude_guidance_state *state)
{
    if (state != NULL) memset(state, 0, sizeof(*state));
}

static void UpdateElapsedTicks(gnc_attitude_guidance_state *state,
                               int previous_phase)
{
    if (state->phase_flag == (int)GNC_ATTITUDE_GUIDANCE_HOLD) {
        state->elapsed_ticks = 0u;
    }
    else if (previous_phase == (int)GNC_ATTITUDE_GUIDANCE_MANEUVER &&
             state->phase_flag == (int)GNC_ATTITUDE_GUIDANCE_MANEUVER &&
             state->elapsed_ticks < UINT64_MAX) {
        ++state->elapsed_ticks;
    }
}

int gnc_attitude_guidance_step(const gnc_attitude_guidance_params *params,
                               const double q_initial_bn[4],
                               const double q_target_bn[4],
                               gnc_attitude_guidance_state *state,
                               gnc_attitude_guidance_output *output)
{
    double raw_params[3];
    double qout[4];
    double wout[3];
    double phase[3];
    double debug[8];
    int previous_phase;
    uint64_t previous_elapsed_ticks;
    uint64_t accel_ticks;
    uint64_t coast_ticks;
    uint64_t planned_duration_ticks;
    size_t i;

    if (params == NULL || q_initial_bn == NULL ||
        q_target_bn == NULL || state == NULL || output == NULL) {
        return GNC_STATUS_BAD_ARGUMENT;
    }
    if (!isfinite(params->sample_time_s) || params->sample_time_s <= 0.0 ||
        !isfinite(params->accel_time_s) || params->accel_time_s <= 0.0 ||
        !isfinite(params->coast_time_s) || params->coast_time_s < 0.0) {
        return GNC_STATUS_BAD_ARGUMENT;
    }

    accel_ticks = DurationTicks(params->accel_time_s, params->sample_time_s);
    coast_ticks = DurationTicks(params->coast_time_s, params->sample_time_s);
    if (accel_ticks > (UINT64_MAX - coast_ticks) / 2u) {
        return GNC_STATUS_BAD_ARGUMENT;
    }
    planned_duration_ticks = 2u * accel_ticks + coast_ticks;
    raw_params[0] = params->sample_time_s;
    raw_params[1] = (double)accel_ticks * params->sample_time_s;
    raw_params[2] = (double)coast_ticks * params->sample_time_s;

    previous_phase = state->phase_flag;
    previous_elapsed_ticks = state->elapsed_ticks;
    ComputeGuidance(q_initial_bn, q_target_bn, raw_params, state,
                    qout, wout, phase, debug);
    UpdateElapsedTicks(state, previous_phase);
    if (previous_phase == (int)GNC_ATTITUDE_GUIDANCE_MANEUVER &&
        previous_elapsed_ticks >= planned_duration_ticks) {
        state->phase_flag = (int)GNC_ATTITUDE_GUIDANCE_COMPLETE;
        state->elapsed_ticks = planned_duration_ticks;
        phase[0] = (double)GNC_ATTITUDE_GUIDANCE_COMPLETE;
        for (i = 0u; i < 3u; ++i) wout[i] = 0.0;
    }

    for (i = 0u; i < 4u; ++i) output->q_ref_bn[i] = qout[i];
    for (i = 0u; i < 3u; ++i) {
        output->w_ref_rad_s[i] = wout[i];
        output->phase[i] = phase[i];
    }
    for (i = 0u; i < 8u; ++i) output->debug[i] = debug[i];
    output->elapsed_ticks = state->elapsed_ticks;
    output->planned_duration_ticks = planned_duration_ticks;
    output->planned_duration_s =
        (double)planned_duration_ticks * params->sample_time_s;
    if (phase[0] >= 2.0) {
        output->maneuver_phase = GNC_ATTITUDE_GUIDANCE_COMPLETE;
    }
    else if (phase[0] >= 1.0) {
        output->maneuver_phase = GNC_ATTITUDE_GUIDANCE_MANEUVER;
    }
    else {
        output->maneuver_phase = GNC_ATTITUDE_GUIDANCE_HOLD;
    }
    output->elapsed_time_s = output->maneuver_phase ==
        GNC_ATTITUDE_GUIDANCE_COMPLETE ? output->planned_duration_s :
        (output->maneuver_phase == GNC_ATTITUDE_GUIDANCE_MANEUVER ?
         fmin((double)state->elapsed_ticks * params->sample_time_s,
              output->planned_duration_s) : 0.0);
    output->progress_fraction = output->planned_duration_s > 0.0 ?
        output->elapsed_time_s / output->planned_duration_s : 1.0;
    output->maneuver_id = state->maneuver_id;
    output->maneuver_completed_event =
        output->maneuver_phase == GNC_ATTITUDE_GUIDANCE_COMPLETE &&
        !state->completion_reported;
    if (output->maneuver_completed_event) state->completion_reported = 1;
    output->replan_accepted = 0;
    return GNC_STATUS_OK;
}

int gnc_attitude_guidance_step_command(
    const gnc_attitude_guidance_params *params,
    const gnc_attitude_guidance_input *input,
    gnc_attitude_guidance_state *state,
    gnc_attitude_guidance_output *output)
{
    uint64_t previous_maneuver_id;
    int status;

    if (input == NULL || state == NULL || output == NULL ||
        (input->replan_requested != 0 && input->replan_requested != 1)) {
        return GNC_STATUS_BAD_ARGUMENT;
    }
    if (input->replan_requested) {
        previous_maneuver_id = state->maneuver_id;
        gnc_attitude_guidance_init(state);
        state->maneuver_id = previous_maneuver_id + UINT64_C(1);
    }
    status = gnc_attitude_guidance_step(params, input->q_initial_bn,
        input->q_target_bn, state, output);
    if (status != GNC_STATUS_OK) return status;
    output->replan_accepted = input->replan_requested;
    return GNC_STATUS_OK;
}
