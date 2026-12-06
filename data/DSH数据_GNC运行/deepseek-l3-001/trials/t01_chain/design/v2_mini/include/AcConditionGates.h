#ifndef AC_CONDITION_GATES_H
#define AC_CONDITION_GATES_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Defined by AcFswTypes.h, which includes this header for the gate state. */
struct AcFswContext;

/*
 * Declarative mode-transition gates.
 *
 * A gate is one condition bit of the work-mode table. Instead of hand-writing
 * a producer per bit, the mission declares what the bit means and the
 * generator emits a table that this evaluator interprets. Only three things
 * stay in code: the value of a mission-specific metric (published as a
 * signal), an "extension" gate whose predicate is genuinely outside the
 * catalogue, and the fault policy constants of the runtime itself.
 *
 * The workflow owns the names and semantics; the numeric encoding below is
 * runtime-owned and must stay in sync with
 * gnc_skills/skills/common/scripts/transition_gates.py (a consistency test
 * compares both sides).
 */

typedef enum AcConditionPrimitive {
   AC_CONDITION_PRIMITIVE_THRESHOLD = 0,
   AC_CONDITION_PRIMITIVE_TIMEOUT = 1,
   AC_CONDITION_PRIMITIVE_COMMAND = 2,
   AC_CONDITION_PRIMITIVE_FLAG = 3,
   AC_CONDITION_PRIMITIVE_RECOVERY = 4,
   AC_CONDITION_PRIMITIVE_EXTENSION = 5,
   AC_CONDITION_PRIMITIVE_COUNT = 6
} AcConditionPrimitive;

typedef enum AcConditionComparator {
   AC_CONDITION_COMPARATOR_LT = 0,
   AC_CONDITION_COMPARATOR_LE = 1,
   AC_CONDITION_COMPARATOR_GT = 2,
   AC_CONDITION_COMPARATOR_GE = 3,
   AC_CONDITION_COMPARATOR_EQ = 4,
   AC_CONDITION_COMPARATOR_NE = 5,
   AC_CONDITION_COMPARATOR_COUNT = 6
} AcConditionComparator;

typedef enum AcConditionFlag {
   AC_CONDITION_FLAG_MANEUVER_REFERENCE_COMPLETE = 0,
   AC_CONDITION_FLAG_MOMENTUM_UNLOAD_REQUESTED = 1,
   AC_CONDITION_FLAG_COUNT = 2
} AcConditionFlag;

/* Fault names accepted by the recovery primitive, mapped onto the persistent
 * fault bits declared by AcFswTypes.h. */
typedef enum AcConditionFault {
   AC_CONDITION_FAULT_SENSOR = 0,
   AC_CONDITION_FAULT_ACTUATOR = 1,
   AC_CONDITION_FAULT_CONFIGURATION = 2,
   AC_CONDITION_FAULT_EXECUTION = 3,
   AC_CONDITION_FAULT_COUNT = 4
} AcConditionFault;

/* One metric comparison. ``signal`` indexes the published signal array, so a
 * clause is false while the producer reports the value as invalid. */
typedef struct AcConditionClause {
   uint16_t signal;
   uint8_t comparator;
   uint8_t reserved;
   double threshold;
} AcConditionClause;

typedef struct AcConditionGate {
   const char *name;
   /* Reviewable summary of the primitive parameters (command id, fault list,
    * flag and destination, ...); never evaluated. */
   const char *detail;
   const AcConditionClause *all_of;
   const AcConditionClause *any_of;
   const AcConditionClause *none_of;
   const uint16_t *validity;
   const uint16_t *requires_all;
   const uint16_t *requires_any;
   double seconds;
   double dwell_s;
   uint32_t forbidden_fault_mask;
   int32_t mode_id;
   int32_t match_destination;
   uint16_t all_of_count;
   uint16_t any_of_count;
   uint16_t none_of_count;
   uint16_t validity_count;
   uint16_t requires_all_count;
   uint16_t requires_any_count;
   uint8_t bit;
   uint8_t primitive;
   uint8_t latch;
   uint8_t reset_on_violation;
   uint8_t required_ready;
   uint8_t flag;
   uint8_t reserved[2];
} AcConditionGate;

/* Per-gate dwell/latch memory, owned by AcFswContext. */
typedef struct AcConditionGateState {
   double held_s;
   int32_t armed_mode;
   uint8_t active;
   uint8_t latched;
   uint8_t reserved[2];
} AcConditionGateState;

/* Condition bits 10..31 are task-owned; the workflow allocates them. */
#define AC_CONDITION_GATE_STATE_LIMIT 32u

/* Implemented by the generated gate table (AcConditionGates.generated.c). */
const AcConditionGate *AcConditionGateTable(size_t *count);

/* Evaluates every primitive gate and writes its condition bit. Extension gates
 * are produced by task code and are only read here. Returns 0 on success. */
int AcConditionGatesEvaluate(struct AcFswContext *context);

#ifdef __cplusplus
}
#endif

#endif /* AC_CONDITION_GATES_H */
