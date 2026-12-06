#include "gnc/sensing_and_estimation/ad_doublevectordetermine.h"

#include <math.h>
#include <stddef.h>
#include <string.h>

#include "sensing_math.h"

static int ParametersValid(const gnc_ad_doublevectordetermine_params *params)
{
    return params != NULL &&
           isfinite(params->minimum_vector_norm) &&
           params->minimum_vector_norm >= 1.0e-7 &&
           isfinite(params->minimum_sine_squared) &&
           params->minimum_sine_squared >= 0.0 &&
           params->minimum_sine_squared < 1.0;
}

static int CanonicalPairValid(const double first[3], const double second[3],
                         const gnc_ad_doublevectordetermine_params *params,
                         double cross[3])
{
    const double first_norm = GncSensingNorm3(first);
    const double second_norm = GncSensingNorm3(second);
    const double magnitude_product = first_norm * second_norm;

    GncSensingCross3(first, second, cross);
    return first_norm > params->minimum_vector_norm &&
           second_norm > params->minimum_vector_norm &&
           GncSensingDot3(cross, cross) >
               params->minimum_sine_squared *
                   magnitude_product * magnitude_product;
}

/*
 * Scale-free direction normalization. GncSensingNormalize3 guards an absolute
 * epsilon against the squared norm, which rejects any dimensioned input whose
 * magnitude is small in SI units (the magnetic field is in tesla). Dividing by
 * the (finite, strictly positive) norm keeps the degeneracy decision relative
 * to the input magnitude instead of an absolute threshold.
 */
static int UnitDirection3(const double vector[3], double direction[3])
{
    const double norm = GncSensingNorm3(vector);
    size_t i;

    if (!isfinite(norm) || !(norm > 0.0)) return 0;
    for (i = 0u; i < 3u; ++i) direction[i] = vector[i] / norm;
    return GncSensingFiniteN(direction, 3u);
}

static int CanonicalPairMatrix(const double reference_1[3],
                          const double reference_2[3],
                          const double body_1[3],
                          const double body_2[3],
                          double matrix[9])
{
    double reference_primary[3];
    double reference_secondary[3];
    double body_primary[3];
    double body_secondary[3];
    double body_basis[9];
    double reference_basis[9];
    double body_basis_transpose[9];

    /*
     * PoseMath DblVecCalcMatrixProc stores each basis as row vectors:
     * row 0 is the primary vector, row 1 the normalized cross product, and
     * row 2 the second cross product.
     *
     * Normalize the pair inputs to unit directions first, so the basis is
     * orthonormal for any input scale and the GncSensingNormalize3 guard below
     * sees the dimensionless cross product of unit vectors (|cross| = sin).
     */
    if (!UnitDirection3(reference_1, reference_primary) ||
        !UnitDirection3(reference_2, reference_secondary) ||
        !UnitDirection3(body_1, body_primary) ||
        !UnitDirection3(body_2, body_secondary))
        return 0;

    memcpy(reference_basis, reference_primary, 3u * sizeof(double));
    GncSensingCross3(reference_primary, reference_secondary,
                     &reference_basis[3]);
    if (!GncSensingNormalize3(&reference_basis[3],
                              &reference_basis[3]))
        return 0;
    GncSensingCross3(reference_primary, &reference_basis[3],
                     &reference_basis[6]);

    memcpy(body_basis, body_primary, 3u * sizeof(double));
    GncSensingCross3(body_primary, body_secondary, &body_basis[3]);
    if (!GncSensingNormalize3(&body_basis[3], &body_basis[3]))
        return 0;
    GncSensingCross3(body_primary, &body_basis[3], &body_basis[6]);

    GncSensingMatrixTranspose3(body_basis, body_basis_transpose);
    GncSensingMatrixProduct3(body_basis_transpose, reference_basis, matrix);
    return GncSensingFiniteN(matrix, 9u);
}

void gnc_ad_doublevectordetermine_init(
    gnc_ad_doublevectordetermine_state *state)
{
    if (state != NULL) state->initialized = 1;
}

int gnc_ad_doublevectordetermine_step(
    const gnc_ad_doublevectordetermine_input *input,
    const gnc_ad_doublevectordetermine_params *params,
    gnc_ad_doublevectordetermine_state *state,
    gnc_ad_doublevectordetermine_output *output)
{
    gnc_ad_doublevectordetermine_output candidate;
    double orbit_magnetic[3];
    double orbit_sun[3];
    double matrix[9];
    double q_oi[4];
    double q_oi_conjugate[4];
    double unused_cross[3];
    size_t i;

    if (input == NULL || params == NULL || state == NULL || output == NULL ||
        state->initialized != 1 || !ParametersValid(params) ||
        !CanonicalPairValid(input->magnetic_field_i_t,
                       input->sun_vector_i_unit, params, unused_cross) ||
        !CanonicalPairValid(input->magnetic_field_b_t,
                       input->sun_vector_b_unit, params, unused_cross) ||
        !GncSensingFiniteN(input->c_oi_row_major, 9u) ||
        !GncSensingTransformVector3(input->c_oi_row_major,
                                    input->magnetic_field_i_t,
                                    orbit_magnetic) ||
        !GncSensingTransformVector3(input->c_oi_row_major,
                                    input->sun_vector_i_unit,
                                    orbit_sun))
        return GNC_STATUS_BAD_ARGUMENT;

    if (!CanonicalPairMatrix(input->magnetic_field_i_t,
                        input->sun_vector_i_unit,
                        input->magnetic_field_b_t,
                        input->sun_vector_b_unit,
                        matrix) ||
        !GncSensingMatrixToAttCanonical(matrix, candidate.euler_321_bi_rad) ||
        !GncSensingAtt312QCanonical(candidate.euler_321_bi_rad,
                               candidate.q_bi_scalar_last))
        return GNC_STATUS_BAD_ARGUMENT;

    if (!GncSensingMatrixToQCanonical(input->c_oi_row_major, q_oi))
        return GNC_STATUS_BAD_ARGUMENT;
    for (i = 0u; i < 3u; ++i) q_oi_conjugate[i] = -q_oi[i];
    q_oi_conjugate[3] = q_oi[3];
    if (!GncSensingQCrossCanonical(q_oi_conjugate, candidate.q_bi_scalar_last,
                              candidate.q_bo_scalar_last) ||
        !GncSensingQToMatrixCanonical(candidate.q_bo_scalar_last, matrix) ||
        !GncSensingMatrixToAttCanonical(matrix, candidate.euler_321_bo_rad))
        return GNC_STATUS_BAD_ARGUMENT;
    (void)orbit_magnetic;
    (void)orbit_sun;
    *output = candidate;
    return GNC_STATUS_OK;
}
