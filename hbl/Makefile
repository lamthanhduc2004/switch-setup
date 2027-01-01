# Loader nhúng trong forwarder. Nguồn: Sphaira (hbl/), gốc nx-hbloader.
include $(DEVKITPRO)/libnx/switch_rules
ARCH := -march=armv8-a+crc+crypto -mtune=cortex-a57 -mtp=soft -fPIE
all: ../data/hbl_main.bin ../data/hbl_npdm.bin
hbl.elf: source/main.c source/trampoline.s
	$(CC) -O2 -std=gnu11 -ffunction-sections $(ARCH) -D__SWITCH__ -DVERSION='"3.0.0"' -I$(LIBNX)/include \
		-specs=$(LIBNX)/switch.specs -Wl,-wrap,exit $^ -L$(LIBNX)/lib -lnx -o $@
../data/hbl_main.bin: hbl.elf
	elf2nso $< $@
../data/hbl_npdm.bin: hbl.json
	npdmtool $< $@
clean:
	rm -f hbl.elf ../data/hbl_main.bin ../data/hbl_npdm.bin
.PHONY: all clean
