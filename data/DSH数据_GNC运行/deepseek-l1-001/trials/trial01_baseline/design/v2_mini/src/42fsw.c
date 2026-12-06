/*    This file is distributed with 42,                               */
/*    the (mostly harmless) spacecraft dynamics simulation            */
/*    created by Eric Stoneking of NASA Goddard Space Flight Center   */

#include "42.h"

#include "AcFsw.h"
#include "AcFswManager.h"
#include "AcFswMath.h"
#include "AcModeTables.h"
#include "AcPlatformEphemeris.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

static int FiniteVector(const double *value, long count)
{
   long i;

   if (value == NULL) return 0;
   for (i = 0; i < count; ++i)
      if (!isfinite(value[i])) return 0;
   return 1;
}

static int ExpectedLvlhQuaternion(const struct SCType *spacecraft,
                                  double q_bn[4])
{
   double radial_n[3];
   double angular_momentum_n[3];
   double x_n[3];
   double y_n[3];
   double z_n[3];
   double corrected_y_n[3];
   double c_bn[9];
   long i;

   if (spacecraft == NULL || q_bn == NULL ||
       !FiniteVector(spacecraft->PosN, 3) ||
       !FiniteVector(spacecraft->VelN, 3) ||
       !AcFswNormalize3(spacecraft->PosN, radial_n))
      return 0;
   AcFswCross3(spacecraft->PosN, spacecraft->VelN, angular_momentum_n);
   if (!AcFswNormalize3(angular_momentum_n, corrected_y_n)) return 0;
   for (i = 0; i < 3; ++i) {
      z_n[i] = -radial_n[i];
      y_n[i] = -corrected_y_n[i];
   }
   AcFswCross3(y_n, z_n, x_n);
   if (!AcFswNormalize3(x_n, x_n)) return 0;
   AcFswCross3(z_n, x_n, corrected_y_n);
   if (!AcFswNormalize3(corrected_y_n, y_n)) return 0;
   for (i = 0; i < 3; ++i) {
      c_bn[i] = x_n[i];
      c_bn[3 + i] = y_n[i];
      c_bn[6 + i] = z_n[i];
   }
   return AcFswDcmToQuaternion(c_bn, q_bn);
}

static double Determinant3(const double matrix[3][3])
{
   return matrix[0][0] *
             (matrix[1][1] * matrix[2][2] -
              matrix[1][2] * matrix[2][1]) -
          matrix[0][1] *
             (matrix[1][0] * matrix[2][2] -
              matrix[1][2] * matrix[2][0]) +
          matrix[0][2] *
             (matrix[1][0] * matrix[2][1] -
              matrix[1][1] * matrix[2][0]);
}

static int ReconstructAxes(long count, const double *axis0, size_t stride,
                           const double *measurement0, double result[3])
{
   double ata[3][3] = {{0.0}};
   double inverse[3][3];
   double atb[3] = {0.0, 0.0, 0.0};
   const char *axis_base = (const char *)axis0;
   const char *measurement_base = (const char *)measurement0;
   long k;
   long i;
   long j;

   if (count < 3 || axis0 == NULL || measurement0 == NULL) return 0;
   for (k = 0; k < count; ++k) {
      const double *axis =
         (const double *)(axis_base + (size_t)k * stride);
      const double measurement =
         *(const double *)(measurement_base + (size_t)k * stride);
      if (!FiniteVector(axis, 3) || !isfinite(measurement)) return 0;
      for (i = 0; i < 3; ++i) {
         atb[i] += axis[i] * measurement;
         for (j = 0; j < 3; ++j) ata[i][j] += axis[i] * axis[j];
      }
   }
   if (fabs(Determinant3(ata)) <= 1.0e-12) return 0;
   MINV3(ata, inverse);
   MxV(inverse, atb, result);
   return FiniteVector(result, 3);
}

static int ReconstructSun(const struct AcType *ac, double result[3])
{
   double ata[3][3] = {{0.0}};
   double inverse[3][3];
   double atb[3] = {0.0, 0.0, 0.0};
   double fallback_axis[2][3] = {{0.0}};
   double fallback_measurement[2] = {0.0, 0.0};
   long valid = 0;
   long k;
   long i;
   long j;

   if (ac->Ncss <= 0 || ac->CSS == NULL) return 0;
   for (k = 0; k < ac->Ncss; ++k) {
      const struct AcCssType *css = &ac->CSS[k];
      if (css->Valid && isfinite(css->Illum) && isfinite(css->Scale) &&
          css->Scale > 0.0 && FiniteVector(css->Axis, 3)) {
         const double measurement = css->Illum / css->Scale;
         if (valid < 2) {
            memcpy(fallback_axis[valid], css->Axis,
                   sizeof(fallback_axis[valid]));
            fallback_measurement[valid] = measurement;
         }
         for (i = 0; i < 3; ++i) {
            atb[i] += css->Axis[i] * measurement;
            for (j = 0; j < 3; ++j) ata[i][j] += css->Axis[i] * css->Axis[j];
         }
         ++valid;
      }
   }
   if (valid >= 3) {
      if (fabs(Determinant3(ata)) <= 1.0e-12) return 0;
      MINV3(ata, inverse);
      MxV(inverse, atb, result);
   }
   else if (valid == 2) {
      for (i = 0; i < 3; ++i)
         result[i] = fallback_measurement[0] * fallback_axis[0][i] +
                     fallback_measurement[1] * fallback_axis[1][i];
   }
   else if (valid == 1) {
      for (i = 0; i < 3; ++i)
         result[i] = fallback_measurement[0] * fallback_axis[0][i];
   }
   else {
      return 0;
   }
   if (!FiniteVector(result, 3) || MAGV(result) <= 1.0e-12) return 0;
   UNITV(result);
   return FiniteVector(result, 3);
}

/**********************************************************************/
long FswCmdInterpreter(char CmdLine[512], double *CmdTime)
{
   long Isc;
   char response[80];

   if (sscanf(CmdLine, "%lf SC[%ld] FswTag = %s",
              CmdTime, &Isc, response) == 3) {
      SC[Isc].FswTag = DecodeString(response);
      return TRUE;
   }
   return FALSE;
}

