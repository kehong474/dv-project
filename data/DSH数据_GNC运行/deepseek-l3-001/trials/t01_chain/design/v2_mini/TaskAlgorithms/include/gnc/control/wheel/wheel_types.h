/**
 * @file wheel_types.h
 * @brief Algorithm-local reaction-wheel feedback contract.
 */
#ifndef GNC_CONTROL_WHEEL_TYPES_H
#define GNC_CONTROL_WHEEL_TYPES_H

#ifdef __cplusplus
extern "C" {
#endif

typedef struct gnc_wheel_feedback {
   double axis_b_unit[3]; /**< Unit positive rotor axis in body coordinates. */
   double momentum_nms; /**< Signed rotor momentum along the axis [N m s]. */
   double speed_rad_s; /**< Signed rotor speed [rad/s]. */
   double speed_rpm; /**< Continuous rotor speed [rpm]. */
   double speed_quantized_rpm; /**< Quantized telemetry speed [rpm]. */
   double inertia_kg_m2; /**< Positive rotor inertia [kg m^2]. */
   double torque_limit_nm; /**< Positive absolute torque limit [N m]. */
   double momentum_limit_nms; /**< Positive absolute momentum limit [N m s]. */
} gnc_wheel_feedback;

#ifdef __cplusplus
}
#endif

#endif /* GNC_CONTROL_WHEEL_TYPES_H */
