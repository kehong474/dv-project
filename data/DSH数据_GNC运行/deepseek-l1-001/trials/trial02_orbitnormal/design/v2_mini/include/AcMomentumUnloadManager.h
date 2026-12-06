#ifndef AC_MOMENTUM_UNLOAD_MANAGER_H
#define AC_MOMENTUM_UNLOAD_MANAGER_H

#include <stddef.h>
#include <stdint.h>

#include "gnc/fsw/gnc_fsw_types.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum AcMomentumUnloadPhase {
   AC_UNLOAD_OFF = 0,
   AC_UNLOAD_ARMED = 1,
   AC_UNLOAD_ACTIVE = 2,
   AC_UNLOAD_SETTLE = 3
} AcMomentumUnloadPhase;

enum AcMomentumUnloadInhibit {
   AC_UNLOAD_INHIBIT_NOT_CONFIGURED = UINT32_C(1) << 0,
   AC_UNLOAD_INHIBIT_MODE = UINT32_C(1) << 1,
   AC_UNLOAD_INHIBIT_WHEELS = UINT32_C(1) << 2,
   AC_UNLOAD_INHIBIT_MAGNETIC_FIELD = UINT32_C(1) << 3,
   AC_UNLOAD_INHIBIT_PROTOCOL = UINT32_C(1) << 4,
   AC_UNLOAD_INHIBIT_ALIGNMENT = UINT32_C(1) << 5
};

typedef struct AcMomentumUnloadParams {
   int configured;
   double control_period_s;
   double release_gain_per_s;
   double minimum_field_t;
   double alignment_cosine_limit;
   double enter_momentum_nms;
   double exit_momentum_nms;
   double enter_dwell_s;
   double exit_dwell_s;
   double dipole_limit_a_m2[3];
} AcMomentumUnloadParams;

typedef struct AcMomentumUnloadInput {
   uint64_t control_tick;
   int enabled_by_mode;
   int force_requested;
   int magnetic_field_valid;
   int magnetic_protocol_settled;
   double magnetic_field_b_t[3];
   size_t wheel_count;
   const gnc_fsw_wheel_feedback *wheels;
   const double *center_speed_rpm;
   size_t center_speed_count;
} AcMomentumUnloadInput;

typedef struct AcMomentumUnloadState {
   AcMomentumUnloadPhase phase;
   uint64_t condition_start_tick;
   uint64_t last_tick;
   double wheel_momentum_error_b_nms[3];
   double dipole_b_a_m2[3];
   int magnetic_field_initialized;
   double last_magnetic_field_b_t[3];
   int initialized;
} AcMomentumUnloadState;

typedef struct AcMomentumUnloadOutput {
   AcMomentumUnloadPhase phase;
   AcMomentumUnloadPhase previous_phase;
   uint64_t condition_start_tick;
   uint64_t condition_duration_ticks;
   double condition_duration_s;
   double wheel_momentum_error_b_nms[3];
   double wheel_momentum_error_norm_nms;
   double magnetic_field_norm_t;
   double alignment_cosine;
   double dipole_b_a_m2[3];
   uint32_t inhibit_mask;
   int transitioned;
   int unload_requested;
} AcMomentumUnloadOutput;

void AcMomentumUnloadManagerInit(AcMomentumUnloadState *state);
void AcMomentumUnloadManagerReset(AcMomentumUnloadState *state);

int AcMomentumUnloadManagerStep(
   const AcMomentumUnloadInput *input,
   const AcMomentumUnloadParams *params,
   AcMomentumUnloadState *state,
   AcMomentumUnloadOutput *output);

#ifdef __cplusplus
}
#endif

#endif /* AC_MOMENTUM_UNLOAD_MANAGER_H */
