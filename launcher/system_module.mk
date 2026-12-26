CONFIG_JSON := launcher.json
include $(abspath $(dir $(lastword $(MAKEFILE_LIST)))/../stratosphere/sys-omnirec/system_module.mk)
export LIBS += -lm
THIS_MAKEFILE := $(abspath $(dir $(THIS_MAKEFILE))/../../launcher/system_module.mk)
export LDFLAGS += -Wno-error=free-nonheap-object
