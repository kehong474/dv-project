/**
 * @file ac_mag_unload.h
 * @brief Canonical magnetic unloading reference.
 */
#ifndef GNC_AC_MAG_UNLOAD_H
#define GNC_AC_MAG_UNLOAD_H

#include "gnc/gnc_types.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct gnc_ac_mag_unload_input {
   double wheel_momentum_reference_b_nms[3]; /**< Desired momentum [N m s], body. */
   double wheel_momentum_b_nms[3]; /**< Actual momentum [N m s], body. */
   double magnetic_field_b_t[3]; /**< Body field [T]. */
} gnc_ac_mag_unload_input;

typedef struct gnc_ac_mag_unload_params {
   double unload_gain_per_s; /**< Nonnegative momentum-error feedback gain [1/s]. */
   double magnetic_field_min_t; /**< Positive minimum usable field norm [T]. */
} gnc_ac_mag_unload_params;

typedef struct gnc_ac_mag_unload_output {
   double dipole_b_a_m2[3]; /**< Continuous desired body dipole [A m^2]. */
   double momentum_error_b_nms[3]; /**< reference minus actual momentum [N m s]. */
   double magnetic_field_norm_t; /**< Norm of input body field [T]. */
} gnc_ac_mag_unload_output;

int gnc_ac_mag_unload_step(
   const gnc_ac_mag_unload_input *input,
   const gnc_ac_mag_unload_params *params,
   gnc_ac_mag_unload_output *output);

#ifdef __cplusplus
}
#endif

#endif /* GNC_AC_MAG_UNLOAD_H */