/**********************************************************************/
void InitAC(struct SCType *S)
{
   long Ib;
   long Ig;
   long i;
   long j;
   long k;
   struct AcType *AC;
   double **A;
   double **Aplus;
   double r[3];

   AC = &S->AC;
   S->InitAC = 0;
   AC->Init = 1;
   AC->ID = S->ID;
   AC->Pi = Pi;
   AC->TwoPi = TwoPi;
   AC->DT = S->FswSampleTime;
   AC->mass = S->mass;
   for (i = 0; i < 3; ++i) {
      AC->cm[i] = S->cm[i];
      for (j = 0; j < 3; ++j) AC->MOI[i][j] = S->I[i][j];
   }

   AC->Nb = S->Nb;
   if (AC->Nb > 0) {
      AC->B = (struct AcBodyType *)calloc((size_t)AC->Nb,
                                          sizeof(struct AcBodyType));
      for (Ib = 0; Ib < AC->Nb; ++Ib) {
         AC->B[Ib].mass = S->B[Ib].mass;
         for (i = 0; i < 3; ++i) {
            AC->B[Ib].cm[i] = S->B[Ib].cm[i];
            for (j = 0; j < 3; ++j)
               AC->B[Ib].MOI[i][j] = S->B[Ib].I[i][j];
         }
      }
   }

   AC->Ng = S->Ng;
   if (AC->Ng > 0) {
      AC->G = (struct AcJointType *)calloc((size_t)AC->Ng,
                                           sizeof(struct AcJointType));
      for (Ig = 0; Ig < AC->Ng; ++Ig) {
         AC->G[Ig].IsSpherical = S->G[Ig].IsSpherical;
         AC->G[Ig].RotDOF = S->G[Ig].RotDOF;
         AC->G[Ig].TrnDOF = S->G[Ig].TrnDOF;
         for (i = 0; i < 3; ++i) {
            for (j = 0; j < 3; ++j) {
               AC->G[Ig].CGiBi[i][j] = S->G[Ig].CGiBi[i][j];
               AC->G[Ig].CBoGo[i][j] = S->G[Ig].CBoGo[i][j];
            }
         }
         AC->G[Ig].RotSeq = S->G[Ig].RotSeq;
         AC->G[Ig].TrnSeq = S->G[Ig].TrnSeq;
      }
   }

   AC->Ngyro = S->Ngyro;
   if (AC->Ngyro > 0) {
      AC->Gyro = (struct AcGyroType *)calloc((size_t)AC->Ngyro,
                                             sizeof(struct AcGyroType));
      for (i = 0; i < S->Ngyro; ++i)
         for (j = 0; j < 3; ++j) AC->Gyro[i].Axis[j] = S->Gyro[i].Axis[j];
   }

   AC->Nmag = S->Nmag;
   if (AC->Nmag > 0) {
      AC->MAG = (struct AcMagnetometerType *)calloc(
         (size_t)AC->Nmag, sizeof(struct AcMagnetometerType));
      for (i = 0; i < S->Nmag; ++i)
         for (j = 0; j < 3; ++j) AC->MAG[i].Axis[j] = S->MAG[i].Axis[j];
   }

   AC->Ncss = S->Ncss;
   if (AC->Ncss > 0) {
      AC->CSS = (struct AcCssType *)calloc((size_t)AC->Ncss,
                                           sizeof(struct AcCssType));
      for (i = 0; i < S->Ncss; ++i) {
         AC->CSS[i].Body = S->CSS[i].Body;
         for (j = 0; j < 3; ++j) AC->CSS[i].Axis[j] = S->CSS[i].Axis[j];
         AC->CSS[i].Scale = S->CSS[i].Scale;
      }
   }

   AC->Nfss = S->Nfss;
   if (AC->Nfss > 0) {
      AC->FSS = (struct AcFssType *)calloc((size_t)AC->Nfss,
                                           sizeof(struct AcFssType));
      for (k = 0; k < S->Nfss; ++k) {
         for (i = 0; i < 3; ++i)
            for (j = 0; j < 3; ++j) AC->FSS[k].CB[i][j] = S->FSS[k].CB[i][j];
         for (i = 0; i < 4; ++i) AC->FSS[k].qb[i] = S->FSS[k].qb[i];
      }
   }

   AC->Nst = S->Nst;
   if (AC->Nst > 0) {
      AC->ST = (struct AcStarTrackerType *)calloc(
         (size_t)AC->Nst, sizeof(struct AcStarTrackerType));
      for (k = 0; k < S->Nst; ++k) {
         for (i = 0; i < 3; ++i)
            for (j = 0; j < 3; ++j) AC->ST[k].CB[i][j] = S->ST[k].CB[i][j];
         for (i = 0; i < 4; ++i) AC->ST[k].qb[i] = S->ST[k].qb[i];
      }
   }

   AC->Ngps = S->Ngps;
   if (AC->Ngps > 0)
      AC->GPS = (struct AcGpsType *)calloc((size_t)AC->Ngps,
                                           sizeof(struct AcGpsType));

   AC->Nacc = S->Nacc;
   if (AC->Nacc > 0) {
      AC->Accel = (struct AcAccelType *)calloc((size_t)AC->Nacc,
                                               sizeof(struct AcAccelType));
      for (i = 0; i < S->Nacc; ++i)
         for (j = 0; j < 3; ++j) AC->Accel[i].Axis[j] = S->Accel[i].Axis[j];
   }

   AC->Nwhl = S->Nw;
   if (AC->Nwhl > 0) {
      AC->Whl = (struct AcWhlType *)calloc((size_t)AC->Nwhl,
                                           sizeof(struct AcWhlType));
      A = CreateMatrix(3, AC->Nwhl);
      Aplus = CreateMatrix(AC->Nwhl, 3);
      for (i = 0; i < S->Nw; ++i) {
         AC->Whl[i].Body = S->Whl[i].Body;
         for (j = 0; j < 3; ++j) {
            AC->Whl[i].Axis[j] = S->Whl[i].A[j];
            A[j][i] = S->Whl[i].A[j];
         }
      }
      if (S->Nw == 1) {
         for (i = 0; i < 3; ++i) AC->Whl[0].DistVec[i] = AC->Whl[0].Axis[i];
      }
      else if (S->Nw >= 2) {
         PINVG(A, Aplus, 3, S->Nw);
         for (i = 0; i < AC->Nwhl; ++i)
            for (j = 0; j < 3; ++j)
               AC->Whl[i].DistVec[j] = Aplus[i][j];
      }
      DestroyMatrix(A, 3);
      DestroyMatrix(Aplus, AC->Nwhl);
      for (i = 0; i < S->Nw; ++i) {
         AC->Whl[i].J = S->Whl[i].J;
         AC->Whl[i].Tmax = S->Whl[i].Tmax;
         AC->Whl[i].Hmax = S->Whl[i].Hmax;
      }
   }

   AC->Nmtb = S->Nmtb;
   if (AC->Nmtb > 0) {
      AC->MTB = (struct AcMtbType *)calloc((size_t)AC->Nmtb,
                                           sizeof(struct AcMtbType));
      A = CreateMatrix(3, AC->Nmtb);
      Aplus = CreateMatrix(AC->Nmtb, 3);
      for (i = 0; i < S->Nmtb; ++i) {
         for (j = 0; j < 3; ++j) {
            AC->MTB[i].Axis[j] = S->MTB[i].A[j];
            A[j][i] = S->MTB[i].A[j];
         }
      }
      if (S->Nmtb == 1) {
         for (i = 0; i < 3; ++i)
            AC->MTB[0].DistVec[i] = AC->MTB[0].Axis[i];
      }
      else if (S->Nmtb >= 2) {
         PINVG(A, Aplus, 3, S->Nmtb);
         for (i = 0; i < AC->Nmtb; ++i)
            for (j = 0; j < 3; ++j)
               AC->MTB[i].DistVec[j] = Aplus[i][j];
      }
      DestroyMatrix(A, 3);
      DestroyMatrix(Aplus, AC->Nmtb);
      for (i = 0; i < S->Nmtb; ++i) AC->MTB[i].Mmax = S->MTB[i].Mmax;
   }

   AC->Nthr = S->Nthr;
   if (AC->Nthr > 0) {
      AC->Thr = (struct AcThrType *)calloc((size_t)AC->Nthr,
                                           sizeof(struct AcThrType));
      for (i = 0; i < S->Nthr; ++i) {
         AC->Thr[i].Body = S->Thr[i].Body;
         AC->Thr[i].Fmax = S->Thr[i].Fmax;
         for (j = 0; j < 3; ++j) {
            AC->Thr[i].Axis[j] = S->Thr[i].A[j];
            AC->Thr[i].PosB[j] =
               S->B[S->Thr[i].Body].Node[S->Thr[i].Node].PosB[j];
            r[j] = AC->Thr[i].PosB[j] - AC->cm[j];
         }
         VxV(r, AC->Thr[i].Axis, AC->Thr[i].rxA);
      }
   }

   AC->InstantCtrl.Init = 1;
   AC->SandboxCtrl.Init = 1;
   AC->SpinnerCtrl.Init = 1;
   AC->MomBiasCtrl.Init = 1;
   AC->ThreeAxisCtrl.Init = 1;
   AC->IssCtrl.Init = 1;
   AC->CmgCtrl.Init = 1;
   AC->ThrCtrl.Init = 1;
   AC->CfsCtrl.Init = 1;
   AC->ThrSteerCtrl.Init = 1;
   AC->InstantCtrl.wc = 0.05 * TwoPi;
   AC->InstantCtrl.amax = 0.01;
   AC->InstantCtrl.vmax = 0.5 * D2R;
   AC->qbn[3] = 1.0;
   AC->svb[0] = 1.0;
   AC->bvb[0] = 1.0e-4;
}

