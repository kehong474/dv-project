#include "gnc/sensing_and_estimation/ad_gyro_jifen_qbinew.h"

#include <math.h>
#include <stddef.h>
#include <string.h>

#include "sensing_math.h"

static int NormalizeQuaternionStrict(const double source[4], double result[4])
{
    double norm;
    size_t i;

    if (!GncSensingFiniteN(source, 4u)) return 0;
    norm = hypot(hypot(source[0], source[1]), hypot(source[2], source[3]));
    if (!isfinite(norm) || norm <= 1.0e-15) return 0;
    for (i = 0u; i < 4u; ++i) result[i] = source[i] / norm;
    return 1;
}

static void CanonicalQuaternionToMatrix(const double q[4], double matrix[3][3])
{
    matrix[0][0] = q[0] * q[0] - q[1] * q[1] -
                   q[2] * q[2] + q[3] * q[3];
    matrix[0][1] = 2.0 * (q[0] * q[1] + q[2] * q[3]);
    matrix[0][2] = 2.0 * (q[0] * q[2] - q[1] * q[3]);
    matrix[1][0] = 2.0 * (q[0] * q[1] - q[2] * q[3]);
    matrix[1][1] = -q[0] * q[0] + q[1] * q[1] -
                   q[2] * q[2] + q[3] * q[3];
    matrix[1][2] = 2.0 * (q[1] * q[2] + q[0] * q[3]);
    matrix[2][0] = 2.0 * (q[0] * q[2] + q[1] * q[3]);
    matrix[2][1] = 2.0 * (q[1] * q[2] - q[0] * q[3]);
    matrix[2][2] = -q[0] * q[0] - q[1] * q[1] +
                   q[2] * q[2] + q[3] * q[3];
}

static void CanonicalMatrixTranspose(const double input[3][3],
                                   double output[3][3])
{
    size_t i;
    size_t j;

    for (i = 0u; i < 3u; ++i)
        for (j = 0u; j < 3u; ++j) output[i][j] = input[j][i];
}

static void CanonicalMatrixProduct(const double left[3][3],
                                 const double right[3][3],
                                 double result[3][3])
{
    size_t i;
    size_t j;
    size_t k;

    for (i = 0u; i < 3u; ++i)
        for (j = 0u; j < 3u; ++j) {
            result[i][j] = 0.0;
            for (k = 0u; k < 3u; ++k)
                result[i][j] += left[i][k] * right[k][j];
        }
}

static void CanonicalEulerFromMatrix(const double matrix[3][3],
                                   const double euler_last[3],
                                   double euler[3])
{
    double euler_a[3];
    double euler_b[3];
    double temp_a;
    double temp_b;

    euler_a[0] = asin(matrix[1][2]);
    euler_b[0] = euler_a[0];
    temp_a = cos(euler_a[0]);
    if (temp_a > 0.0) {
        euler_a[1] = atan2(-matrix[0][2], matrix[2][2]);
        euler_a[2] = atan2(-matrix[1][0], matrix[1][1]);
    }
    else if (temp_a < 0.0) {
        euler_a[1] = atan2(matrix[0][2], -matrix[2][2]);
        euler_a[2] = atan2(matrix[1][0], -matrix[1][1]);
    }
    else {
        euler_a[1] = euler_last[1];
        euler_a[2] = euler_last[2];
    }
    temp_b = cos(euler_b[0]);
    if (temp_b > 0.0) {
        euler_b[1] = atan2(-matrix[0][2], matrix[2][2]);
        euler_b[2] = atan2(-matrix[1][0], matrix[1][1]);
    }
    else if (temp_b < 0.0) {
        euler_b[1] = atan2(matrix[0][2], -matrix[2][2]);
        euler_b[2] = atan2(matrix[1][0], -matrix[1][1]);
    }
    else {
        euler_b[1] = euler_last[1];
        euler_b[2] = euler_last[2];
    }
    temp_a = (euler_a[0] - euler_last[0]) *
                 (euler_a[0] - euler_last[0]) +
             (euler_a[1] - euler_last[1]) *
                 (euler_a[1] - euler_last[1]) +
             (euler_a[2] - euler_last[2]) *
                 (euler_a[2] - euler_last[2]);
    temp_b = (euler_b[0] - euler_last[0]) *
                 (euler_b[0] - euler_last[0]) +
             (euler_b[1] - euler_last[1]) *
                 (euler_b[1] - euler_last[1]) +
             (euler_b[2] - euler_last[2]) *
                 (euler_b[2] - euler_last[2]);
    if (temp_a > temp_b) {
        euler[0] = euler_b[0];
        euler[1] = euler_b[1];
        euler[2] = euler_b[2];
    }
    else {
        euler[0] = euler_a[0];
        euler[1] = euler_a[1];
        euler[2] = euler_a[2];
    }
}

