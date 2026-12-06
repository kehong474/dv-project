#ifndef AC_FSW_H
#define AC_FSW_H

struct AcType;
struct SCType;

#ifdef __cplusplus
extern "C" {
#endif

void InitAC(struct SCType *S);
void MapCmdsToActuators(struct SCType *S);
void FlightSoftWare(struct SCType *S);
void AcFsw(struct AcType *ac);

#ifdef __cplusplus
}
#endif

#endif /* AC_FSW_H */