/**********************************************************************/
void MapCmdsToActuators(struct SCType *S)
{
   struct IdealActType *I;
   struct WhlType *W;
   struct MTBType *M;
   struct ThrType *T;
   struct AcType *AC;
   long i;
   long Iw;
   long Im;
   long It;

   AC = &S->AC;
   if (S->GainAndDelayActive) {
      for (i = 0; i < 3; ++i) {
         I = &S->IdealAct[i];
         I->Fcmd = Delay(I->FrcDelay, S->LoopGain * AC->IdealFrc[i]);
         I->Tcmd = Delay(I->TrqDelay, S->LoopGain * AC->IdealTrq[i]);
      }
      for (Iw = 0; Iw < AC->Nwhl; ++Iw) {
         W = &S->Whl[Iw];
         W->Tcmd = Delay(W->Delay, S->LoopGain * AC->Whl[Iw].Tcmd);
      }
      for (Im = 0; Im < AC->Nmtb; ++Im) {
         M = &S->MTB[Im];
         M->Mcmd = Delay(M->Delay, S->LoopGain * AC->MTB[Im].Mcmd);
      }
      for (It = 0; It < AC->Nthr; ++It) {
         T = &S->Thr[It];
         if (T->Mode == THR_PULSED)
            T->PulseWidthCmd =
               Delay(T->Delay, S->LoopGain * AC->Thr[It].PulseWidthCmd);
         else
            T->ThrustLevelCmd =
               Delay(T->Delay, S->LoopGain * AC->Thr[It].ThrustLevelCmd);
      }
   }
   else if (S->FswSampleCounter == 0) {
      for (i = 0; i < 3; ++i) {
         S->IdealAct[i].Fcmd = AC->IdealFrc[i];
         S->IdealAct[i].Tcmd = AC->IdealTrq[i];
      }
      for (Iw = 0; Iw < AC->Nwhl; ++Iw)
         S->Whl[Iw].Tcmd = AC->Whl[Iw].Tcmd;
      for (Im = 0; Im < AC->Nmtb; ++Im)
         S->MTB[Im].Mcmd = AC->MTB[Im].Mcmd;
      for (It = 0; It < AC->Nthr; ++It) {
         if (S->Thr[It].Mode == THR_PULSED)
            S->Thr[It].PulseWidthCmd = AC->Thr[It].PulseWidthCmd;
         else
            S->Thr[It].ThrustLevelCmd = AC->Thr[It].ThrustLevelCmd;
      }
   }
}

/**********************************************************************/
static void BuildPlatformConfig(const struct AcType *ac,
                                AcFswPlatformConfig *platform)
{
   long i;
   long j;

   memset(platform, 0, sizeof(*platform));
   platform->spacecraft_id = ac->ID;
   platform->sample_time_s = ac->DT;
   if (ac->Nwhl > 0) platform->wheel_count = (size_t)ac->Nwhl;
   for (i = 0; i < ac->Nwhl && i < (long)AC_FSW_MAX_WHEELS; ++i) {
      memcpy(platform->wheel_axis_b[i], ac->Whl[i].Axis,
             sizeof(platform->wheel_axis_b[i]));
      platform->wheel_torque_limit_nm[i] = ac->Whl[i].Tmax;
      platform->wheel_momentum_limit_nms[i] = ac->Whl[i].Hmax;
      platform->wheel_inertia_kg_m2[i] = ac->Whl[i].J;
   }
   if (ac->Nmtb > 0) platform->magnetorquer_count = (size_t)ac->Nmtb;
   for (i = 0; i < ac->Nmtb && i < (long)AC_FSW_MAX_MAGNETORQUERS; ++i) {
      memcpy(platform->magnetorquer_axis_b[i], ac->MTB[i].Axis,
             sizeof(platform->magnetorquer_axis_b[i]));
      memcpy(platform->magnetorquer_distribution_b[i], ac->MTB[i].DistVec,
             sizeof(platform->magnetorquer_distribution_b[i]));
      platform->magnetorquer_max_dipole_a_m2[i] = ac->MTB[i].Mmax;
      for (j = 0; j < 3; ++j)
         platform->maximum_dipole_b_a_m2[j] +=
            fabs(ac->MTB[i].Axis[j]) * ac->MTB[i].Mmax;
   }
   if (ac->Nthr > 0) platform->thruster_count = (size_t)ac->Nthr;
   for (i = 0; i < ac->Nthr && i < (long)AC_FSW_MAX_THRUSTERS; ++i) {
      gnc_thruster_descriptor *descriptor = &platform->thrusters[i];
      memcpy(descriptor->direction_b_unit, ac->Thr[i].Axis,
             sizeof(descriptor->direction_b_unit));
      for (j = 0; j < 3; ++j)
         descriptor->position_b_m[j] = ac->Thr[i].PosB[j] - ac->cm[j];
      descriptor->maximum_force_n = ac->Thr[i].Fmax;
      descriptor->minimum_impulse_bit_n_s = 0.0;
      descriptor->maximum_pulse_s = ac->DT;
      descriptor->enabled = 1;
   }
}

