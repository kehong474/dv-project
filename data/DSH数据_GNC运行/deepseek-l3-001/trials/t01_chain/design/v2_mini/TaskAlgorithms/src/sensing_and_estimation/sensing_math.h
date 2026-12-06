#ifndef GNC_SENSING_MATH_H
#define GNC_SENSING_MATH_H

#include <math.h>
#include <stddef.h>

#define GNC_SENSING_CANONICAL_FZERO 1.0e-7

static inline int GncSensingFiniteN(const double *values, size_t count)
{
    size_t i;

    if (values == NULL) return 0;
    for (i = 0u; i < count; ++i) {
        if (!isfinite(values[i])) return 0;
    }
    return 1;
}

static inline double GncSensingDot3(const double left[3],
                                    const double right[3])
{
    return left[0] * right[0] + left[1] * right[1] +
           left[2] * right[2];
}

static inline double GncSensingNorm3(const double vector[3])
{
    return sqrt(GncSensingDot3(vector, vector));
}

static inline void GncSensingCross3(const double left[3],
                                    const double right[3],
                                    double result[3])
{
    result[0] = left[1] * right[2] - left[2] * right[1];
    result[1] = left[2] * right[0] - left[0] * right[2];
    result[2] = left[0] * right[1] - left[1] * right[0];
}

static inline int GncSensingNormalize4(const double source[4],
                                       double result[4])
{
    double sum = 0.0;
    double norm;
    size_t i;

    if (!GncSensingFiniteN(source, 4u)) return 0;
    for (i = 0u; i < 4u; ++i) sum += source[i] * source[i];
    if (!(fabs(sum) > GNC_SENSING_CANONICAL_FZERO)) return 0;
    norm = sqrt(sum);
    if (!(fabs(norm) > GNC_SENSING_CANONICAL_FZERO) || !isfinite(norm)) return 0;
    for (i = 0u; i < 4u; ++i) result[i] = source[i] / norm;
    return 1;
}

static inline int GncSensingNormalize3(const double source[3],
                                       double result[3])
{
    double sum = 0.0;
    double norm;
    size_t i;

    if (!GncSensingFiniteN(source, 3u)) return 0;
    for (i = 0u; i < 3u; ++i) sum += source[i] * source[i];
    if (!(fabs(sum) > GNC_SENSING_CANONICAL_FZERO)) return 0;
    norm = sqrt(sum);
    if (!(fabs(norm) > GNC_SENSING_CANONICAL_FZERO) || !isfinite(norm)) return 0;
    for (i = 0u; i < 3u; ++i) result[i] = source[i] / norm;
    return 1;
}

/* Exact PoseMath Qcross ordering, normalization, and canonical sign. */
static inline int GncSensingQCrossCanonical(const double q1[4],
                                       const double q2[4],
                                       double result[4])
{
    double q[4];
    size_t i;

    if (!GncSensingFiniteN(q1, 4u) || !GncSensingFiniteN(q2, 4u))
        return 0;
    q[0] = q2[3] * q1[0] + q2[2] * q1[1] -
           q2[1] * q1[2] + q2[0] * q1[3];
    q[1] = -q2[2] * q1[0] + q2[3] * q1[1] +
           q2[0] * q1[2] + q2[1] * q1[3];
    q[2] = q2[1] * q1[0] - q2[0] * q1[1] +
           q2[3] * q1[2] + q2[2] * q1[3];
    q[3] = -q2[0] * q1[0] - q2[1] * q1[1] -
           q2[2] * q1[2] + q2[3] * q1[3];
    if (!GncSensingNormalize4(q, q)) return 0;
    if (q[3] < GNC_SENSING_CANONICAL_FZERO) {
        for (i = 0u; i < 4u; ++i) q[i] = -q[i];
    }
    for (i = 0u; i < 4u; ++i) result[i] = q[i];
    return 1;
}

/* Exact PoseMath MatrixToQ: select the largest diagonal candidate. */
static inline int GncSensingMatrixToQCanonical(const double matrix[9],
                                          double q[4])
{
    double q1;
    double q2;
    double q3;
    double q4;
    double max;
    double scale;
    unsigned int candidate;

    if (!GncSensingFiniteN(matrix, 9u)) return 0;
    max = matrix[0] + matrix[4] + matrix[8];
    q1 = max > -1.0 ? 0.5 * sqrt(1.0 + max) : 0.0;
    max = matrix[0] - matrix[4] - matrix[8];
    q2 = max > -1.0 ? 0.5 * sqrt(1.0 + max) : 0.0;
    max = matrix[4] - matrix[0] - matrix[8];
    q3 = max > -1.0 ? 0.5 * sqrt(1.0 + max) : 0.0;
    max = matrix[8] - matrix[0] - matrix[4];
    q4 = max > -1.0 ? 0.5 * sqrt(1.0 + max) : 0.0;

    q[3] = q1;
    candidate = 1u;
    if (q[3] < q2) {
        q[3] = q2;
        candidate = 2u;
    }
    if (q[3] < q3) {
        q[3] = q3;
        candidate = 3u;
    }
    if (q[3] < q4) {
        q[3] = q4;
        candidate = 4u;
    }
    if (!(q[3] > GNC_SENSING_CANONICAL_FZERO)) {
        q[0] = 0.0;
        q[1] = 0.0;
        q[2] = 0.0;
        q[3] = 1.0;
        return 1;
    }

    scale = 0.25 / q[3];
    if (candidate == 1u) {
        q[0] = (matrix[5] - matrix[7]) * scale;
        q[1] = (matrix[6] - matrix[2]) * scale;
        q[2] = (matrix[1] - matrix[3]) * scale;
    }
    else if (candidate == 2u) {
        q[0] = q[3];
        q[3] = (matrix[5] - matrix[7]) * scale;
        q[1] = (matrix[1] + matrix[3]) * scale;
        q[2] = (matrix[2] + matrix[6]) * scale;
    }
    else if (candidate == 3u) {
        q[1] = q[3];
        q[3] = (matrix[6] - matrix[2]) * scale;
        q[0] = (matrix[1] + matrix[3]) * scale;
        q[2] = (matrix[5] + matrix[7]) * scale;
    }
    else {
        q[2] = q[3];
        q[3] = (matrix[1] - matrix[3]) * scale;
        q[0] = (matrix[6] + matrix[2]) * scale;
        q[1] = (matrix[5] + matrix[7]) * scale;
    }
    if (q[3] < 0.0) {
        q[0] = -q[0];
        q[1] = -q[1];
        q[2] = -q[2];
        q[3] = -q[3];
    }
    return GncSensingNormalize4(q, q);
}

