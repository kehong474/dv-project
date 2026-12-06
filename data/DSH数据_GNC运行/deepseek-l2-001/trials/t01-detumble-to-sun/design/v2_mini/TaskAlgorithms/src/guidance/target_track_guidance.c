#include "gnc/guidance/target_track_guidance.h"

#include <math.h>
#include <stddef.h>
#include <string.h>

static void Cross(const double first[3], const double second[3],
                  double result[3])
{
    result[0] = first[1] * second[2] - first[2] * second[1];
    result[1] = first[2] * second[0] - first[0] * second[2];
    result[2] = first[0] * second[1] - first[1] * second[0];
}

static void EulerFromDcm(const double matrix[3][3],
                         const double previous_euler[3],
                         double euler[3])
{
    double candidate_a[3];
    double candidate_b[3];
    double error_a;
    double error_b;
    double cos_pitch;

    candidate_a[0] = asin(matrix[1][2]);
    candidate_b[0] = candidate_a[0];

    cos_pitch = cos(candidate_a[0]);
    if (cos_pitch > 0.0) {
        candidate_a[1] = atan2(-matrix[0][2], matrix[2][2]);
        candidate_a[2] = atan2(-matrix[1][0], matrix[1][1]);
    }
    else if (cos_pitch < 0.0) {
        candidate_a[1] = atan2(matrix[0][2], -matrix[2][2]);
        candidate_a[2] = atan2(matrix[1][0], -matrix[1][1]);
    }
    else {
        candidate_a[1] = previous_euler[1];
        candidate_a[2] = previous_euler[2];
    }

    cos_pitch = cos(candidate_b[0]);
    if (cos_pitch > 0.0) {
        candidate_b[1] = atan2(-matrix[0][2], matrix[2][2]);
        candidate_b[2] = atan2(-matrix[1][0], matrix[1][1]);
    }
    else if (cos_pitch < 0.0) {
        candidate_b[1] = atan2(matrix[0][2], -matrix[2][2]);
        candidate_b[2] = atan2(matrix[1][0], -matrix[1][1]);
    }
    else {
        candidate_b[1] = previous_euler[1];
        candidate_b[2] = previous_euler[2];
    }

    error_a = (candidate_a[0] - previous_euler[0]) *
              (candidate_a[0] - previous_euler[0]) +
              (candidate_a[1] - previous_euler[1]) *
              (candidate_a[1] - previous_euler[1]) +
              (candidate_a[2] - previous_euler[2]) *
              (candidate_a[2] - previous_euler[2]);
    error_b = (candidate_b[0] - previous_euler[0]) *
              (candidate_b[0] - previous_euler[0]) +
              (candidate_b[1] - previous_euler[1]) *
              (candidate_b[1] - previous_euler[1]) +
              (candidate_b[2] - previous_euler[2]) *
              (candidate_b[2] - previous_euler[2]);
    if (error_a > error_b) {
        memcpy(euler, candidate_b, sizeof(candidate_b));
    }
    else {
        memcpy(euler, candidate_a, sizeof(candidate_a));
    }
}

void gnc_target_track_guidance_init(gnc_target_track_guidance_state *state)
{
    if (state == NULL) return;
    memset(state, 0, sizeof(*state));
    state->last_target_quaternion[3] = 1.0;
}

static double VectorNorm3(const double vector[3])
{
    return sqrt(vector[0] * vector[0] + vector[1] * vector[1] +
                vector[2] * vector[2]);
}

static int Normalize3(double vector[3])
{
    const double norm = VectorNorm3(vector);
    size_t i;

    if (!isfinite(norm) || norm <= 1.0e-12) return 0;
    for (i = 0u; i < 3u; ++i) vector[i] /= norm;
    return 1;
}

