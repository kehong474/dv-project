/**
 * @file ac_mag_speeddamp.h
 * @brief Canonical B-dot damping reference.
 */
#ifndef GNC_AC_MAG_SPEEDDAMP_H
#define GNC_AC_MAG_SPEEDDAMP_H

#include "gnc/gnc_types.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct gnc_ac_mag_speeddamp_input {
   double magnetic_field_derivative_b_t_s[3]; /**< Body B-dot [T/s]. */
} gnc_ac_mag_speeddamp_input;

typedef struct gnc_ac_mag_speeddamp_params {
   double p0_a_m2; /**< Nonnegative per-axis dipole magnitude [A m^2]. */
} gnc_ac_mag_speeddamp_params;

typedef struct gnc_ac_mag_speeddamp_output {
   double magnetic_moment_cmd_b_a_m2[3]; /**< Body dipole [A m^2]. */
   double magnetic_field_derivative_b_t_s[3]; /**< Consumed body B-dot [T/s]. */
} gnc_ac_mag_speeddamp_output;

int gnc_ac_mag_speeddamp_step(
   const gnc_ac_mag_speeddamp_input *input,
   const gnc_ac_mag_speeddamp_params *params,
   gnc_ac_mag_speeddamp_output *output);

#ifdef __cplusplus
}
#endif

#endif /* GNC_AC_MAG_SPEEDDAMP_H */
