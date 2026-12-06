/*    This file is distributed with 42,                               */
/*    the (mostly harmless) spacecraft dynamics simulation            */
/*    created by Eric Stoneking of NASA Goddard Space Flight Center   */

/*    Copyright 2010 United States Government                         */
/*    as represented by the Administrator                             */
/*    of the National Aeronautics and Space Administration.           */

/*    No copyright is claimed in the United States                    */
/*    under Title 17, U.S. Code.                                      */

/*    All Other Rights Reserved.                                      */


#ifndef __ACTYPES_H__
#define __ACTYPES_H__

struct CmdVecType {
   long Mode;
   long Frame;
   long TrgType;
   long TrgWorld;
   long TrgSC;
   long TrgBody;
   double N[3];
   double W[3];
   double L[3];
   double R[3];
   double T[3];
   double wn[3];
};

struct CmdType {
   double qrl[4];
   double qrn[4];
   double AngRate[3];
   double Ang[3];
   double PosRate[3];
   double Pos[3];
   long Parm;
   long Frame;
   long RotSeq;
   double wrn[3];
   double SpinRate;
   double Hvr[3];
   double Hvn[3];
   double OldCRN[3][3];
   struct CmdVecType PriVec;
   struct CmdVecType SecVec;
};

struct AcBodyType {
   double mass;
   double cm[3];
   double MOI[3][3];
};

struct AcJointType {
   long IsSpherical;
   long RotDOF;
   long TrnDOF;
   long RotSeq;
   long TrnSeq;
   double CGiBi[3][3];
   double CBoGo[3][3];
   double AngGain[3];
   double AngRateGain[3];
   double PosGain[3];
   double PosRateGain[3];
   double MaxAngRate[3];
   double MaxPosRate[3];
   double MaxTrq[3];
   double MaxFrc[3];
   double Ang[3];
   double AngRate[3];
   double Pos[3];
   double PosRate[3];
   double COI[3][3];
   struct CmdType GCmd;
};

struct AcGyroType {
   double Axis[3];
   double Rate;
};

struct AcMagnetometerType {
   double Axis[3];
   double Field;
};

struct AcCssType {
   long Body;
   double Axis[3];
   double Scale;
   long Valid;
   double Illum;
};

struct AcFssType {
   double qb[4];
   double CB[3][3];
   long Valid;
   double SunAng[2];
   double SunVecS[3];
   double SunVecB[3];
};

struct AcStarTrackerType {
   double qb[4];
   double CB[3][3];
   long Valid;
   double qn[4];
   double qbn[4];
};

struct AcGpsType {
   long Valid;
   long Rollover;
   long Week;
   double Sec;
   double PosN[3];
   double VelN[3];
   double PosW[3];
   double VelW[3];
   double Lng;
   double Lat;
   double Alt;
   double WgsLng;
   double WgsLat;
   double WgsAlt;
};

struct AcAccelType {
   double PosB[3];
   double Axis[3];
   double Acc;
};

struct AcEarthSensorType {
   long Valid;
   double Roll;
   double Pitch;
};

struct AcWhlType {
   long Body;
   double Axis[3];
   double DistVec[3];
   double J;
   double Tmax;
   double Hmax;
   double H;
   double Tcmd;
   double w;
};

struct AcMtbType {
   double Axis[3];
   double DistVec[3];
   double Mmax;
   double Mcmd;
};

struct AcThrType {
   long Body;
   double PosB[3];
   double Axis[3];
   double rxA[3];
   double Fmax;
   double PulseWidthCmd;
   double ThrustLevelCmd;
   double Fcmd;
};

struct AcInstantCtrlType {
   double wc;
   double amax;
   double vmax;
   double Kprec;
   double Knute;
   long Init;
   double Tcmd[3];
   double qbr[4];
   double therr[3];
   double werr[3];
};

struct AcSandboxCtrlType {
   double Kr[3];
   double Kp[3];
   long Init;
   double therr[3];
   double werr[3];
   double Tcmd[3];
};

