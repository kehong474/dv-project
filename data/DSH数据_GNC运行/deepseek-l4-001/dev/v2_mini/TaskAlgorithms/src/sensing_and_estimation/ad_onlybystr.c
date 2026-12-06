#include "gnc/sensing_and_estimation/ad_onlybystr.h"

#include <math.h>
#include <stddef.h>
#include <string.h>

#include "sensing_math.h"

static int NormalizeQuaternionStrict(const double source[4], double result[4])
{
    double norm = 0.0;
    size_t i;

    if (!GncSensingFiniteN(source, 4u)) return 0;
    for (i = 0u; i < 4u; ++i) norm += source[i] * source[i];
    norm = sqrt(norm);
    if (!isfinite(norm) || norm <= 1.0e-15) return 0;
    for (i = 0u; i < 4u; ++i) result[i] = source[i] / norm;
    return 1;
}

static int CanonicalDifferenceRate(const double current_q[4],
                              const double previous_q[4],
                              double sample_time_s,
                              double rate[3])
{
    double conjugate_previous[4];
    double difference_quaternion[4];
    double scale;
    size_t i;

    if (!isfinite(sample_time_s) || sample_time_s <= 0.0 ||
        !GncSensingFiniteN(current_q, 4u) ||
        !GncSensingFiniteN(previous_q, 4u))
        return 0;
    for (i = 0u; i < 3u; ++i)
        conjugate_previous[i] = -previous_q[i];
    conjugate_previous[3] = previous_q[3];
    if (!GncSensingQCrossCanonical(conjugate_previous, current_q,
                              difference_quaternion))
        return 0;
    scale = 2.0 / sample_time_s;
    for (i = 0u; i < 3u; ++i)
        rate[i] = difference_quaternion[i] * scale;
    return GncSensingFiniteN(rate, 3u);
}

static int CanonicalTransQ(const double c_oi[9], const double q_bi[4],
                      double q_bo[4])
{
    double q_oi[4];
    double q_oi_conjugate[4];
    size_t i;

    if (!GncSensingMatrixToQCanonical(c_oi, q_oi)) return 0;
    for (i = 0u; i < 3u; ++i) q_oi_conjugate[i] = -q_oi[i];
    q_oi_conjugate[3] = q_oi[3];
    return GncSensingQCrossCanonical(q_oi_conjugate, q_bi, q_bo);
}

void gnc_ad_onlybystr_init(gnc_ad_onlybystr_state *state)
{
    if (state != NULL) state->initialized = 1;
}

int gnc_ad_onlybystr_step(
    const gnc_ad_onlybystr_input *input,
    const gnc_ad_onlybystr_params *params,
    gnc_ad_onlybystr_state *state,
    gnc_ad_onlybystr_output *output)
{
    gnc_ad_onlybystr_output candidate;
    double c_bo[9];
    double orbit_rate_b[3];
    size_t i;

    if (input == NULL || params == NULL || state == NULL || output == NULL ||
        state->initialized != 1 ||
        !isfinite(params->sample_time_s) || params->sample_time_s <= 0.0 ||
        !GncSensingFiniteN(input->previous_q_bi_scalar_last, 4u) ||
        !GncSensingFiniteN(input->current_q_bi_scalar_last, 4u) ||
        !GncSensingFiniteN(input->c_oi_row_major, 9u) ||
        !isfinite(input->orbit_angular_rate_rad_s))
        return GNC_STATUS_BAD_ARGUMENT;

    if (!NormalizeQuaternionStrict(input->current_q_bi_scalar_last,
                                   candidate.q_bi_scalar_last) ||
        !CanonicalDifferenceRate(input->current_q_bi_scalar_last,
                            input->previous_q_bi_scalar_last,
                            params->sample_time_s,
                            candidate.angular_rate_b_rad_s[0]) ||
        !CanonicalTransQ(input->c_oi_row_major,
                    candidate.q_bi_scalar_last,
                    candidate.q_bo_scalar_last) ||
        !GncSensingQToMatrixCanonical(candidate.q_bi_scalar_last, c_bo) ||
        !GncSensingMatrixToAttCanonical(c_bo, candidate.euler_321_rad[0]) ||
        !GncSensingQToMatrixCanonical(candidate.q_bo_scalar_last, c_bo) ||
        !GncSensingMatrixToAttCanonical(c_bo, candidate.euler_321_rad[1]))
        return GNC_STATUS_BAD_ARGUMENT;
    for (i = 0u; i < 3u; ++i)
        orbit_rate_b[i] = c_bo[3u * i + 1u] *
                          input->orbit_angular_rate_rad_s;
    for (i = 0u; i < 3u; ++i)
        candidate.angular_rate_b_rad_s[1][i] =
            candidate.angular_rate_b_rad_s[0][i] - orbit_rate_b[i];
    *output = candidate;
    return GNC_STATUS_OK;
}
