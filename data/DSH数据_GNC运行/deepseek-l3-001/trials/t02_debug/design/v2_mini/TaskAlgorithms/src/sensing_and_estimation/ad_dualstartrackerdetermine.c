#include "gnc/sensing_and_estimation/ad_dualstartrackerdetermine.h"

#include <math.h>
#include <stddef.h>
#include <string.h>

#include "sensing_math.h"

#define GNC_DUAL_STAR_PI 3.14159265358979323846

static double Dot4(const double left[4], const double right[4])
{
    return left[0] * right[0] + left[1] * right[1] +
           left[2] * right[2] + left[3] * right[3];
}

static int Normalize4Strict(const double source[4], double normalized[4])
{
    double norm;
    size_t i;

    if (!GncSensingFiniteN(source, 4u)) return 0;
    norm = hypot(hypot(source[0], source[1]), hypot(source[2], source[3]));
    if (!isfinite(norm) || norm <= 1.0e-15) return 0;
    for (i = 0u; i < 4u; ++i) normalized[i] = source[i] / norm;
    return 1;
}

static void AlignSign(double quaternion[4], const double reference[4])
{
    size_t i;

    if (Dot4(quaternion, reference) < 0.0)
        for (i = 0u; i < 4u; ++i) quaternion[i] = -quaternion[i];
}

static double SeparationRad(const double left[4], const double right[4])
{
    double dot = fabs(Dot4(left, right));

    if (dot > 1.0) dot = 1.0;
    return 2.0 * acos(dot);
}

static int CanonicalInputValid(
    const gnc_ad_dualstartrackerdetermine_input *input,
    size_t index, double normalized[4])
{
    return input->valid[index] != 0 &&
           isfinite(input->attitude_variance_rad2[index]) &&
           input->attitude_variance_rad2[index] > 0.0 &&
           Normalize4Strict(input->q_bn_scalar_last[index], normalized);
}

void gnc_ad_dualstartrackerdetermine_init(
    gnc_ad_dualstartrackerdetermine_state *state)
{
    if (state != NULL) memset(state, 0, sizeof(*state));
}

int gnc_ad_dualstartrackerdetermine_step(
    const gnc_ad_dualstartrackerdetermine_input *input,
    const gnc_ad_dualstartrackerdetermine_params *params,
    gnc_ad_dualstartrackerdetermine_state *state,
    gnc_ad_dualstartrackerdetermine_output *output)
{
    gnc_ad_dualstartrackerdetermine_state next;
    gnc_ad_dualstartrackerdetermine_output candidate;
    double q[2][4] = {{0.0}};
    double weight[2] = {0.0, 0.0};
    double information[4][4] = {{0.0}};
    double estimate[4];
    double iterated[4];
    double weight_sum = 0.0;
    int valid[2];
    size_t i;
    size_t row;
    size_t column;
    size_t iteration;

    if (input == NULL || params == NULL || state == NULL || output == NULL ||
        !isfinite(params->maximum_disagreement_rad) ||
        params->maximum_disagreement_rad <= 0.0 ||
        params->maximum_disagreement_rad > GNC_DUAL_STAR_PI)
        return GNC_STATUS_BAD_ARGUMENT;
    valid[0] = CanonicalInputValid(input, 0u, q[0]);
    valid[1] = CanonicalInputValid(input, 1u, q[1]);
    if (!valid[0] && !valid[1]) return GNC_STATUS_BAD_ARGUMENT;

    next = *state;
    memset(&candidate, 0, sizeof(candidate));
    if (valid[0] && valid[1]) {
        const double disagreement =
            SeparationRad(q[0], q[1]);
        if (disagreement > params->maximum_disagreement_rad) {
            const size_t rejected =
                input->attitude_variance_rad2[0] <=
                input->attitude_variance_rad2[1] ? 1u : 0u;
            valid[rejected] = 0;
            candidate.disagreement_rejected = 1;
        }
    }

    for (i = 0u; i < 2u; ++i) {
        if (!valid[i]) continue;
        weight[i] = 1.0 / input->attitude_variance_rad2[i];
        weight_sum += weight[i];
        candidate.used_mask |= 1u << i;
        for (row = 0u; row < 4u; ++row)
            for (column = 0u; column < 4u; ++column)
                information[row][column] +=
                    weight[i] * q[i][row] * q[i][column];
    }
    if (!isfinite(weight_sum) || weight_sum <= 0.0)
        return GNC_STATUS_BAD_ARGUMENT;

    if (next.initialized &&
        Normalize4Strict(next.last_q_bn_scalar_last, estimate)) {
        for (i = 0u; i < 2u; ++i)
            if (valid[i]) AlignSign(q[i], estimate);
    }
    else {
        const size_t first = valid[0] ? 0u : 1u;
        memcpy(estimate, q[first], sizeof(estimate));
    }
    for (iteration = 0u; iteration < 24u; ++iteration) {
        for (row = 0u; row < 4u; ++row) {
            iterated[row] = 0.0;
            for (column = 0u; column < 4u; ++column)
                iterated[row] += information[row][column] * estimate[column];
        }
        if (!Normalize4Strict(iterated, estimate))
            return GNC_STATUS_BAD_ARGUMENT;
    }
    if (next.initialized) AlignSign(estimate, next.last_q_bn_scalar_last);

    memcpy(candidate.q_bn_scalar_last, estimate, sizeof(estimate));
    candidate.equivalent_sigma_rad = sqrt(1.0 / weight_sum);
    for (i = 0u; i < 2u; ++i) {
        candidate.tracker_residual_rad[i] =
            valid[i] ? SeparationRad(estimate, q[i]) : 0.0;
    }
    if (!isfinite(candidate.equivalent_sigma_rad) ||
        !GncSensingFiniteN(candidate.tracker_residual_rad, 2u))
        return GNC_STATUS_BAD_ARGUMENT;

    memcpy(next.last_q_bn_scalar_last, estimate, sizeof(estimate));
    next.initialized = 1;
    *state = next;
    *output = candidate;
    return GNC_STATUS_OK;
}