struct AcSpinnerCtrlType {
   double Ispin;
   double Itrans;
   double SpinRate;
   double Knute;
   double Kprec;
   long Init;
   double Bold1;
   double Bold2;
   double xold;
   double yold;
   double rvn[3];
   double rvb[3];
   double Tcmd[3];
   double Mcmd[3];
};

struct AcMomBiasCtrlType {
   long Init;
};

struct AcThreeAxisCtrlType {
   double Kr[3];
   double Kp[3];
   double Kunl;
   long Init;
   double Tcmd[3];
   double Hwcmd[3];
};

struct AcIssCtrlType {
   double Kr[3];
   double Kp[3];
   double Tmax;
   long Init;
   double therr[3];
   double werr[3];
};

struct AcCmgCtrlType {
   double Kr[3];
   double Kp[3];
   long Init;
   double therr[3];
   double werr[3];
   double Tcmd[3];
   double AngRateCmd[4];
};

struct AcThrCtrlType {
   double Kw[3];
   double Kth[3];
   double Kv;
   double Kp;
   long Init;
};

struct AcCfsCtrlType {
   double Kr[3];
   double Kp[3];
   double Kunl;
   long Init;
   double therr[3];
   double werr[3];
   double ierr[3];
};

struct AcThrSteerCtrlType {
   double Kr[3];
   double Kp[3];
   long Init;
   double therr[3];
   double werr[3];
   double ierr[3];
   double Tcmd[3];
};

struct AcType {
   long ID;
   long Nb;
   long Ng;
   long Nwhl;
   long Nmtb;
   long Nthr;
   long Ngyro;
   long Nmag;
   long Ncss;
   long Nfss;
   long Nst;
   long Ngps;
   long Nacc;
   double Pi;
   double TwoPi;
   double DT;
   double mass;
   double cm[3];
   double MOI[3][3];
   double svb[3];
   double bvb[3];
   double Hvb[3];
   long Init;
   double Time;
   long Mode;
   double wbn[3];
   double qbn[4];
   double CBN[3][3];
   double CLN[3][3];
   double wln[3];
   double qln[4];
   double svn[3];
   double qrn[4];
   double wrn[3];
   double qbr[4];
   double bvn[3];
   double PosN[3];
   double VelN[3];
   long SunValid;
   long MagValid;
   long EphValid;
   long StValid;
   long ReqMode;
   double Tcmd[3];
   double Mcmd[3];
   double Fcmd[3];
   double IdealTrq[3];
   double IdealFrc[3];
   struct AcBodyType *B;
   struct AcJointType *G;
   struct AcGyroType *Gyro;
   struct AcMagnetometerType *MAG;
   struct AcCssType *CSS;
   struct AcFssType *FSS;
   struct AcStarTrackerType *ST;
   struct AcGpsType *GPS;
   struct AcAccelType *Accel;
   struct AcEarthSensorType ES;
   struct AcWhlType *Whl;
   struct AcMtbType *MTB;
   struct AcThrType *Thr;
   struct AcInstantCtrlType InstantCtrl;
   struct AcSandboxCtrlType SandboxCtrl;
   struct AcSpinnerCtrlType SpinnerCtrl;
   struct AcMomBiasCtrlType MomBiasCtrl;
   struct AcThreeAxisCtrlType ThreeAxisCtrl;
   struct AcIssCtrlType IssCtrl;
   struct AcCmgCtrlType CmgCtrl;
   struct AcThrCtrlType ThrCtrl;
   struct AcCfsCtrlType CfsCtrl;
   struct AcThrSteerCtrlType ThrSteerCtrl;
   struct CmdType Cmd;
};

#if _AC_STANDALONE_
#include <sys/socket.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <netdb.h>
#define SOCKET int

struct AcIpcType {
   long Init;
   long Enabled;
   long Port;
   long AllowBlocking;
   SOCKET Socket;
   char *AcInBuf;
   long AcInBufLen;
   char *AcOutBuf;
   long AcOutBufLen;
   char *AcTblBuf;
   long AcTblBufLen;
};
#endif

#endif /* __ACTYPES_H__ */
