#include "AcTaskTelemetry.generated.h"

void AcTaskTelemetryWriteHeader(FILE *file)
{
   size_t index;
   if (file == NULL) return;
   fputs("Time,ModeId", file);
   fputs(",body_rate_max_deg_s", file);
   fputs(",wheel_speed_error_max_rpm", file);
   fputs(",attitude_valid", file);
   fputs(",sun_vector_valid", file);
   fputs(",sun_error_deg", file);
   fputs(",maneuver_reference_complete", file);
   fputs(",attitude_error_deg", file);
   fputs(",hardware_fault_active", file);
   fputs(",recovery_ready_active", file);
   fputs(",attitude_timeout_active", file);
   fputs(",mode_elapsed_since_entry_s", file);
   fputs(",payload_sun_angle_deg", file);
   fputs(",command_target_payload_sun_angle_deg", file);
   fputs(",slew_destination_inertial", file);
   fputs(",slew_destination_lvlh", file);
   fputs(",rate_valid", file);
   fputs(",wheel_feedback_valid", file);
   fputs(",y_plane_error_deg", file);
   fputs(",wheel_momentum_max_nms", file);
   fputs(",unload_active", file);
   fputs(",maneuver_angle_deg", file);
   fputc('\n', file);
   (void)index;
}

void AcTaskTelemetryWriteRow(
   FILE *file,
   double time_j2000_s,
   uint32_t work_mode_id,
   const double *values,
   size_t value_count)
{
   size_t index;
   if (file == NULL) return;
   fprintf(file, "%.17g,%u", time_j2000_s, (unsigned)work_mode_id);
   for (index = 0u; index < AC_TASK_TELEMETRY_SIGNAL_COUNT; ++index)
   {
      const double value =
         values != NULL && index < value_count ? values[index] : 0.0;
      fprintf(file, ",%.17g", value);
   }
   fputc('\n', file);
}
