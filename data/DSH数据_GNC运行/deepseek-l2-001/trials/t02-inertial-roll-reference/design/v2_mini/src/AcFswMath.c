#include "AcFswMath.h"

#include <math.h>

int AcFswFiniteVector(const double *value, size_t count)
{
   size_t i;

   if (value == NULL) return 0;
   for (i = 0u; i < count; ++i)
      if (!isfinite(value[i])) return 0;
   return 1;
}

int AcFswFiniteMatrix3(const double value[3][3])
{
   size_t row;
   size_t column;

   if (value == NULL) return 0;
   for (row = 0u; row < 3u; ++row)
      for (column = 0u; column < 3u; ++column)
         if (!isfinite(value[row][column])) return 0;
   return 1;
}

double AcFswDot3(const double left[3], const double right[3])
{
   return left[0] * right[0] + left[1] * right[1] + left[2] * right[2];
}

void AcFswCross3(const double left[3], const double right[3], double out[3])
{
   out[0] = left[1] * right[2] - left[2] * right[1];
   out[1] = left[2] * right[0] - left[0] * right[2];
   out[2] = left[0] * right[1] - left[1] * right[0];
}

int AcFswNormalize3(const double input[3], double output[3])
{
   double norm;
   size_t i;

   if (input == NULL || output == NULL || !AcFswFiniteVector(input, 3u))
      return 0;
   norm = sqrt(input[0] * input[0] + input[1] * input[1] +
               input[2] * input[2]);
   if (!isfinite(norm) || norm <= 1.0e-15) return 0;
   for (i = 0u; i < 3u; ++i) output[i] = input[i] / norm;
   return AcFswFiniteVector(output, 3u);
}

int AcFswNormalizeQuaternion(const double input[4], double output[4])
{
   double norm;
   size_t i;

   if (input == NULL || output == NULL || !AcFswFiniteVector(input, 4u))
      return 0;
   norm = sqrt(input[0] * input[0] + input[1] * input[1] +
               input[2] * input[2] + input[3] * input[3]);
   if (!isfinite(norm) || norm <= 1.0e-15) return 0;
   for (i = 0u; i < 4u; ++i) output[i] = input[i] / norm;
   return AcFswFiniteVector(output, 4u);
}

void AcFswQuaternionMultiply(const double left[4], const double right[4],
                             double output[4])
{
   output[0] = left[3] * right[0] + left[0] * right[3] +
               left[1] * right[2] - left[2] * right[1];
   output[1] = left[3] * right[1] - left[0] * right[2] +
               left[1] * right[3] + left[2] * right[0];
   output[2] = left[3] * right[2] + left[0] * right[1] -
               left[1] * right[0] + left[2] * right[3];
   output[3] = left[3] * right[3] - left[0] * right[0] -
               left[1] * right[1] - left[2] * right[2];
}

int AcFswQuaternionToDcm(const double input[4], double c[9])
{
   double q[4], x, y, z, w;
   if (!AcFswNormalizeQuaternion(input, q)) return 0;
   x=q[0]; y=q[1]; z=q[2]; w=q[3];
   c[0]=w*w+x*x-y*y-z*z; c[1]=2*(x*y+w*z); c[2]=2*(x*z-w*y);
   c[3]=2*(x*y-w*z); c[4]=w*w-x*x+y*y-z*z; c[5]=2*(y*z+w*x);
   c[6]=2*(x*z+w*y); c[7]=2*(y*z-w*x); c[8]=w*w-x*x-y*y+z*z;
   return 1;
}

int AcFswDcmToQuaternion(const double c[9], double q[4])
{
   double s;
   if (!AcFswFiniteVector(c, 9u)) return 0;
   if (c[0]+c[4]+c[8] > 0.0) {
      s=2.0*sqrt(1.0+c[0]+c[4]+c[8]);
      q[3]=s/4.0; q[0]=(c[5]-c[7])/s; q[1]=(c[6]-c[2])/s; q[2]=(c[1]-c[3])/s;
   } else if (c[0]>c[4] && c[0]>c[8]) {
      s=2.0*sqrt(1.0+c[0]-c[4]-c[8]);
      q[0]=s/4.0; q[1]=(c[1]+c[3])/s; q[2]=(c[2]+c[6])/s; q[3]=(c[5]-c[7])/s;
   } else if (c[4]>c[8]) {
      s=2.0*sqrt(1.0+c[4]-c[0]-c[8]);
      q[1]=s/4.0; q[0]=(c[1]+c[3])/s; q[2]=(c[5]+c[7])/s; q[3]=(c[6]-c[2])/s;
   } else {
      s=2.0*sqrt(1.0+c[8]-c[0]-c[4]);
      q[2]=s/4.0; q[0]=(c[2]+c[6])/s; q[1]=(c[5]+c[7])/s; q[3]=(c[1]-c[3])/s;
   }
   return AcFswNormalizeQuaternion(q, q);
}