static int RobustDcmToQuaternion(const double matrix[3][3], double q[4])
{
    double candidate[4];
    double norm;
    size_t largest = 0u;
    size_t i;

    candidate[0] = 1.0 + matrix[0][0] - matrix[1][1] - matrix[2][2];
    candidate[1] = 1.0 - matrix[0][0] + matrix[1][1] - matrix[2][2];
    candidate[2] = 1.0 - matrix[0][0] - matrix[1][1] + matrix[2][2];
    candidate[3] = 1.0 + matrix[0][0] + matrix[1][1] + matrix[2][2];
    for (i = 1u; i < 4u; ++i) {
        if (candidate[i] > candidate[largest]) largest = i;
    }
    if (!isfinite(candidate[largest]) || candidate[largest] <= 1.0e-15) {
        return 0;
    }
    q[largest] = 0.5 * sqrt(candidate[largest]);
    if (largest == 0u) {
        q[1] = (matrix[0][1] + matrix[1][0]) / (4.0 * q[0]);
        q[2] = (matrix[0][2] + matrix[2][0]) / (4.0 * q[0]);
        q[3] = (matrix[1][2] - matrix[2][1]) / (4.0 * q[0]);
    }
    else if (largest == 1u) {
        q[0] = (matrix[0][1] + matrix[1][0]) / (4.0 * q[1]);
        q[2] = (matrix[1][2] + matrix[2][1]) / (4.0 * q[1]);
        q[3] = (matrix[2][0] - matrix[0][2]) / (4.0 * q[1]);
    }
    else if (largest == 2u) {
        q[0] = (matrix[0][2] + matrix[2][0]) / (4.0 * q[2]);
        q[1] = (matrix[1][2] + matrix[2][1]) / (4.0 * q[2]);
        q[3] = (matrix[0][1] - matrix[1][0]) / (4.0 * q[2]);
    }
    else {
        q[0] = (matrix[1][2] - matrix[2][1]) / (4.0 * q[3]);
        q[1] = (matrix[2][0] - matrix[0][2]) / (4.0 * q[3]);
        q[2] = (matrix[0][1] - matrix[1][0]) / (4.0 * q[3]);
    }
    norm = sqrt(q[0] * q[0] + q[1] * q[1] + q[2] * q[2] + q[3] * q[3]);
    if (!isfinite(norm) || norm <= 1.0e-12) return 0;
    for (i = 0u; i < 4u; ++i) q[i] /= norm;
    return 1;
}