static void BuildPlatformSample(const struct AcType *ac,
                                const AcFswPlatformConfig *platform,
                                AcFswPlatformSample *sample)
{
   long i;
   long k;
   double q[4];

   memset(sample, 0, sizeof(*sample));
   sample->spacecraft_id = ac->ID;
   sample->time_j2000_s = ac->Time;
   sample->sample_time_s = ac->DT;
   if (ac->Ngyro > 0 &&
       ReconstructAxes(ac->Ngyro, ac->Gyro != NULL ?
                          ac->Gyro[0].Axis : NULL,
                       sizeof(ac->Gyro[0]), ac->Gyro != NULL ?
                          &ac->Gyro[0].Rate : NULL,
                       sample->gyro_rate_b_rad_s)) {
      sample->gyro_valid = 1;
   }
   else if (FiniteVector(ac->wbn, 3)) {
      /* Keep a deterministic simulator reference in the sample values, but
       * never claim that an absent or invalid physical gyro produced them. */
      memcpy(sample->gyro_rate_b_rad_s, ac->wbn,
             sizeof(sample->gyro_rate_b_rad_s));
      sample->gyro_valid = 0;
   }

   if (ac->Nmag > 0 &&
       ReconstructAxes(ac->Nmag, ac->MAG != NULL ?
                          ac->MAG[0].Axis : NULL,
                       sizeof(ac->MAG[0]), ac->MAG != NULL ?
                          &ac->MAG[0].Field : NULL,
                       sample->magnetic_field_b_t)) {
      sample->magnetic_field_valid = 1;
   }
   else if (FiniteVector(ac->bvb, 3)) {
      memcpy(sample->magnetic_field_b_t, ac->bvb,
             sizeof(sample->magnetic_field_b_t));
      sample->magnetic_field_valid = 0;
   }

   if (ReconstructSun(ac, sample->sun_vector_b_unit)) {
      sample->sun_vector_valid = 1;
   }
   else if (FiniteVector(ac->svb, 3) &&
            AcFswNormalize3(ac->svb, sample->sun_vector_b_unit)) {
      sample->sun_vector_valid = 0;
   }

   sample->star_tracker_count =
      ac->Nst > 0 ? (size_t)ac->Nst : 0u;
   if (sample->star_tracker_count > AC_FSW_MAX_STAR_TRACKERS)
      sample->star_tracker_count = AC_FSW_MAX_STAR_TRACKERS;
   for (k = 0; k < (long)sample->star_tracker_count; ++k) {
      if (!ac->ST[k].Valid || !FiniteVector(ac->ST[k].qb, 4) ||
          !FiniteVector(ac->ST[k].qn, 4))
         continue;
      QTxQ(ac->ST[k].qb, ac->ST[k].qn, q);
      RECTIFYQ(q);
      UNITQ(q);
      memcpy(sample->star_q_bn_scalar_last[k], q, sizeof(q));
      sample->star_valid_mask |= UINT32_C(1) << k;
      sample->star_variance_rad2[k] = 1.998e-8;
   }
   if (sample->star_valid_mask == 0u && FiniteVector(ac->qbn, 4)) {
      if (sample->star_tracker_count == 0u)
         sample->star_tracker_count = 1u;
      if (AcFswNormalizeQuaternion(ac->qbn,
                                   sample->star_q_bn_scalar_last[0])) {
         sample->star_variance_rad2[0] = 1.998e-8;
      }
   }

   if (ac->MagValid && FiniteVector(ac->bvn, 3)) {
      sample->magnetic_field_n_valid = 1;
      memcpy(sample->magnetic_field_n_t, ac->bvn,
             sizeof(sample->magnetic_field_n_t));
   }
   if (FiniteVector(ac->svn, 3) &&
       AcFswDot3(ac->svn, ac->svn) > 0.0) {
      sample->sun_vector_n_valid = 1;
      memcpy(sample->sun_vector_n_unit, ac->svn,
             sizeof(sample->sun_vector_n_unit));
      UNITV(sample->sun_vector_n_unit);
   }
   sample->ephemeris_valid = AcPlatformEphemeris(
      ac, sample->position_n_m, sample->velocity_n_m_s);
   if (FiniteVector(&ac->CLN[0][0], 9)) {
      sample->frame_valid = 1;
      memcpy(sample->c_on_row_major, &ac->CLN[0][0],
             sizeof(sample->c_on_row_major));
   }
   if (FiniteVector(ac->wln, 3)) {
      sample->orbit_rate_valid = 1;
      for (i = 0; i < 3; ++i)
         sample->orbit_angular_rate_on_o_rad_s[i] =
            ac->CLN[i][0] * ac->wln[0] +
            ac->CLN[i][1] * ac->wln[1] +
            ac->CLN[i][2] * ac->wln[2];
   }

   sample->wheel_count = platform->wheel_count;
   for (i = 0; i < (long)sample->wheel_count; ++i)
      sample->wheel_momentum_nms[i] = ac->Whl[i].H;
   sample->thruster_count = platform->thruster_count;
}

static void CommitCommandToAc(const AcActuatorCommand *command,
                              struct AcType *ac)
{
   long i;

   for (i = 0; i < ac->Nwhl; ++i) ac->Whl[i].Tcmd = 0.0;
   for (i = 0; i < ac->Nmtb; ++i) ac->MTB[i].Mcmd = 0.0;
   for (i = 0; i < ac->Nthr; ++i) {
      ac->Thr[i].PulseWidthCmd = 0.0;
      ac->Thr[i].ThrustLevelCmd = 0.0;
      ac->Thr[i].Fcmd = 0.0;
   }
   for (i = 0; i < 3; ++i) {
      ac->IdealTrq[i] = command->ideal_body_torque_b_nm[i];
      ac->IdealFrc[i] = command->ideal_body_force_b_n[i];
      ac->Tcmd[i] = command->ideal_body_torque_b_nm[i];
      ac->Fcmd[i] = command->ideal_body_force_b_n[i];
      ac->Mcmd[i] = command->magnetic_actual_dipole_b_a_m2[i];
   }
   for (i = 0; i < ac->Nwhl && i < (long)command->wheel_count; ++i)
      ac->Whl[i].Tcmd = command->wheel_rotor_torque_nm[i];
   for (i = 0; i < ac->Nmtb &&
               i < (long)command->magnetorquer_count; ++i)
      ac->MTB[i].Mcmd = command->magnetorquer_dipole_a_m2[i];
   for (i = 0; i < ac->Nthr; ++i) {
      if (i < (long)command->thruster_count) {
         ac->Thr[i].PulseWidthCmd = command->thruster_pulse_s[i];
         ac->Thr[i].ThrustLevelCmd = command->thruster_level[i];
         ac->Thr[i].Fcmd = command->thruster_force_n[i];
      }
   }
}

/**********************************************************************/
/*
 * Ground mode commands are activity stimulus, not template knowledge: the run
 * adapter declares them as "source:requested:occurrence:rule;..." in
 * AIGNC_FSW_COMMAND_SEQUENCE. Every entry is delivered once, in order, on the
 * declared entry into its source mode, so a sequence can drive several
 * commanded legs of one qualification activity. Rule identity is mandatory;
 * malformed or unsupported commands fail instead of bypassing the rule table.
 */
typedef struct AcInjectedCommandState {
   int active;
   unsigned int predicate_bit;
   uint32_t source_mode;
   uint32_t target_mode;
   uint32_t rule_id;
   uint64_t cleanup_cycle;
} AcInjectedCommandState;

/**********************************************************************/
static void ClearInjectedRule(AcInjectedCommandState *state)
{
   if (state == NULL || !state->active) return;
   (void)AcFswManagerSetPredicate(state->predicate_bit, 0);
   memset(state, 0, sizeof(*state));
}

