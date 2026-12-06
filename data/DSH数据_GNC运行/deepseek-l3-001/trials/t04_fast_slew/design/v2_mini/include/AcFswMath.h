#ifndef AC_FSW_MATH_H
#define AC_FSW_MATH_H

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

int AcFswFiniteVector(const double *value, size_t count);
int AcFswFiniteMatrix3(const double value[3][3]);
double AcFswDot3(const double left[3], const double right[3]);
void AcFswCross3(const double left[3], const double right[3], double out[3]);
int AcFswNormalize3(const double input[3], double output[3]);
int AcFswNormalizeQuaternion(const double input[4], double output[4]);
/* Passive scalar-last q_bn: v_b = C_bn * v_n. Row-major DCM. */
int AcFswQuaternionToDcm(const double q_bn[4], double c_bn[9]);
int AcFswDcmToQuaternion(const double c_bn[9], double q_bn[4]);
int AcFswRotateNToB(const double q_bn[4], const double v_n[3], double v_b[3]);
void AcFswQuaternionMultiply(const double left[4], const double right[4],
                             double output[4]);
/* LVLH (nadir) frame as a passive body attitude: rows of C_bn are the LVLH
 * axes expressed in N, so a body aligned with LVLH satisfies v_b = C_bn v_n.
 * rate_b_rad_s receives the inertial angular velocity of that frame in body
 * axes (the feed-forward a tracking control law needs). */
int AcFswLvlhQuaternion(const double position_n_m[3],
                        const double velocity_n_m_s[3],
                        double q_bn[4], double rate_b_rad_s[3]);
int AcFswPrincipalQuaternionError(const double first[4],
                                  const double second[4],
                                  double *error_rad);
double AcFswClamp(double value, double low, double high);

#ifdef __cplusplus
}
#endif

#endif /* AC_FSW_MATH_H */
