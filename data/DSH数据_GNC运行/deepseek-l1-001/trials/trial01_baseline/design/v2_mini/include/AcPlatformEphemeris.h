#ifndef AC_PLATFORM_EPHEMERIS_H
#define AC_PLATFORM_EPHEMERIS_H
struct AcType;
/* N frame, metres and metres/second. GPS has priority in ascending receiver
 * order. Configured but unavailable GPS never falls back to simulator truth. */
int AcPlatformEphemeris(const struct AcType *ac, double position_n[3],
                        double velocity_n[3]);
#endif
