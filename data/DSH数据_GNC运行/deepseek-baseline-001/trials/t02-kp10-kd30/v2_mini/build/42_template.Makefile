TEMPLATE_BUILD_DIR := $(abspath $(dir $(lastword $(MAKEFILE_LIST))))
include $(TEMPLATE_BUILD_DIR)/42_template.mk
