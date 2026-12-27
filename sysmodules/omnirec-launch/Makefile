# Reuse the same Atmosphere runtime as the capture module.
.PHONY: all clean
all:
	$(MAKE) -f ../sys-omnirec/Makefile nx_release
	cp out/nintendo_nx_arm64_armv8a/release/omnirec-launch.nsp .
clean:
	$(MAKE) -f ../sys-omnirec/Makefile clean-nx_release
	rm -f omnirec-launch.nsp