static inline int GncSensingQToMatrixCanonical(const double q[4],
                                          double matrix[9])
{
    double q11;
    double q12;
    double q13;
    double q14;
    double q22;
    double q23;
    double q24;
    double q33;
    double q34;
    double q44;

    if (!GncSensingFiniteN(q, 4u)) return 0;
    q11 = q[0] * q[0];
    q12 = q[0] * q[1];
    q13 = q[0] * q[2];
    q14 = q[0] * q[3];
    q22 = q[1] * q[1];
    q23 = q[1] * q[2];
    q24 = q[1] * q[3];
    q33 = q[2] * q[2];
    q34 = q[2] * q[3];
    q44 = q[3] * q[3];
    matrix[0] = q11 - q22 - q33 + q44;
    matrix[1] = 2.0 * (q12 + q34);
    matrix[2] = 2.0 * (q13 - q24);
    matrix[3] = 2.0 * (q12 - q34);
    matrix[4] = -q11 + q22 - q33 + q44;
    matrix[5] = 2.0 * (q23 + q14);
    matrix[6] = 2.0 * (q13 + q24);
    matrix[7] = 2.0 * (q23 - q14);
    matrix[8] = -q11 - q22 + q33 + q44;
    return GncSensingFiniteN(matrix, 9u);
}

static inline int GncSensingMatrixToAttCanonical(const double matrix[9],
                                            double euler[3])
{
    if (!GncSensingFiniteN(matrix, 9u)) return 0;
    euler[1] = 0.0;
    euler[2] = 0.0;
    if (matrix[5] > 1.0 - GNC_SENSING_CANONICAL_FZERO) {
        euler[0] = 1.570796327;
    }
    else if (matrix[5] < -1.0 + GNC_SENSING_CANONICAL_FZERO) {
        euler[0] = -1.570796327;
    }
    else {
        euler[0] = asin(matrix[5]);
        euler[1] = atan2(-matrix[2], matrix[8]);
        euler[2] = atan2(-matrix[3], matrix[4]);
    }
    return GncSensingFiniteN(euler, 3u);
}

static inline int GncSensingAtt312QCanonical(const double euler[3], double q[4])
{
    double q1[4] = {0.0, 0.0, 0.0, 1.0};
    double q2[4] = {0.0, 0.0, 0.0, 1.0};
    double q3[4] = {0.0, 0.0, 0.0, 1.0};
    double q12[4];

    if (!GncSensingFiniteN(euler, 3u)) return 0;
    q1[2] = sin(euler[2] * 0.5);
    q1[3] = cos(euler[2] * 0.5);
    q2[0] = sin(euler[0] * 0.5);
    q2[3] = cos(euler[0] * 0.5);
    q3[1] = sin(euler[1] * 0.5);
    q3[3] = cos(euler[1] * 0.5);
    return GncSensingQCrossCanonical(q1, q2, q12) &&
           GncSensingQCrossCanonical(q12, q3, q);
}

static inline void GncSensingMatrixTranspose3(const double input[9],
                                              double result[9])
{
    result[0] = input[0];
    result[1] = input[3];
    result[2] = input[6];
    result[3] = input[1];
    result[4] = input[4];
    result[5] = input[7];
    result[6] = input[2];
    result[7] = input[5];
    result[8] = input[8];
}

static inline void GncSensingMatrixProduct3(const double left[9],
                                            const double right[9],
                                            double result[9])
{
    size_t row;
    size_t column;
    size_t k;

    for (row = 0u; row < 3u; ++row) {
        for (column = 0u; column < 3u; ++column) {
            double sum = 0.0;
            for (k = 0u; k < 3u; ++k)
                sum += left[3u * row + k] * right[3u * k + column];
            result[3u * row + column] = sum;
        }
    }
}

static inline int GncSensingTransformVector3(const double matrix[9],
                                             const double vector[3],
                                             double result[3])
{
    size_t row;

    if (!GncSensingFiniteN(matrix, 9u) ||
        !GncSensingFiniteN(vector, 3u))
        return 0;
    for (row = 0u; row < 3u; ++row) {
        result[row] = matrix[3u * row] * vector[0] +
                      matrix[3u * row + 1u] * vector[1] +
                      matrix[3u * row + 2u] * vector[2];
    }
    return GncSensingFiniteN(result, 3u);
}

#endif /* GNC_SENSING_MATH_H */
