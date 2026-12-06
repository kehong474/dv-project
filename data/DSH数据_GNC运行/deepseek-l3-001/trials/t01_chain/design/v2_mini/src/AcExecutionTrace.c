#include "AcExecutionTrace.h"
#ifdef AC_EXECUTION_TRACE
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
typedef struct { const char *id, *provider, *site; int stage, accepted; } Event;
static Event events[128];
static size_t count;
static uint64_t cycle_id;
static FILE *stream;
static int active;
static void Finish(void) { AcTraceEnd(0); if(stream) fclose(stream); }
void AcTraceEnd(int committed)
{
   size_t i;
   if (!active) return;
   if (stream) {
      for (i=0; i<count; ++i)
         fprintf(stream, "%llu,%s,%s,1,%d,0,0,%d,0,%s,stage_%d\n",
                 (unsigned long long)cycle_id, events[i].id, events[i].provider,
                 events[i].accepted, committed, events[i].site, events[i].stage+1);
      fflush(stream);
   }
   active=0; count=0;
}
void AcTraceBegin(uint64_t cycle)
{
   const char *path;
   AcTraceEnd(0);
   if (!stream && (path=getenv("GNC_TRACE_EVENTS")) != NULL && *path) {
      stream=fopen(path,"w");
      if (!stream) { perror("GNC_TRACE_EVENTS"); exit(EXIT_FAILURE); }
      atexit(Finish);
      fputs("Cycle,AlgorithmId,Provider,Called,OutputConsumed,Overwritten,FinalContribution,ManagerCommitted,DualExecution,CallSite,Consumer\n",stream);
   }
   cycle_id=cycle; count=0; active=1;
}
void AcTraceCall(const char *id, const char *provider, const char *site, int stage)
{
   if (!stream) return;
   if (count==128) { fputs("execution trace overflow\n",stderr); exit(EXIT_FAILURE); }
   events[count++]=(Event){id,provider,site,stage,0};
}
void AcTraceAccept(int stage)
{
   size_t i;
   for(i=0;i<count;++i) if(events[i].stage==stage) events[i].accepted=1;
}
void AcTraceAcceptAlgorithm(const char *id)
{
   size_t i;
   for(i=0;i<count;++i) if(strcmp(events[i].id,id)==0) events[i].accepted=1;
}
#endif
