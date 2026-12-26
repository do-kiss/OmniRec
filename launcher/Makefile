# Reuse the same Atmosphere runtime as the capture module.
.PHONY: all clean
all:
	$(MAKE) -f ../stratosphere/sys-omnirec/Makefile CURRENT_DIRECTORY="$(CURDIR)" TARGET=omnirec-launch nx_release
	cp out/nintendo_nx_arm64_armv8a/release/omnirec-launch.nsp .
clean:
	$(MAKE) -f ../stratosphere/sys-omnirec/Makefile CURRENT_DIRECTORY="$(CURDIR)" clean-nx_release
	rm -f omnirec-launch.nsp
