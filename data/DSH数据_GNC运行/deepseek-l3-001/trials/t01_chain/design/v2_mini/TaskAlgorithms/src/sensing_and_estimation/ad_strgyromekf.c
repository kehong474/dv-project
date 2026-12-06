#include "gnc/sensing_and_estimation/ad_strgyromekf.h"

#include <math.h>
#include <stddef.h>
#include <string.h>

#define MEKF_EPS 1.0e-14

static int FiniteVector(const double *values, size_t count)
{
    size_t i;

    for (i = 0u; i < count; ++i) {
        if (!isfinite(values[i])) return 0;
    }
    return 1;
}

static int NormalizeQuaternion(const double source[4], double result[4])
{
    double norm;
    size_t i;

    if (!FiniteVector(source, 4u)) return 0;
    norm = hypot(hypot(source[0], source[1]), hypot(source[2], source[3]));
    if (!(norm > MEKF_EPS) || !isfinite(norm)) return 0;
    for (i = 0u; i < 4u; ++i) result[i] = source[i] / norm;
    return 1;
}

static void QuaternionProduct(const double left[4], const double right[4],
                              double result[4])
{
    result[0] = left[3] * right[0] + right[3] * left[0] +
                left[1] * right[2] - left[2] * right[1];
    result[1] = left[3] * right[1] + right[3] * left[1] +
                left[2] * right[0] - left[0] * right[2];
    result[2] = left[3] * right[2] + right[3] * left[2] +
                left[0] * right[1] - left[1] * right[0];
    result[3] = left[3] * right[3] - left[0] * right[0] -
                left[1] * right[1] - left[2] * right[2];
}

/* Keep the emitted q_bn in the principal hemisphere (scalar part >= 0), the
 * same convention 42 applies to qbn before it is published. */
static void RectifyQuaternion(double q[4])
{
    size_t i;

    if (q[3] < 0.0)
        for (i = 0u; i < 4u; ++i) q[i] = -q[i];
}

static void RotationVectorQuaternion(const double vector[3], double q[4])
{
    double angle = hypot(hypot(vector[0], vector[1]), vector[2]);
    double scale;
    size_t i;

    if (angle < 1.0e-8)
        scale = 0.5 - angle * angle / 48.0;
    else
        scale = sin(0.5 * angle) / angle;
    for (i = 0u; i < 3u; ++i) q[i] = scale * vector[i];
    q[3] = cos(0.5 * angle);
}

static int InvertSymmetric3(const double matrix[3][3], double inverse[3][3])
{
    double scale = fabs(matrix[0][0]) + fabs(matrix[1][1]) +
                   fabs(matrix[2][2]);
    double a[3][3];
    size_t i;
    size_t j;
    size_t k;

    if (!(scale > 0.0) || !FiniteVector(&matrix[0][0], 9u)) return 0;
    memcpy(a, matrix, sizeof(a));
    memset(inverse, 0, 9u * sizeof(double));
    for (i = 0u; i < 3u; ++i) inverse[i][i] = 1.0;
    for (i = 0u; i < 3u; ++i) {
        size_t pivot = i;
        double pivot_abs = fabs(a[i][i]);
        for (j = i + 1u; j < 3u; ++j) {
            if (fabs(a[j][i]) > pivot_abs) {
                pivot = j;
                pivot_abs = fabs(a[j][i]);
            }
        }
        if (!(pivot_abs > 1.0e-14 * scale)) return 0;
        if (pivot != i) {
            for (k = 0u; k < 3u; ++k) {
                double temporary = a[i][k];
                a[i][k] = a[pivot][k];
                a[pivot][k] = temporary;
                temporary = inverse[i][k];
                inverse[i][k] = inverse[pivot][k];
                inverse[pivot][k] = temporary;
            }
        }
        {
            const double divisor = a[i][i];
            for (k = 0u; k < 3u; ++k) {
                a[i][k] /= divisor;
                inverse[i][k] /= divisor;
            }
        }
        for (j = 0u; j < 3u; ++j) {
            double factor;
            if (j == i) continue;
            factor = a[j][i];
            for (k = 0u; k < 3u; ++k) {
                a[j][k] -= factor * a[i][k];
                inverse[j][k] -= factor * inverse[i][k];
            }
        }
    }
    return FiniteVector(&inverse[0][0], 9u);
}