int gnc_target_track_guidance_step(
    const gnc_target_track_guidance_input *input,
    const gnc_target_track_guidance_params *params,
    gnc_target_track_guidance_state *state,
    gnc_target_track_guidance_output *output)
{
    gnc_target_track_guidance_state next_state;
    gnc_target_track_guidance_output next_output;
    double los_i2[3] = {0.0, 0.0, 0.0};
    double reference_axis[3] = {1.0, 0.0, 0.0};
    double x_axis[3];
    double z_axis[3];
    double matrix[3][3];
    double derivative[4];
    double omega[4][4];
    double dot = 0.0;
    size_t i;
    size_t row;

    if (input == NULL || params == NULL || state == NULL || output == NULL ||
        !isfinite(input->sample_time_s) || input->sample_time_s <= 0.0 ||
        !isfinite(params->sample_time_s) || params->sample_time_s <= 0.0 ||
        fabs(input->sample_time_s - params->sample_time_s) > 1.0e-12) {
        return GNC_STATUS_BAD_ARGUMENT;
    }
    for (i = 0u; i < 3u; ++i) {
        if (!isfinite(input->relative_position_n_m[i]))
            return GNC_STATUS_BAD_ARGUMENT;
        for (row = 0u; row < 3u; ++row) {
            los_i2[i] += params->carrier_c_i2n_row_major[3u * i + row] *
                         input->relative_position_n_m[row];
        }
    }
    for (i = 0u; i < 9u; ++i) {
        if (!isfinite(params->carrier_c_i2n_row_major[i]))
            return GNC_STATUS_BAD_ARGUMENT;
    }
    if (!Normalize3(los_i2)) return GNC_STATUS_BAD_ARGUMENT;

    if (fabs(los_i2[0]) > 0.9) {
        size_t least_aligned = 0u;
        if (fabs(los_i2[1]) < fabs(los_i2[least_aligned])) least_aligned = 1u;
        if (fabs(los_i2[2]) < fabs(los_i2[least_aligned])) least_aligned = 2u;
        reference_axis[0] = reference_axis[1] = reference_axis[2] = 0.0;
        reference_axis[least_aligned] = 1.0;
    }
    Cross(reference_axis, los_i2, z_axis);
    if (!Normalize3(z_axis)) return GNC_STATUS_BAD_ARGUMENT;
    Cross(los_i2, z_axis, x_axis);
    if (!Normalize3(x_axis)) return GNC_STATUS_BAD_ARGUMENT;
    for (i = 0u; i < 3u; ++i) {
        matrix[0][i] = x_axis[i];
        matrix[1][i] = los_i2[i];
        matrix[2][i] = z_axis[i];
    }
    if (!RobustDcmToQuaternion(matrix, next_output.target_q_i2_scalar_last)) {
        return GNC_STATUS_BAD_ARGUMENT;
    }

    next_state = *state;
    if (state->reference_initialized) {
        for (i = 0u; i < 4u; ++i) {
            dot += next_output.target_q_i2_scalar_last[i] *
                   state->last_target_quaternion[i];
        }
        if (dot < 0.0) {
            for (i = 0u; i < 4u; ++i) {
                next_output.target_q_i2_scalar_last[i] =
                    -next_output.target_q_i2_scalar_last[i];
            }
        }
        for (i = 0u; i < 4u; ++i) {
            derivative[i] = (next_output.target_q_i2_scalar_last[i] -
                             state->last_target_quaternion[i]) /
                            params->sample_time_s;
        }
        omega[0][0] = next_output.target_q_i2_scalar_last[3];
        omega[0][1] = next_output.target_q_i2_scalar_last[2];
        omega[0][2] = -next_output.target_q_i2_scalar_last[1];
        omega[0][3] = -next_output.target_q_i2_scalar_last[0];
        omega[1][0] = -next_output.target_q_i2_scalar_last[2];
        omega[1][1] = next_output.target_q_i2_scalar_last[3];
        omega[1][2] = next_output.target_q_i2_scalar_last[0];
        omega[1][3] = -next_output.target_q_i2_scalar_last[1];
        omega[2][0] = next_output.target_q_i2_scalar_last[1];
        omega[2][1] = -next_output.target_q_i2_scalar_last[0];
        omega[2][2] = next_output.target_q_i2_scalar_last[3];
        omega[2][3] = -next_output.target_q_i2_scalar_last[2];
        for (row = 0u; row < 3u; ++row) {
            next_output.target_rate_i2_rad_s[row] = 0.0;
            for (i = 0u; i < 4u; ++i) {
                next_output.target_rate_i2_rad_s[row] +=
                    2.0 * omega[row][i] * derivative[i];
            }
        }
    }
    else {
        for (i = 0u; i < 3u; ++i)
            next_output.target_rate_i2_rad_s[i] = 0.0;
        next_state.reference_initialized = 1;
    }

    EulerFromDcm(matrix, next_state.last_euler_inertia_target,
                 next_output.target_euler_i2_rad);
    next_output.euler_aux = 0.0;
    for (i = 0u; i < 4u; ++i) {
        next_state.last_target_quaternion[i] =
            next_output.target_q_i2_scalar_last[i];
    }
    for (i = 0u; i < 3u; ++i) {
        next_state.last_euler_inertia_target[i] =
            next_output.target_euler_i2_rad[i];
    }
    if (next_state.follow_ticks < UINT64_MAX) ++next_state.follow_ticks;
    *state = next_state;
    *output = next_output;
    return GNC_STATUS_OK;
}
