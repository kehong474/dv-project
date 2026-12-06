#ifndef AC_EXECUTION_TRACE_H
#define AC_EXECUTION_TRACE_H
#include <stdint.h>
/* Simulation instrumentation only. Calls occur at the real call sites;
 * acceptance is recorded by the downstream stage and commit by the manager.
 * No mode-to-algorithm prediction, no heap allocation, bounded per-cycle log. */
#ifdef AC_EXECUTION_TRACE
void AcTraceBegin(uint64_t cycle);
void AcTraceCall(const char *id, const char *provider, const char *site, int stage);
void AcTraceAccept(int stage);
void AcTraceAcceptAlgorithm(const char *id);
void AcTraceEnd(int committed);
#else
#define AcTraceBegin(cycle) ((void)0)
#define AcTraceCall(id,provider,site,stage) ((void)0)
#define AcTraceAccept(stage) ((void)0)
#define AcTraceAcceptAlgorithm(id) ((void)0)
#define AcTraceEnd(committed) ((void)0)
#endif
#endif
