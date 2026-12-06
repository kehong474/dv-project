#include "AcTaskPolicy.h"
#include <math.h>

static const AcMissionPolicy DefaultMission = {
   1.0, 5.0, 0.1, 2.0, 0.01, 1.0 / 60.0, {0.0, 0.0, 1.0}
};
static const AcManeuverPolicy DefaultManeuver = {{0.0, 1.0, 0.0}, 30.0};

const AcMissionPolicy *AcMissionPolicyDefault(void) { return &DefaultMission; }
const AcManeuverPolicy *AcManeuverPolicyDefault(void) { return &DefaultManeuver; }

int AcTaskPolicyValidate(const AcMissionPolicy *m, const AcManeuverPolicy *g)
{
   double a = 0.0, b = 0.0;
   unsigned i;
   if (!m || !g) return 0;
   if (!isfinite(m->detumble_rate_max_deg_s) || m->detumble_rate_max_deg_s < 0 ||
       !isfinite(m->wheel_speed_error_max_rpm) || m->wheel_speed_error_max_rpm < 0 ||
       !isfinite(m->sun_capture_rate_max_deg_s) || m->sun_capture_rate_max_deg_s < 0 ||
       !isfinite(m->sun_capture_error_max_deg) || m->sun_capture_error_max_deg < 0 ||
       m->sun_capture_error_max_deg > 180 ||
       !isfinite(m->maneuver_rate_max_deg_s) || m->maneuver_rate_max_deg_s < 0 ||
       !isfinite(m->maneuver_error_max_deg) || m->maneuver_error_max_deg < 0 ||
       m->maneuver_error_max_deg > 180 ||
       !isfinite(g->angle_deg) || fabs(g->angle_deg) > 180) return 0;
   for (i = 0; i < 3; ++i) {
      if (!isfinite(m->target_sun_axis_b_unit[i]) ||
          !isfinite(g->axis_reference_unit[i])) return 0;
      a += m->target_sun_axis_b_unit[i] * m->target_sun_axis_b_unit[i];
      b += g->axis_reference_unit[i] * g->axis_reference_unit[i];
   }
   return isfinite(a) && isfinite(b) && a > 1e-12 && b > 1e-12;
}