void gnc_ad_strgyromekf_init(gnc_ad_strgyromekf_state *state)
{
    if (state == NULL) return;
    memset(state, 0, sizeof(*state));
    state->q_bn_scalar_last[3] = 1.0;
}

int gnc_ad_strgyromekf_reseed(
    const double q_bn_scalar_last[4],
    const double gyro_bias_b_rad_s[3],
    const gnc_ad_strgyromekf_params *params,
    gnc_ad_strgyromekf_state *state)
{
    gnc_ad_strgyromekf_state next;
    size_t i;

    if (q_bn_scalar_last == NULL || gyro_bias_b_rad_s == NULL ||
        params == NULL || state == NULL ||
        !NormalizeQuaternion(q_bn_scalar_last, next.q_bn_scalar_last) ||
        !FiniteVector(gyro_bias_b_rad_s, 3u) ||
        !FiniteVector(params->initial_attitude_variance_rad2, 3u) ||
        !FiniteVector(params->initial_bias_variance_rad2_s2, 3u))
        return GNC_STATUS_BAD_ARGUMENT;
    memset(next.covariance, 0, sizeof(next.covariance));
    for (i = 0u; i < 3u; ++i) {
        if (params->initial_attitude_variance_rad2[i] < 0.0 ||
            params->initial_bias_variance_rad2_s2[i] < 0.0)
            return GNC_STATUS_BAD_ARGUMENT;
        next.covariance[i][i] = params->initial_attitude_variance_rad2[i];
        next.covariance[i + 3u][i + 3u] =
            params->initial_bias_variance_rad2_s2[i];
    }
    memcpy(next.gyro_bias_b_rad_s, gyro_bias_b_rad_s,
           sizeof(next.gyro_bias_b_rad_s));
    RectifyQuaternion(next.q_bn_scalar_last);
    next.initialized = 1;
    *state = next;
    return GNC_STATUS_OK;
}

