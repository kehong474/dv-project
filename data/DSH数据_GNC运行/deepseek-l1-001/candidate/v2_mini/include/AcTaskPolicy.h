#ifndef AC_TASK_POLICY_H
#define AC_TASK_POLICY_H

/* Handwritten task policy types. Extend these and their callers for a new task;
 * the JSON generator is an optional authoring path, not a runtime interpreter. */
typedef struct AcMissionPolicy {
   double detumble_rate_max_deg_s;
   double wheel_speed_error_max_rpm;
   double sun_capture_rate_max_deg_s;
   double sun_capture_error_max_deg;
   double maneuver_rate_max_deg_s;
   double maneuver_error_max_deg;
   double target_sun_axis_b_unit[3];
} AcMissionPolicy;

typedef struct AcManeuverPolicy {
   double axis_reference_unit[3];
   double angle_deg;
} AcManeuverPolicy;

const AcMissionPolicy *AcMissionPolicyDefault(void);
const AcManeuverPolicy *AcManeuverPolicyDefault(void);
int AcTaskPolicyValidate(const AcMissionPolicy *mission,
                         const AcManeuverPolicy *maneuver);
#endif