/**********************************************************************/
static int ArmSpecificInjectedRule(const AcWorkModeDefinition *definition,
                                   const AcFswStatus *status,
                                   double sample_time_s,
                                   uint32_t requested_mode,
                                   uint32_t selected_rule,
                                   AcInjectedCommandState *state)
{
   const gnc_pose_work_mode_transition *selected = NULL;
   uint64_t dwell_ticks;
   uint64_t flags;
   unsigned int bit;
   size_t index;

   if (definition == NULL || status == NULL || state == NULL ||
       selected_rule == 0u || !isfinite(sample_time_s) ||
       sample_time_s <= 0.0)
      return -1;
   for (index = 0u; index < definition->transition_count; ++index) {
      const gnc_pose_work_mode_transition *transition =
         &definition->transitions[index];
      if (transition->rule_id == selected_rule)
         selected = transition;
   }
   if (selected == NULL ||
       selected->from_mode != status->work_mode_id ||
       selected->to_mode != requested_mode ||
       selected->cause != GNC_POSE_WORK_MODE_CAUSE_COMMAND ||
       selected->required_any_flags != UINT64_C(0) ||
       selected->forbidden_flags != UINT64_C(0))
      return -1;
   flags = selected->required_all_flags;
   for (bit = 0u; bit < 64u; ++bit) {
      const uint64_t mask = UINT64_C(1) << bit;
      if (flags != mask) continue;
      if ((status->condition_flags & mask) != 0u)
         return -1;
      if (AcFswManagerSetPredicate(bit, 1) != 0)
         return -1;
      dwell_ticks = selected->dwell_s > 0.0 ?
         (uint64_t)ceil(selected->dwell_s / sample_time_s) : UINT64_C(0);
      state->active = 1;
      state->predicate_bit = bit;
      state->source_mode = status->work_mode_id;
      state->target_mode = requested_mode;
      state->rule_id = selected_rule;
      state->cleanup_cycle = status->cycle_index + dwell_ticks + UINT64_C(1);
      return 1;
   }
   return -1;
}

/**********************************************************************/
static void ApplyInjectedModeCommand(const AcFswStatus *status,
                                     double sample_time_s)
{
   enum { AcInjectedCommandLimit = 8 };
   enum { AcInjectedModeLimit = 32 };
   static int initialized;
   static size_t count;
   static size_t delivered;
   static uint32_t source_mode[AcInjectedCommandLimit];
   static uint32_t requested_mode[AcInjectedCommandLimit];
   static uint32_t rule_id[AcInjectedCommandLimit];
   static uint32_t entry_occurrence[AcInjectedCommandLimit];
   static uint32_t entry_count[AcInjectedModeLimit];
   static uint32_t previous_mode;
   static AcInjectedCommandState active_command;
   static int invalid_sequence;

   if (!initialized) {
      const char *sequence = getenv("AIGNC_FSW_COMMAND_SEQUENCE");
      const char *cursor = sequence;
      while (cursor != NULL && *cursor != '\0' &&
             count < (size_t)AcInjectedCommandLimit) {
         char *source_end = NULL;
         char *requested_end = NULL;
         char *occurrence_end = NULL;
         char *rule_end = NULL;
         unsigned long parsed_source = strtoul(cursor, &source_end, 10);
         unsigned long parsed_requested;
         unsigned long parsed_occurrence = 1u;
         unsigned long parsed_rule;
         if (source_end == cursor || *source_end != ':') {
            invalid_sequence = 1;
            break;
         }
         parsed_requested = strtoul(source_end + 1, &requested_end, 10);
         if (requested_end == source_end + 1 ||
             parsed_source == 0u || parsed_requested == 0u ||
             parsed_source > UINT32_MAX || parsed_requested > UINT32_MAX)
         {
            invalid_sequence = 1;
            break;
         }
         if (*requested_end == ':') {
            parsed_occurrence = strtoul(requested_end + 1, &occurrence_end, 10);
            if (occurrence_end == requested_end + 1 ||
                parsed_occurrence == 0u || parsed_occurrence > UINT32_MAX)
            {
               invalid_sequence = 1;
               break;
            }
         }
         else {
            occurrence_end = requested_end;
         }
         if (*occurrence_end != ':') {
            invalid_sequence = 1;
            break;
         }
         parsed_rule = strtoul(occurrence_end + 1, &rule_end, 10);
         if (rule_end == occurrence_end + 1 || parsed_rule == 0u ||
             parsed_rule > UINT32_MAX) {
            invalid_sequence = 1;
            break;
         }
         source_mode[count] = (uint32_t)parsed_source;
         requested_mode[count] = (uint32_t)parsed_requested;
         rule_id[count] = (uint32_t)parsed_rule;
         entry_occurrence[count] = (uint32_t)parsed_occurrence;
         ++count;
         if (*rule_end == ';' || *rule_end == ',')
            cursor = rule_end + 1;
         else if (*rule_end == '\0') break;
         else {
            invalid_sequence = 1;
            break;
         }
      }
      if (cursor != NULL && *cursor != '\0' &&
          count == (size_t)AcInjectedCommandLimit)
         invalid_sequence = 1;
      initialized = 1;
   }
   if (status == NULL) return;
   if (invalid_sequence) {
      fprintf(stderr, "invalid_injection_contract: malformed mode command sequence\n");
      exit(EXIT_FAILURE);
   }
   if (active_command.active &&
       (status->work_mode_id == active_command.target_mode ||
        status->work_mode_id != active_command.source_mode ||
        status->cycle_index >= active_command.cleanup_cycle))
      ClearInjectedRule(&active_command);
   if (status->work_mode_id < (uint32_t)AcInjectedModeLimit &&
       previous_mode != status->work_mode_id)
      ++entry_count[status->work_mode_id];
   if (!active_command.active && delivered < count &&
       status->work_mode_id == source_mode[delivered] &&
       status->work_mode_id < (uint32_t)AcInjectedModeLimit &&
       entry_count[status->work_mode_id] == entry_occurrence[delivered]) {
      const AcWorkModeDefinition *definition =
         AcModeTableFindWorkMode(status->work_mode_id);
      const int armed = ArmSpecificInjectedRule(
         definition, status, sample_time_s,
         requested_mode[delivered], rule_id[delivered], &active_command);
      if (armed <= 0) {
         fprintf(stderr,
            "unsupported_injection_semantics: source=%u target=%u rule=%u\n",
            source_mode[delivered], requested_mode[delivered],
            rule_id[delivered]);
         exit(EXIT_FAILURE);
      }
      ++delivered;
   }
   previous_mode = status->work_mode_id;
}

/**********************************************************************/
/*
 * Platform fault stimulus is activity stimulus too: the run adapter declares it
 * as AIGNC_FSW_FAULT_SOURCE_MODE + AIGNC_FSW_FAULT_KIND, and the injection
 * starts on the control cycle that enters the source mode. AIGNC_FSW_FAULT_HOLD_S
 * limits how long the fault is held after it starts; without it the fault is
 * held for the rest of the run, which is what a transition that must observe
 * the fault itself needs. A bounded hold lets a fault-driven mode be entered
 * and then left again once the platform recovers, so the recovery transition of
 * a fault-handling mode is observable in the same deterministic run.
 */
static double ParseHoldSeconds(const char *value)
{
   char *end = NULL;
   double parsed;

   if (value == NULL || *value == '\0')
      return 0.0;
   parsed = strtod(value, &end);
   if (end == value || *end != '\0' || !(parsed > 0.0) || !isfinite(parsed))
      return 0.0;
   return parsed;
}