static int CanonicalMatrixToQuaternion(const double last_q[4],
                                     const double matrix[3][3],
                                     double q[4])
{
    double q0;
    double q1;
    double q2;
    double q3;
    double norm;
    double temp1;
    double temp2;

    q0 = 0.5 * sqrt(1.0 + matrix[0][0] - matrix[1][1] -
                    matrix[2][2]);
    q1 = 0.5 * sqrt(1.0 - matrix[0][0] + matrix[1][1] -
                    matrix[2][2]);
    q2 = 0.5 * sqrt(1.0 - matrix[0][0] - matrix[1][1] +
                    matrix[2][2]);
    q3 = 0.5 * sqrt(1.0 + matrix[0][0] + matrix[1][1] +
                    matrix[2][2]);
    if (fabs(q0) > fabs(q1) && fabs(q0) > fabs(q2) &&
        fabs(q0) > fabs(q3)) {
        temp1 = (q0 - last_q[0]) * (q0 - last_q[0]);
        temp2 = (-q0 - last_q[0]) * (-q0 - last_q[0]);
        if (temp2 < temp1) q0 = -q0;
        q1 = (matrix[0][1] + matrix[1][0]) / (4.0 * q0);
        q2 = (matrix[0][2] + matrix[2][0]) / (4.0 * q0);
        q3 = (matrix[1][2] + matrix[2][1]) / (4.0 * q0);
    }
    else if (fabs(q1) > fabs(q0) && fabs(q1) > fabs(q2) &&
             fabs(q1) > fabs(q3)) {
        temp1 = (q1 - last_q[1]) * (q1 - last_q[1]);
        temp2 = (-q1 - last_q[1]) * (-q1 - last_q[1]);
        if (temp2 < temp1) q1 = -q1;
        q0 = (matrix[0][1] + matrix[1][0]) / (4.0 * q1);
        q2 = (matrix[1][2] + matrix[2][1]) / (4.0 * q1);
        q3 = (matrix[2][0] - matrix[0][2]) / (4.0 * q1);
    }
    else if (fabs(q2) > fabs(q1) && fabs(q2) > fabs(q0) &&
             fabs(q2) > fabs(q3)) {
        temp1 = (q2 - last_q[2]) * (q2 - last_q[2]);
        temp2 = (-q2 - last_q[2]) * (-q2 - last_q[2]);
        if (temp2 < temp1) q2 = -q2;
        q0 = (matrix[0][2] + matrix[2][0]) / (4.0 * q2);
        q1 = (matrix[1][2] + matrix[2][1]) / (4.0 * q2);
        q3 = (matrix[0][1] - matrix[1][0]) / (4.0 * q2);
    }
    else {
        temp1 = (q3 - last_q[3]) * (q3 - last_q[3]);
        temp2 = (-q3 - last_q[3]) * (-q3 - last_q[3]);
        if (temp2 < temp1) q3 = -q3;
        q0 = (matrix[1][2] - matrix[2][1]) / (4.0 * q3);
        q1 = (matrix[2][0] - matrix[0][2]) / (4.0 * q3);
        q2 = (matrix[0][1] - matrix[1][0]) / (4.0 * q3);
    }
    norm = sqrt(q0 * q0 + q1 * q1 + q2 * q2 + q3 * q3);
    if (!(norm > GNC_SENSING_CANONICAL_FZERO) || !isfinite(norm)) return 0;
    q[0] = q0 / norm;
    q[1] = q1 / norm;
    q[2] = q2 / norm;
    q[3] = q3 / norm;
    return GncSensingFiniteN(q, 4u);
}

static int CanonicalTransform(const double matrix[3][3],
                            const double vector[3], double result[3])
{
    size_t row;

    for (row = 0u; row < 3u; ++row) {
        result[row] = vector[0] * matrix[row][0] +
                      vector[1] * matrix[row][1] +
                      vector[2] * matrix[row][2];
    }
    return GncSensingFiniteN(result, 3u);
}

void gnc_ad_gyro_jifen_qbinew_init(
    gnc_ad_gyro_jifen_qbinew_state *state)
{
    if (state == NULL) return;
    memset(state, 0, sizeof(*state));
    state->last_q_bo_scalar_last[3] = 1.0;
    state->gyro_integrated_q_bi_scalar_last[3] = 1.0;
}