int gnc_ad_strgyromekf_step(
    const gnc_ad_strgyromekf_input *input,
    const gnc_ad_strgyromekf_params *params,
    gnc_ad_strgyromekf_state *state,
    gnc_ad_strgyromekf_output *output)
{
    gnc_ad_strgyromekf_state next;
    double phi[6][6] = {{0.0}};
    double propagated[6][6] = {{0.0}};
    double temporary[6][6] = {{0.0}};
    double omega[3];
    double rotation[3];
    double dq[4];
    double q_work[4];
    size_t i;
    size_t j;
    size_t k;

    if (input == NULL || params == NULL || state == NULL || output == NULL ||
        !(params->sample_time_s > 0.0) ||
        !isfinite(params->sample_time_s) ||
        !(params->gyro_angle_random_walk_rad_sqrt_s >= 0.0) ||
        !(params->gyro_bias_random_walk_rad_s2_sqrt_hz >= 0.0) ||
        !FiniteVector(input->gyro_rate_b_rad_s, 3u) ||
        !FiniteVector(params->star_tracker_noise_rad, 3u) ||
        !FiniteVector(params->initial_bias_b_rad_s, 3u) ||
        !FiniteVector(params->initial_attitude_variance_rad2, 3u) ||
        !FiniteVector(params->initial_bias_variance_rad2_s2, 3u))
        return GNC_STATUS_BAD_ARGUMENT;
    for (i = 0u; i < 3u; ++i) {
        if (!(params->star_tracker_noise_rad[i] > 0.0) ||
            !(params->initial_attitude_variance_rad2[i] >= 0.0) ||
            !(params->initial_bias_variance_rad2_s2[i] >= 0.0))
            return GNC_STATUS_BAD_ARGUMENT;
    }

    next = *state;
    memset(output, 0, sizeof(*output));
    if (!next.initialized) {
        if (!input->star_tracker_valid ||
            gnc_ad_strgyromekf_reseed(input->star_q_bn_scalar_last,
                params->initial_bias_b_rad_s, params, &next) !=
                GNC_STATUS_OK)
            return GNC_STATUS_BAD_ARGUMENT;
        output->measurement_used = 1;
    }

    for (i = 0u; i < 3u; ++i) {
        omega[i] = input->gyro_rate_b_rad_s[i] -
                   next.gyro_bias_b_rad_s[i];
        rotation[i] = omega[i] * params->sample_time_s;
    }
    RotationVectorQuaternion(rotation, dq);
    QuaternionProduct(next.q_bn_scalar_last, dq, q_work);
    if (!NormalizeQuaternion(q_work, next.q_bn_scalar_last))
        return GNC_STATUS_BAD_ARGUMENT;
    RectifyQuaternion(next.q_bn_scalar_last);

    for (i = 0u; i < 6u; ++i) phi[i][i] = 1.0;
    phi[0][1] = omega[2] * params->sample_time_s;
    phi[0][2] = -omega[1] * params->sample_time_s;
    phi[1][0] = -omega[2] * params->sample_time_s;
    phi[1][2] = omega[0] * params->sample_time_s;
    phi[2][0] = omega[1] * params->sample_time_s;
    phi[2][1] = -omega[0] * params->sample_time_s;
    for (i = 0u; i < 3u; ++i)
        phi[i][i + 3u] = -params->sample_time_s;
    for (i = 0u; i < 6u; ++i)
        for (j = 0u; j < 6u; ++j)
            for (k = 0u; k < 6u; ++k)
                temporary[i][j] +=
                    phi[i][k] * next.covariance[k][j];
    for (i = 0u; i < 6u; ++i)
        for (j = 0u; j < 6u; ++j)
            for (k = 0u; k < 6u; ++k)
                propagated[i][j] += temporary[i][k] * phi[j][k];
    for (i = 0u; i < 3u; ++i) {
        propagated[i][i] +=
            params->gyro_angle_random_walk_rad_sqrt_s *
            params->gyro_angle_random_walk_rad_sqrt_s *
            params->sample_time_s;
        propagated[i + 3u][i + 3u] +=
            params->gyro_bias_random_walk_rad_s2_sqrt_hz *
            params->gyro_bias_random_walk_rad_s2_sqrt_hz *
            params->sample_time_s;
    }

    if (input->star_tracker_valid) {
        double q_measurement[4];
        double q_conjugate[4];
        double q_error[4];
        double innovation[3];
        double innovation_covariance[3][3];
        double inverse[3][3];
        double gain[6][3] = {{0.0}};
        double correction[6] = {0.0};
        double a[6][6] = {{0.0}};
        double joseph[6][6] = {{0.0}};
        double ap[6][6] = {{0.0}};
        double q_correction[4];
        double dot = 0.0;

        if (!NormalizeQuaternion(input->star_q_bn_scalar_last,
                                 q_measurement))
            return GNC_STATUS_BAD_ARGUMENT;
        for (i = 0u; i < 4u; ++i)
            dot += q_measurement[i] * next.q_bn_scalar_last[i];
        if (dot < 0.0)
            for (i = 0u; i < 4u; ++i) q_measurement[i] = -q_measurement[i];
        /* The covariance is propagated for the body-frame (right) attitude
         * error q_meas = q_pred * dq(err), so the innovation must use the
         * same frame: dq(err) = conj(q_pred) * q_meas. Mixing this with the
         * navigation-frame error rotates the update by q_bn and makes the
         * bias estimate wander (see gnc/tests/mekf_42). */
        for (i = 0u; i < 3u; ++i)
            q_conjugate[i] = -next.q_bn_scalar_last[i];
        q_conjugate[3] = next.q_bn_scalar_last[3];
        QuaternionProduct(q_conjugate, q_measurement, q_error);
        if (q_error[3] < 0.0)
            for (i = 0u; i < 4u; ++i) q_error[i] = -q_error[i];
        for (i = 0u; i < 3u; ++i) {
            innovation[i] = 2.0 * q_error[i];
            output->innovation_rad[i] = innovation[i];
            for (j = 0u; j < 3u; ++j)
                innovation_covariance[i][j] = propagated[i][j];
            innovation_covariance[i][i] +=
                params->star_tracker_noise_rad[i] *
                params->star_tracker_noise_rad[i];
        }
        if (InvertSymmetric3(innovation_covariance, inverse)) {
            for (i = 0u; i < 6u; ++i)
                for (j = 0u; j < 3u; ++j)
                    for (k = 0u; k < 3u; ++k)
                        gain[i][j] += propagated[i][k] * inverse[k][j];
            for (i = 0u; i < 6u; ++i)
                for (j = 0u; j < 3u; ++j)
                    correction[i] += gain[i][j] * innovation[j];
            RotationVectorQuaternion(correction, q_correction);
            QuaternionProduct(next.q_bn_scalar_last, q_correction, q_work);
            if (!NormalizeQuaternion(q_work, next.q_bn_scalar_last))
                return GNC_STATUS_BAD_ARGUMENT;
            RectifyQuaternion(next.q_bn_scalar_last);
            for (i = 0u; i < 3u; ++i)
                next.gyro_bias_b_rad_s[i] += correction[i + 3u];

            for (i = 0u; i < 6u; ++i) a[i][i] = 1.0;
            for (i = 0u; i < 6u; ++i)
                for (j = 0u; j < 3u; ++j)
                    a[i][j] -= gain[i][j];
            for (i = 0u; i < 6u; ++i)
                for (j = 0u; j < 6u; ++j)
                    for (k = 0u; k < 6u; ++k)
                        ap[i][j] += a[i][k] * propagated[k][j];
            for (i = 0u; i < 6u; ++i)
                for (j = 0u; j < 6u; ++j) {
                    for (k = 0u; k < 6u; ++k)
                        joseph[i][j] += ap[i][k] * a[j][k];
                    for (k = 0u; k < 3u; ++k)
                        joseph[i][j] += gain[i][k] *
                            params->star_tracker_noise_rad[k] *
                            params->star_tracker_noise_rad[k] *
                            gain[j][k];
                }
            memcpy(propagated, joseph, sizeof(propagated));
            memcpy(output->kalman_gain, gain, sizeof(gain));
            output->measurement_used = 1;
        }
    }

    for (i = 0u; i < 6u; ++i) {
        for (j = i; j < 6u; ++j) {
            const double symmetric =
                0.5 * (propagated[i][j] + propagated[j][i]);
            propagated[i][j] = symmetric;
            propagated[j][i] = symmetric;
        }
        if (propagated[i][i] < 0.0 && propagated[i][i] > -1.0e-14)
            propagated[i][i] = 0.0;
    }
    if (!FiniteVector(&propagated[0][0], 36u) ||
        !FiniteVector(next.gyro_bias_b_rad_s, 3u))
        return GNC_STATUS_BAD_ARGUMENT;
    memcpy(next.covariance, propagated, sizeof(propagated));
    output->covariance_valid = 1;
    output->innovation_norm_rad =
        hypot(hypot(output->innovation_rad[0],
                    output->innovation_rad[1]),
              output->innovation_rad[2]);
    output->health = output->measurement_used ?
        GNC_AD_STRGYROMEKF_HEALTH_UPDATED :
        (input->star_tracker_valid ?
         GNC_AD_STRGYROMEKF_HEALTH_DEGRADED :
         GNC_AD_STRGYROMEKF_HEALTH_PROPAGATING);
    memcpy(output->q_bn_scalar_last, next.q_bn_scalar_last,
           sizeof(output->q_bn_scalar_last));
    memcpy(output->gyro_bias_b_rad_s, next.gyro_bias_b_rad_s,
           sizeof(output->gyro_bias_b_rad_s));
    for (i = 0u; i < 3u; ++i)
        output->angular_rate_b_rad_s[i] =
            input->gyro_rate_b_rad_s[i] - next.gyro_bias_b_rad_s[i];
    *state = next;
    return GNC_STATUS_OK;
}
