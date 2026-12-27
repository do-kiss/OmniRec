CONFIG_JSON := launcher.json
include $(abspath $(dir $(lastword $(MAKEFILE_LIST)))/../sys-omnirec/system_module.mk)
export LIBS += -lm
THIS_MAKEFILE := $(abspath $(dir $(THIS_MAKEFILE))/../omnirec-launch/system_module.mk)
export LDFLAGS += -Wno-error=free-nonheap-object