int gnc_ad_gyro_jifen_qbinew_step(
    const gnc_ad_gyro_jifen_qbinew_input *input,
    const gnc_ad_gyro_jifen_qbinew_params *params,
    gnc_ad_gyro_jifen_qbinew_state *state,
    gnc_ad_gyro_jifen_qbinew_output *output)
{
    gnc_ad_gyro_jifen_qbinew_state next;
    gnc_ad_gyro_jifen_qbinew_output candidate;
    double q_pre[4];
    double q_est[4];
    double q_bi[4];
    double q_bo[4];
    double c_oi[3][3];
    double c_io[3][3];
    double c_bi[3][3];
    double c_bo[3][3];
    double omega[4][4];
    double cos_theta;
    double sin_theta;
    double omega_norm;
    double q_norm;
    double orbit_rate_b[3];
    const double euler_last[3] = {0.0, 0.0, 0.0};
    size_t i;
    size_t j;

    if (input == NULL || params == NULL || state == NULL || output == NULL ||
        !isfinite(params->sample_time_s) || params->sample_time_s <= 0.0 ||
        !GncSensingFiniteN(input->gyro_rate_b_rad_s, 3u) ||
        !GncSensingFiniteN(input->c_oi_row_major, 9u) ||
        !GncSensingFiniteN(input->orbit_angular_rate_o_rad_s, 3u))
        return GNC_STATUS_BAD_ARGUMENT;

    next = *state;
    if (next.initialization_count < 2) {
        if (!NormalizeQuaternionStrict(input->reference_q_bi_scalar_last,
                                       q_pre))
            return GNC_STATUS_BAD_ARGUMENT;
        next.initialization_count += 1;
    }
    else {
        memcpy(q_pre, next.gyro_integrated_q_bi_scalar_last,
               sizeof(q_pre));
        if (next.initialization_count < 10)
            next.initialization_count += 1;
    }

    omega_norm = GncSensingNorm3(input->gyro_rate_b_rad_s);
    cos_theta = cos(omega_norm * params->sample_time_s / 2.0);
    sin_theta = sin(omega_norm * params->sample_time_s / 2.0);
    if (omega_norm <= 1.0e-15) {
        memcpy(q_est, q_pre, sizeof(q_est));
    }
    else {
        omega[0][0] = 0.0;
        omega[0][1] = input->gyro_rate_b_rad_s[2] / omega_norm;
        omega[0][2] = -input->gyro_rate_b_rad_s[1] / omega_norm;
        omega[0][3] = input->gyro_rate_b_rad_s[0] / omega_norm;
        omega[1][0] = -input->gyro_rate_b_rad_s[2] / omega_norm;
        omega[1][1] = 0.0;
        omega[1][2] = input->gyro_rate_b_rad_s[0] / omega_norm;
        omega[1][3] = input->gyro_rate_b_rad_s[1] / omega_norm;
        omega[2][0] = input->gyro_rate_b_rad_s[1] / omega_norm;
        omega[2][1] = -input->gyro_rate_b_rad_s[0] / omega_norm;
        omega[2][2] = 0.0;
        omega[2][3] = input->gyro_rate_b_rad_s[2] / omega_norm;
        omega[3][0] = -input->gyro_rate_b_rad_s[0] / omega_norm;
        omega[3][1] = -input->gyro_rate_b_rad_s[1] / omega_norm;
        omega[3][2] = -input->gyro_rate_b_rad_s[2] / omega_norm;
        omega[3][3] = 0.0;
        for (i = 0u; i < 4u; ++i) {
            q_est[i] = cos_theta * q_pre[i];
            for (j = 0u; j < 4u; ++j)
                if (j != i) q_est[i] +=
                    sin_theta * omega[i][j] * q_pre[j];
        }
    }
    q_norm = sqrt(q_est[0] * q_est[0] + q_est[1] * q_est[1] +
                  q_est[2] * q_est[2] + q_est[3] * q_est[3]);
    if (!(q_norm > GNC_SENSING_CANONICAL_FZERO) || !isfinite(q_norm))
        return GNC_STATUS_BAD_ARGUMENT;
    for (i = 0u; i < 4u; ++i) q_bi[i] = q_est[i] / q_norm;

    for (i = 0u; i < 3u; ++i)
        for (j = 0u; j < 3u; ++j)
            c_oi[i][j] = input->c_oi_row_major[3u * i + j];
    CanonicalQuaternionToMatrix(q_bi, c_bi);
    CanonicalMatrixTranspose(c_oi, c_io);
    CanonicalMatrixProduct(c_bi, c_io, c_bo);
    CanonicalEulerFromMatrix(c_bi, euler_last, candidate.euler_321_rad[0]);
    CanonicalEulerFromMatrix(c_bo, euler_last, candidate.euler_321_rad[1]);
    if (!CanonicalMatrixToQuaternion(next.last_q_bo_scalar_last, c_bo, q_bo))
        return GNC_STATUS_BAD_ARGUMENT;
    memcpy(candidate.q_bi_scalar_last, q_bi, sizeof(q_bi));
    memcpy(candidate.q_bo_scalar_last, q_bo, sizeof(q_bo));
    memcpy(next.gyro_integrated_q_bi_scalar_last, q_bi, sizeof(q_bi));
    memcpy(next.last_q_bo_scalar_last, q_bo, sizeof(q_bo));

    if (!CanonicalTransform(c_bo, input->orbit_angular_rate_o_rad_s,
                          orbit_rate_b))
        return GNC_STATUS_BAD_ARGUMENT;
    for (i = 0u; i < 3u; ++i) {
        candidate.angular_rate_b_rad_s[0][i] =
            input->gyro_rate_b_rad_s[i];
        candidate.angular_rate_b_rad_s[1][i] =
            input->gyro_rate_b_rad_s[i] - orbit_rate_b[i];
    }
    if (!GncSensingFiniteN(candidate.euler_321_rad[0], 3u) ||
        !GncSensingFiniteN(candidate.euler_321_rad[1], 3u))
        return GNC_STATUS_BAD_ARGUMENT;

    *state = next;
    *output = candidate;
    return GNC_STATUS_OK;
}