int AcFswRotateNToB(const double q[4], const double v[3], double out[3])
{
   double c[9], result[3];
   size_t i;
   if (!AcFswFiniteVector(v, 3u) || !AcFswQuaternionToDcm(q, c)) return 0;
   for (i=0u; i<3u; ++i)
      result[i]=c[3*i]*v[0]+c[3*i+1]*v[1]+c[3*i+2]*v[2];
   for (i=0u; i<3u; ++i) out[i]=result[i];
   return 1;
}

int AcFswLvlhQuaternion(const double position_n_m[3],
                        const double velocity_n_m_s[3],
                        double q_bn[4], double rate_b_rad_s[3])
{
   double radial_n[3];
   double omega_n[3];
   double x_n[3];
   double y_n[3];
   double z_n[3];
   double c_bn[9];
   double radius_sq;
   size_t i;

   if (!AcFswFiniteVector(position_n_m, 3u) ||
       !AcFswFiniteVector(velocity_n_m_s, 3u))
      return 0;
   if (!AcFswNormalize3(position_n_m, radial_n)) return 0;
   AcFswCross3(position_n_m, velocity_n_m_s, omega_n);
   radius_sq = AcFswDot3(position_n_m, position_n_m);
   if (!(radius_sq > 0.0) || !isfinite(radius_sq))
      return 0;
   /* Keplerian frame rate: omega = (r x v) / |r|^2, exactly the inertial
    * angular velocity of the local orbital frame. */
   for (i = 0u; i < 3u; ++i) omega_n[i] = omega_n[i] / radius_sq;
   if (!AcFswNormalize3(omega_n, y_n)) return 0;
   for (i = 0u; i < 3u; ++i) {
      z_n[i] = -radial_n[i];
      y_n[i] = -y_n[i];
   }
   AcFswCross3(y_n, z_n, x_n);
   if (!AcFswNormalize3(x_n, x_n)) return 0;
   AcFswCross3(z_n, x_n, y_n);
   if (!AcFswNormalize3(y_n, y_n)) return 0;
   for (i = 0u; i < 3u; ++i) {
      c_bn[i] = x_n[i];
      c_bn[3 + i] = y_n[i];
      c_bn[6 + i] = z_n[i];
   }
   if (!AcFswDcmToQuaternion(c_bn, q_bn)) return 0;
   if (rate_b_rad_s != NULL) {
      for (i = 0u; i < 3u; ++i)
         rate_b_rad_s[i] = c_bn[3 * i] * omega_n[0] +
                           c_bn[3 * i + 1] * omega_n[1] +
                           c_bn[3 * i + 2] * omega_n[2];
   }
   return 1;
}

int AcFswPrincipalQuaternionError(const double first[4],
                                  const double second[4],
                                  double *error_rad)
{
   double dot = 0.0;
   double first_norm_sq = 0.0;
   double second_norm_sq = 0.0;
   size_t i;

   if (first == NULL || second == NULL || error_rad == NULL ||
       !AcFswFiniteVector(first, 4u) || !AcFswFiniteVector(second, 4u))
      return 0;
   for (i = 0u; i < 4u; ++i) {
      dot += first[i] * second[i];
      first_norm_sq += first[i] * first[i];
      second_norm_sq += second[i] * second[i];
   }
   if (first_norm_sq <= 1.0e-24 || second_norm_sq <= 1.0e-24) return 0;
   dot = fabs(dot) / sqrt(first_norm_sq * second_norm_sq);
   *error_rad = 2.0 * acos(AcFswClamp(dot, -1.0, 1.0));
   return isfinite(*error_rad);
}

double AcFswClamp(double value, double low, double high)
{
   if (value < low) return low;
   if (value > high) return high;
   return value;
}
