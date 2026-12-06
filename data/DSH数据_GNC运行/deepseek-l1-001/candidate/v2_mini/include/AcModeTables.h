#ifndef AC_MODE_TABLES_H
#define AC_MODE_TABLES_H

#include "AcFswTypes.h"

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/*
 * Stable generated-table interface.
 *
 * The generated implementation is expected at:
 *   include/AcModeTables.generated.h
 *   src/AcModeTables.generated.c
 *
 * This header intentionally declares the functions instead of including the
 * generated header so the runtime contracts are available before generation.
 */
int AcModeTablesValidate(void);
const AcFswConfig *AcModeTableDefaultConfig(void);
const AcWorkModeDefinition *AcModeTableFindWorkMode(uint32_t work_mode_id);
uint32_t AcModePackControlWord(const AcControlPlan *plan);

/*
 * Transition actions.
 *
 * A transition rule may declare side effects that the runtime executes when
 * the rule fires. The mission declares them as data in the work mode table
 * (transitions[].actions); the generated table below carries them and
 * AcWorkMode dispatches them, so no hand-written C knows which rule latches
 * which destination. A rule carries at most one action of each kind.
 */
typedef enum AcWorkModeActionKind {
   AC_WORK_MODE_ACTION_LATCH_SLEW_DESTINATION = 1
} AcWorkModeActionKind;

typedef struct AcWorkModeTransitionAction {
   uint32_t rule_id;
   AcWorkModeActionKind kind;
   /* latch_slew_destination: work mode the slew leg is aimed at. */
   uint32_t destination_mode_id;
} AcWorkModeTransitionAction;

/* NULL when the fired rule declares no action. */
const AcWorkModeTransitionAction *AcModeTableTransitionAction(uint32_t rule_id);

#ifdef __cplusplus
}
#endif

#endif /* AC_MODE_TABLES_H */
