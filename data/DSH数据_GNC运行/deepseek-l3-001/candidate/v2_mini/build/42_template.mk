# Independent 42 ADCS template build.
#
# This file is self-contained and has no external template dependency.

TEMPLATE_ROOT ?= $(abspath $(dir $(lastword $(MAKEFILE_LIST)))/..)
SIMDIR ?= $(abspath $(TEMPLATE_ROOT)/../42)/
OBJ_DIR ?= $(TEMPLATE_ROOT)/build/objects/
EXENAME ?= 42

PYTHON3 ?= python3
# GNU Make defines CC=cc by default, so use := here. Command-line overrides
# still take precedence.
CC := gcc
TRACE ?= 1
ENABLE_GUI ?= 0

ifeq ($(ENABLE_GUI),1)
$(error This template build intentionally supports only ENABLE_GUI=0)
endif

SIMINC := $(SIMDIR)Include/
SIMSRC := $(SIMDIR)Source/
AUTOSRC := $(SIMSRC)AutoCode/
KITINC := $(SIMDIR)Kit/Include/
KITSRC := $(SIMDIR)Kit/Source/
FSWINC := $(TEMPLATE_ROOT)/include/
FSWSRC := $(TEMPLATE_ROOT)/src/
TASKALGINC := $(TEMPLATE_ROOT)/TaskAlgorithms/include/
TASKALGSRC := $(TEMPLATE_ROOT)/TaskAlgorithms/src/
TASKALGBUILD := $(TEMPLATE_ROOT)/TaskAlgorithms/build/task_algorithms.mk
COREINC ?= $(TEMPLATE_ROOT)/../GNC_Corelib/include/

include $(TASKALGBUILD)

# Optional handwritten task modules. Paths are template-relative and may be
# nested. This manifest is deliberately separate from generated TaskAlgorithms.
TASK_MANIFEST ?= $(TEMPLATE_ROOT)/build/task_sources.mk
-include $(TASK_MANIFEST)
TASK_SOURCE_FILES ?=
TASK_INCLUDE_DIRS ?=
FSW_EXCLUDE_FILES ?=
TASK_SOURCES := $(addprefix $(TEMPLATE_ROOT)/,$(TASK_SOURCE_FILES))

SIM_SOURCES := \
   $(SIMSRC)42main.c \
   $(SIMSRC)42exec.c \
   $(SIMSRC)42actuators.c \
   $(SIMSRC)42cmd.c \
   $(SIMSRC)42commlink.c \
   $(SIMSRC)42dynamics.c \
   $(SIMSRC)42environs.c \
   $(SIMSRC)42ephem.c \
   $(SIMSRC)42init.c \
   $(SIMSRC)42ipc.c \
   $(SIMSRC)42jitter.c \
   $(SIMSRC)42joints.c \
   $(SIMSRC)42optics.c \
   $(SIMSRC)42perturb.c \
   $(SIMSRC)42report.c \
   $(SIMSRC)42sensors.c \
   $(SIMSRC)42nos3.c

KIT_SOURCES := \
   $(KITSRC)dcmkit.c \
   $(KITSRC)envkit.c \
   $(KITSRC)fswkit.c \
   $(KITSRC)iokit.c \
   $(KITSRC)mathkit.c \
   $(KITSRC)meshkit.c \
   $(KITSRC)nrlmsise00kit.c \
   $(KITSRC)orbkit.c \
   $(KITSRC)radbeltkit.c \
   $(KITSRC)sigkit.c \
   $(KITSRC)sphkit.c \
   $(KITSRC)timekit.c

AUTO_SOURCES := \
   $(AUTOSRC)WriteScToCsv.c \
   $(AUTOSRC)TxRxIPC.c

STAGED_AC_CSV_SRC := $(OBJ_DIR)/WriteAcToCsv.staged.c

FSW_SOURCES := $(filter-out $(addprefix $(TEMPLATE_ROOT)/,$(FSW_EXCLUDE_FILES)),$(wildcard $(FSWSRC)*.c))
TASKALG_CFILES ?= $(TASKALGCFILES)