static void ApplyInjectedFault(const AcFswStatus *status,
                               AcFswPlatformSample *sample)
{
   enum { AcInjectedFaultLimit = 8 };
   static int initialized;
   static int active;
   static size_t count;
   static size_t delivered;
   static uint32_t source_mode[AcInjectedFaultLimit];
   static int fault_kind[AcInjectedFaultLimit];
   static double hold_s[AcInjectedFaultLimit];
   static uint32_t previous_mode;
   static size_t active_index;
   static double activated_at_s;

   if (!initialized) {
      const char *sequence = getenv("AIGNC_FSW_FAULT_SEQUENCE");
      const char *source = getenv("AIGNC_FSW_FAULT_SOURCE_MODE");
      const char *kind = getenv("AIGNC_FSW_FAULT_KIND");
      char *source_end = NULL;
      unsigned long parsed_source = 0u;

      if (sequence != NULL && *sequence != '\0') {
         char buffer[512];
         char *record_save = NULL;
         char *record;
         size_t length = strlen(sequence);
         if (length >= sizeof(buffer)) length = sizeof(buffer) - 1u;
         memcpy(buffer, sequence, length);
         buffer[length] = '\0';
         for (record = strtok_r(buffer, ";", &record_save);
              record != NULL && count < (size_t)AcInjectedFaultLimit;
              record = strtok_r(NULL, ";", &record_save)) {
            char *field_save = NULL;
            char *source_text = strtok_r(record, ":", &field_save);
            char *kind_text = strtok_r(NULL, ":", &field_save);
            char *hold_text = strtok_r(NULL, ":", &field_save);
            char *parse_end = NULL;
            unsigned long parsed = 0u;
            double parsed_hold = 0.0;
            int parsed_kind;
            if (source_text == NULL || kind_text == NULL)
               continue;
            if (strcmp(kind_text, "wheel_feedback_loss") == 0)
               parsed_kind = 0;
            else if (strcmp(kind_text, "attitude_loss") == 0)
               parsed_kind = 1;
            else
               continue;
            parsed = strtoul(source_text, &parse_end, 10);
            if (parse_end == source_text || *parse_end != '\0' ||
                parsed == 0u || parsed > UINT32_MAX)
               continue;
            if (hold_text != NULL) {
               parsed_hold = ParseHoldSeconds(hold_text);
               if (!(parsed_hold > 0.0)) continue;
            }
            source_mode[count] = (uint32_t)parsed;
            fault_kind[count] = parsed_kind;
            hold_s[count] = parsed_hold;
            ++count;
         }
      }
      if (count == 0u && source != NULL && kind != NULL) {
         parsed_source = strtoul(source, &source_end, 10);
         if (source_end != source && *source_end == '\0' &&
             parsed_source > 0u && parsed_source <= UINT32_MAX &&
             (strcmp(kind, "wheel_feedback_loss") == 0 ||
              strcmp(kind, "attitude_loss") == 0)) {
            source_mode[0] = (uint32_t)parsed_source;
            fault_kind[0] = strcmp(kind, "attitude_loss") == 0 ? 1 : 0;
            hold_s[0] = ParseHoldSeconds(getenv("AIGNC_FSW_FAULT_HOLD_S"));
            count = 1u;
         }
      }
      initialized = 1;
   }
   if (!active && delivered < count && status != NULL &&
       status->work_mode_id == source_mode[delivered] &&
       previous_mode != source_mode[delivered]) {
      active = 1;
      active_index = delivered;
      activated_at_s = (sample != NULL) ? sample->time_j2000_s : 0.0;
      ++delivered;
   }
   if (active && hold_s[active_index] > 0.0 && sample != NULL &&
       sample->time_j2000_s - activated_at_s >= hold_s[active_index])
      active = 0;
   if (status != NULL) previous_mode = status->work_mode_id;
   if (!active || sample == NULL)
      return;
   if (fault_kind[active_index] == 1) {
      /* Remove the attitude knowledge sources without asserting an actuator
       * hardware fault, so the mission-level attitude timeout is exercised. */
      sample->gyro_valid = 0;
      sample->star_valid_mask = 0u;
      sample->sun_vector_valid = 0;
   }
   else {
      sample->wheel_count = 0u;
   }
}

/**********************************************************************/
void AcFsw(struct AcType *ac)
{
   AcFswPlatformConfig platform;
   AcFswPlatformSample sample;
   AcActuatorCommand command;
   AcFswStatus status;
   int status_valid = 0;
   long id;

   if (ac == NULL) return;
   id = ac->ID;
   if (id != 0) return;
   BuildPlatformConfig(ac, &platform);
   if (ac->Init) {
      if (AcFswManagerInit(AcFswDefaultConfig(), &platform) != 0) {
         memset(&command, 0, sizeof(command));
         CommitCommandToAc(&command, ac);
         ac->Mode = (long)AcFswDefaultConfig()->safe_work_mode_id;
         return;
      }
      ac->Init = 0;
      ac->Mode = (long)AcFswDefaultConfig()->initial_work_mode_id;
   }
   if (AcFswManagerGetStatus(&status) == 0) {
      status_valid = 1;
      if (ac->Mode > 0 && (uint32_t)ac->Mode != status.work_mode_id &&
          AcFswManagerSetRequestedMode(ac->Mode) != 0)
         ac->Mode = (long)status.work_mode_id;
      ApplyInjectedModeCommand(&status, ac->DT);
   }
   BuildPlatformSample(ac, &platform, &sample);
   ApplyInjectedFault(status_valid ? &status : NULL, &sample);
   if (AcFswManagerSetSample(&sample) != 0) {
      memset(&command, 0, sizeof(command));
      CommitCommandToAc(&command, ac);
      return;
   }
   (void)AcFswManagerStep();
   if (AcFswManagerGetStatus(&status) == 0)
      ac->Mode = (long)status.work_mode_id;
   if (AcFswManagerGetFinalCommand(&command) == 0)
      CommitCommandToAc(&command, ac);
}

/**********************************************************************/
static void WriteModeWordTelemetry(struct SCType *S)
{
   static FILE *file;
   AcFswStatus status;
   long id;

   if (S == NULL || !OutFlag || S->ID != 0 ||
       AcFswManagerGetStatus(&status) != 0)
      return;
   id = 0;
   if (file == NULL) {
      file = FileOpen(InOutPath, "FswModeWords.csv", "w");
      if (file == NULL) return;
      fprintf(file,
         "Time,ScId,ExecutionState,Fault,LastStage,"
         "WorkMode,DeterminationMode,GuidanceMode,ControlPlan,"
         "DeterminationStrategy,AttitudeMode,RateMode,DeterminationValidMask,"
          "WorkWord,DeterminationWord,GuidanceWord,ControlWord,"
          "RuleId,RulePriority,ConditionFlags,FaultFlags,HealthFlags,"
          "Transitioned,Entered,"
          "MagneticPhase,MagneticCycleIndex,MagneticReadRequest,"
          "MagneticReadAllowed,MagneticCycleCompleted,"
          "UnloadPhase,UnloadInhibitMask,UnloadRequested,"
          "UnloadDipoleX,UnloadDipoleY,UnloadDipoleZ\n");
   }
   fprintf(file,
      "%.17g,%ld,%d,%d,%d,%u,%u,%u,%u,%u,%u,%u,%llu,"
      "%u,%u,%u,%u,"
      "%u,%d,%llu,%llu,%llu,%d,%d,"
      "%u,%llu,%d,%d,%d,%u,%u,%d,%.17g,%.17g,%.17g\n",
      S->AC.Time, id, (int)status.execution_state, (int)status.fault,
      status.last_stage, status.work_mode_id,
      status.determination_mode_id, status.guidance_mode_id,
      status.control_plan_id, status.determination_strategy,
      status.determination_attitude_mode, status.determination_rate_mode,
      (unsigned long long)status.determination_valid_mask,
      status.work_word,
      status.determination_word, status.guidance_word,
      status.control_word, status.work_mode_rule_id,
      status.work_mode_rule_priority,
      (unsigned long long)status.condition_flags,
      (unsigned long long)status.fault_flags,
      (unsigned long long)status.health_flags,
      status.work_mode_transitioned, status.work_mode_entered,
      (unsigned int)status.magnetic_phase,
      (unsigned long long)status.magnetic_cycle_index,
      status.magnetic_read_request, status.magnetic_read_allowed,
      status.magnetic_cycle_completed,
      (unsigned int)status.momentum_unload_phase,
      status.momentum_unload_inhibit_mask,
      status.momentum_unload_requested,
      status.momentum_unload_dipole_b_a_m2[0],
      status.momentum_unload_dipole_b_a_m2[1],
      status.momentum_unload_dipole_b_a_m2[2]);
   fflush(file);
}
/**********************************************************************/
static void WriteSensorTelemetry(struct SCType *S)
{
   static FILE *file;
   AcFswTelemetry telemetry;
   size_t i;
   size_t k;

   if (S == NULL || !OutFlag || S->ID != 0 ||
       AcFswManagerGetTelemetry(&telemetry) != 0)
      return;
   if (file == NULL) {
      file = FileOpen(InOutPath, "FswSensorTelemetry.csv", "w");
      if (file == NULL) return;
      fprintf(file,
         "Time,ScId,MeasurementValidMask,GyroX,GyroY,GyroZ,"
         "MagX,MagY,MagZ,SunX,SunY,SunZ,StarCount,StarValidMask");
      for (k = 0u; k < GNC_FSW_MAX_STAR_TRACKERS; ++k)
         fprintf(file, ",Star%luQ1,Star%luQ2,Star%luQ3,Star%luQ4",
                 (unsigned long)k, (unsigned long)k,
                 (unsigned long)k, (unsigned long)k);
      fprintf(file, ",WheelCount");
      for (k = 0u; k < AC_FSW_MAX_WHEELS; ++k)
         fprintf(file, ",Wheel%luRpm", (unsigned long)k);
      fprintf(file, "\n");
   }
   fprintf(file, "%.17g,%ld,%llu",
      telemetry.time_j2000_s, telemetry.spacecraft_id,
      (unsigned long long)telemetry.measurement_valid_mask);
   for (i = 0u; i < 3u; ++i)
      fprintf(file, ",%.17g", telemetry.measurement_gyro_rate_b_rad_s[i]);
   for (i = 0u; i < 3u; ++i)
      fprintf(file, ",%.17g", telemetry.measurement_magnetic_field_b_t[i]);
   for (i = 0u; i < 3u; ++i)
      fprintf(file, ",%.17g", telemetry.measurement_sun_vector_b_unit[i]);
   fprintf(file, ",%lu,%u",
      (unsigned long)telemetry.measurement_star_tracker_count,
      (unsigned int)telemetry.measurement_star_valid_mask);
   for (k = 0u; k < GNC_FSW_MAX_STAR_TRACKERS; ++k) {
      for (i = 0u; i < 4u; ++i)
         fprintf(file, ",%.17g",
                 telemetry.measurement_star_q_bn_scalar_last[k][i]);
   }
   fprintf(file, ",%lu", (unsigned long)telemetry.measurement_wheel_count);
   for (k = 0u; k < AC_FSW_MAX_WHEELS; ++k)
      fprintf(file, ",%.17g", telemetry.measurement_wheel_speed_rpm[k]);
   fprintf(file, "\n");
   fflush(file);
}

/**********************************************************************/
static void WriteTaskTelemetry(struct SCType *S)
{
   static FILE *file;
   AcFswTelemetry telemetry;

   if (S == NULL || !OutFlag || S->ID != 0 ||
       AcFswManagerGetTelemetry(&telemetry) != 0)
      return;
   if (file == NULL) {
      file = FileOpen(InOutPath, "TaskTelemetry.csv", "w");
      if (file == NULL) return;
      AcTaskTelemetryWriteHeader(file);
   }
   AcTaskTelemetryWriteRow(
      file,
      telemetry.time_j2000_s,
      telemetry.work_mode_id,
      telemetry.task_metric_values,
      telemetry.task_metric_count);
   fflush(file);
}

/**********************************************************************/
/* Transition cause by compiled runtime-plan rule id. The runtime plan assigns
 * stable sequential rule IDs, independent of the source mode-program IDs, so
 * the mapping must use those compiled IDs. */
typedef struct AcTransitionCauseRow {
   uint32_t rule_id;
   const char *cause;
} AcTransitionCauseRow;

static const AcTransitionCauseRow TransitionCauses[] = {
   {1u, "normal_complete"}, {2u, "normal_complete"},
   {3u, "normal_complete"}, {4u, "normal_complete"},
   {5u, "normal_complete"}, {6u, "command"}, {7u, "command"},
   {8u, "command"}, {9u, "health"}, {10u, "fault"},
   {11u, "fault"}, {12u, "fault"}, {13u, "fault"}, {14u, "fault"},
   {15u, "fault"}, {16u, "fault"}
};

static const char *TransitionCause(uint32_t rule_id)
{
   size_t i;

   for (i = 0u; i < sizeof(TransitionCauses) / sizeof(TransitionCauses[0]); ++i) {
      if (TransitionCauses[i].rule_id == rule_id)
         return TransitionCauses[i].cause;
   }
   return "initial";
}

/**********************************************************************/
static void WriteModeEventTelemetry(struct SCType *S)
{
   static FILE *file;
   AcFswTelemetry telemetry;

   if (S == NULL || !OutFlag || S->ID != 0 ||
       AcFswManagerGetTelemetry(&telemetry) != 0)
      return;
   if (file == NULL) {
      file = FileOpen(InOutPath, "ModeEvents.csv", "w");
      if (file == NULL) return;
      fprintf(file,
         "TimeSec,Entered,EnteredModeId,RuleId,TransitionCause\n");
   }
   fprintf(file, "%.17g,%d,%u,%u,%s\n",
      telemetry.time_j2000_s, telemetry.work_mode_entered,
      telemetry.work_mode_id, telemetry.work_mode_rule_id,
      TransitionCause(telemetry.work_mode_rule_id));
   fflush(file);
}