SIM_OBJECTS := $(patsubst $(SIMSRC)%.c,$(OBJ_DIR)/sim_%.o,$(SIM_SOURCES))
AUTO_OBJECTS := $(patsubst $(AUTOSRC)%.c,$(OBJ_DIR)/auto_%.o,$(AUTO_SOURCES))
SIM_OBJECTS += $(OBJ_DIR)/auto_WriteAcToCsv.o
KIT_OBJECTS := $(patsubst $(KITSRC)%.c,$(OBJ_DIR)/kit_%.o,$(KIT_SOURCES))
FSW_OBJECTS := $(patsubst $(FSWSRC)%.c,$(OBJ_DIR)/fsw_%.o,$(FSW_SOURCES))
TASKALG_OBJECTS := $(patsubst $(TASKALGSRC)%.c,$(OBJ_DIR)/taskalg_%.o,$(TASKALG_CFILES))
TASK_OBJECTS := $(patsubst $(TEMPLATE_ROOT)/%.c,$(OBJ_DIR)/task/%.o,$(TASK_SOURCES))
OBJECTS := $(SIM_OBJECTS) $(AUTO_OBJECTS) $(KIT_OBJECTS) $(FSW_OBJECTS) $(TASKALG_OBJECTS) $(TASK_OBJECTS)

CFLAGS := -std=c99 -D_POSIX_C_SOURCE=200809L $(if $(filter 1,$(TRACE)),-DAC_EXECUTION_TRACE,) -g -O0 -fpic -Wall -Wshadow \
   -Wno-deprecated -I$(SIMINC) -I$(SIMSRC) -I$(KITINC) -I$(KITSRC) \
   -I$(FSWINC) -I$(TASKALGINC) -I$(COREINC) \
   $(addprefix -I$(TEMPLATE_ROOT)/,$(TASK_INCLUDE_DIRS)) \
   -MMD -MP
FSW_CFLAGS := $(CFLAGS) -Werror=implicit-function-declaration -Werror=int-conversion

EXENAME := 42
LDLIBS := -ldl -lm -lpthread

.PHONY: all clean
.DEFAULT_GOAL := all

# Track transitive includes for runtime, generated configuration and task code.
-include $(OBJECTS:.o=.d)

all: $(EXENAME)

$(EXENAME): $(OBJECTS)
	$(CC) -o $@ $(OBJECTS) $(LDLIBS)

$(OBJ_DIR):
	@$(PYTHON3) -c "from pathlib import Path; Path(r'$(OBJ_DIR)').mkdir(parents=True, exist_ok=True)"

$(OBJ_DIR)/sim_%.o: $(SIMSRC)%.c | $(OBJ_DIR)
	$(CC) $(CFLAGS) -c $< -o $@

$(OBJ_DIR)/kit_%.o: $(KITSRC)%.c | $(OBJ_DIR)
	$(CC) $(CFLAGS) -c $< -o $@

$(OBJ_DIR)/auto_%.o: $(AUTOSRC)%.c | $(OBJ_DIR)
	$(CC) $(CFLAGS) -c $< -o $@

$(STAGED_AC_CSV_SRC): $(AUTOSRC)WriteAcToCsv.c $(TEMPLATE_ROOT)/tools/prepare_write_ac_csv.py | $(OBJ_DIR)
	$(PYTHON3) $(TEMPLATE_ROOT)/tools/prepare_write_ac_csv.py --input $< --output $@

$(OBJ_DIR)/auto_WriteAcToCsv.o: $(STAGED_AC_CSV_SRC) | $(OBJ_DIR)
	$(CC) $(CFLAGS) -c $< -o $@

$(OBJ_DIR)/fsw_%.o: $(FSWSRC)%.c | $(OBJ_DIR)
	$(CC) $(FSW_CFLAGS) -c $< -o $@

$(OBJ_DIR)/taskalg_%.o: $(TASKALGSRC)%.c | $(OBJ_DIR)
	@$(PYTHON3) -c "from pathlib import Path; Path(r'$(dir $@)').mkdir(parents=True, exist_ok=True)"
	$(CC) $(FSW_CFLAGS) -c $< -o $@

$(OBJ_DIR)/task/%.o: $(TEMPLATE_ROOT)/%.c | $(OBJ_DIR)
	@$(PYTHON3) -c "from pathlib import Path; Path(r'$(dir $@)').mkdir(parents=True, exist_ok=True)"
	$(CC) $(FSW_CFLAGS) -c $< -o $@

clean:
	@$(PYTHON3) -c "import shutil; shutil.rmtree(r'$(OBJ_DIR)', ignore_errors=True)"
	@$(PYTHON3) -c "from pathlib import Path; p=Path(r'$(CURDIR)')/r'$(EXENAME)'; p.unlink(missing_ok=True)"