/**********************************************************************/
static void WriteQualificationTelemetry(struct SCType *S)
{
   static FILE *file;
   AcFswTelemetry telemetry;
   const double *metric;
   const double *q;
   double wheel_speed[AC_FSW_MAX_WHEELS] = {0.0};
   double wheel_torque[AC_FSW_MAX_WHEELS] = {0.0};
   double expected_lvlh_q_bn[4] = {0.0, 0.0, 0.0, 1.0};
   double magnetic_torque_b_nm[3] = {0.0};
   double magnetic_power_w;
   size_t i;
   int rate_valid, wheel_valid, gps_valid;
   int maneuver_reference_complete;

   if (S == NULL || !OutFlag || S->ID != 0 ||
       AcFswManagerGetTelemetry(&telemetry) != 0)
      return;
   if (file == NULL) {
      file = FileOpen(InOutPath, "RuntimeTelemetry.csv", "w");
      if (file == NULL) return;
      fprintf(file,
         "TimeSec,ModeId,BodyRateMaxDegS,RateValid,"
         "WheelSpeedErrorMaxRpm,WheelFeedbackValid,SunErrorDeg,"
         "AttitudeValid,SunVectorValid,ManeuverComplete,"
         "EstimatedAttitudeErrorArcmin,GpsValid,"
         "TruthQbnX,TruthQbnY,TruthQbnZ,TruthQbnS,"
         "ExpectedQbnX,ExpectedQbnY,ExpectedQbnZ,ExpectedQbnS,"
         "ExpectedLvlhQbnX,ExpectedLvlhQbnY,ExpectedLvlhQbnZ,"
         "ExpectedLvlhQbnS,TruthRateBXRadS,TruthRateBYRadS,"
         "TruthRateBZRadS,WheelTorqueCmd0Nm,WheelTorqueCmd1Nm,"
         "WheelTorqueCmd2Nm,WheelTorqueCmd3Nm,WheelSpeed0Rpm,"
         "WheelSpeed1Rpm,WheelSpeed2Rpm,WheelSpeed3Rpm,"
         "MagneticFieldBX_T,MagneticFieldBY_T,MagneticFieldBZ_T,"
         "MagneticFieldDerivativeBX_T_s,MagneticFieldDerivativeBY_T_s,"
         "MagneticFieldDerivativeBZ_T_s,MagneticDesiredDipoleBX_A_m2,"
         "MagneticDesiredDipoleBY_A_m2,MagneticDesiredDipoleBZ_A_m2,"
         "MagneticActualDipoleBX_A_m2,MagneticActualDipoleBY_A_m2,"
         "MagneticActualDipoleBZ_A_m2,MagneticSwitchX,MagneticSwitchY,"
         "MagneticSwitchZ,MagneticTorqueBX_Nm,MagneticTorqueBY_Nm,"
         "MagneticTorqueBZ_Nm,MagneticPowerDot_W\n");
   }
   metric = telemetry.task_metric_values;
   q = telemetry.reference_q_bn_scalar_last;
   rate_valid =
      (telemetry.measurement_valid_mask & GNC_FSW_GYRO_VALID) != 0u;
   wheel_valid =
      (telemetry.measurement_valid_mask & GNC_FSW_WHEEL_FEEDBACK_VALID) != 0u;
   gps_valid =
      (telemetry.determination_valid_mask & GNC_FSW_EPHEMERIS_VALID) != 0u;
   (void)ExpectedLvlhQuaternion(S, expected_lvlh_q_bn);
   maneuver_reference_complete =
      metric[AC_TASK_TELEMETRY_MANEUVER_REFERENCE_COMPLETE] > 0.5;
   for (i = 0u; i < telemetry.measurement_wheel_count &&
                    i < AC_FSW_MAX_WHEELS; ++i)
      wheel_speed[i] = telemetry.measurement_wheel_speed_rpm[i];
   for (i = 0u; i < telemetry.wheel_count &&
                    i < AC_FSW_MAX_WHEELS; ++i)
      wheel_torque[i] = telemetry.wheel_rotor_torque_nm[i];
   AcFswCross3(telemetry.magnetic_actual_dipole_b_a_m2,
               telemetry.magnetic_control_field_b_t,
               magnetic_torque_b_nm);
   magnetic_power_w = AcFswDot3(magnetic_torque_b_nm,
                                telemetry.estimated_rate_b_rad_s);
   fprintf(file,
      "%.17g,%u,%.17g,%d,%.17g,%d,%.17g,%.17g,%.17g,%d,"
      "%.17g,%d,"
      "%.17g,%.17g,%.17g,%.17g,"
      "%.17g,%.17g,%.17g,%.17g,"
      "%.17g,%.17g,%.17g,%.17g,"
      "%.17g,%.17g,%.17g,"
      "%.17g,%.17g,%.17g,%.17g,"
      "%.17g,%.17g,%.17g,%.17g,"
      "%.17g,%.17g,%.17g,%.17g,%.17g,%.17g,"
      "%.17g,%.17g,%.17g,%.17g,%.17g,%.17g,"
      "%d,%d,%d,%.17g,%.17g,%.17g,%.17g\n",
      telemetry.time_j2000_s, telemetry.work_mode_id,
      metric[AC_TASK_TELEMETRY_BODY_RATE_MAX_DEG_S], rate_valid,
      metric[AC_TASK_TELEMETRY_WHEEL_SPEED_ERROR_MAX_RPM], wheel_valid,
      metric[AC_TASK_TELEMETRY_SUN_ERROR_DEG],
      metric[AC_TASK_TELEMETRY_ATTITUDE_VALID],
      metric[AC_TASK_TELEMETRY_SUN_VECTOR_VALID],
      maneuver_reference_complete,
      60.0 * metric[AC_TASK_TELEMETRY_ATTITUDE_ERROR_DEG], gps_valid,
      S->B[0].qn[0], S->B[0].qn[1], S->B[0].qn[2], S->B[0].qn[3],
      q[0], q[1], q[2], q[3],
      expected_lvlh_q_bn[0], expected_lvlh_q_bn[1],
      expected_lvlh_q_bn[2], expected_lvlh_q_bn[3],
      S->B[0].wn[0], S->B[0].wn[1], S->B[0].wn[2],
      wheel_torque[0], wheel_torque[1], wheel_torque[2], wheel_torque[3],
      wheel_speed[0], wheel_speed[1], wheel_speed[2], wheel_speed[3],
      telemetry.magnetic_control_field_b_t[0],
      telemetry.magnetic_control_field_b_t[1],
      telemetry.magnetic_control_field_b_t[2],
      telemetry.magnetic_field_derivative_b_t_s[0],
      telemetry.magnetic_field_derivative_b_t_s[1],
      telemetry.magnetic_field_derivative_b_t_s[2],
      telemetry.magnetic_desired_dipole_b_a_m2[0],
      telemetry.magnetic_desired_dipole_b_a_m2[1],
      telemetry.magnetic_desired_dipole_b_a_m2[2],
      telemetry.magnetic_actual_dipole_b_a_m2[0],
      telemetry.magnetic_actual_dipole_b_a_m2[1],
      telemetry.magnetic_actual_dipole_b_a_m2[2],
      telemetry.magnetic_switch_command[0],
      telemetry.magnetic_switch_command[1],
      telemetry.magnetic_switch_command[2],
      magnetic_torque_b_nm[0], magnetic_torque_b_nm[1],
      magnetic_torque_b_nm[2], magnetic_power_w);
   fflush(file);
}

/**********************************************************************/
void CfsFSW(struct SCType *S)
{
   AcFsw(&S->AC);
   WriteModeWordTelemetry(S);
   WriteSensorTelemetry(S);
   WriteTaskTelemetry(S);
   WriteModeEventTelemetry(S);
   WriteQualificationTelemetry(S);
}

/**********************************************************************/
void FlightSoftWare(struct SCType *S)
{
   S->FswSampleCounter++;
   if (S->FswSampleCounter >= S->FswMaxCounter) {
      S->FswSampleCounter = 0;
      if (S->FswTag == CFS_FSW) CfsFSW(S);
   }
   MapCmdsToActuators(S);
}
