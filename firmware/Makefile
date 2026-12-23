# MPK mini IV DoggedUp firmware build (AT32F402/405, Cortex-M4F, 216 MHz)
TARGET  = doggedup
BUILD   = build
CROSS   = arm-none-eabi-
CC      = $(CROSS)gcc
OBJCOPY = $(CROSS)objcopy
SIZE    = $(CROSS)size
TUSB    = lib/tinyusb/src
AT32    = lib/at32f402_405
VERSION ?= 00.18

# The define names the part for Artery's header. AT32F405RCT7_7 (LQFP64 7x7, 256 KiB) is the superset of the F402
# registers; nothing here uses the F405-only high-speed USB, so the same build runs on either chip.
MCU  = -mcpu=cortex-m4 -mthumb -mfpu=fpv4-sp-d16 -mfloat-abi=hard
SRCS = $(wildcard src/*.c) $(wildcard core/*.c) \
       $(TUSB)/tusb.c $(TUSB)/common/tusb_fifo.c $(TUSB)/device/usbd.c \
       $(TUSB)/class/midi/midi_device.c $(TUSB)/portable/synopsys/dwc2/dcd_dwc2.c $(TUSB)/portable/synopsys/dwc2/dwc2_common.c
INC  = -Isrc -Icore -I$(TUSB) -I$(AT32)/cmsis -I$(AT32)/drivers/inc
CFLAGS = $(MCU) -Os -g -std=gnu11 -Wall -Wextra -Wno-unused-parameter -ffunction-sections -fdata-sections -fno-math-errno \
         -DAT32F405RCT7_7 -DUSE_STDPERIPH_DRIVER -DCFG_TUSB_MCU=OPT_MCU_AT32F402_405 -DLOOP_MAX_EVENTS=2500 -DFW_VERSION=\"$(VERSION)\" -MMD -MP $(INC)
LDFLAGS = $(MCU) -T ld/app.ld -Wl,--gc-sections -Wl,-Map=$(BUILD)/$(TARGET).map \
          --specs=nano.specs --specs=nosys.specs -nostartfiles
OBJS = $(patsubst %.c,$(BUILD)/%.o,$(SRCS))

all: $(BUILD)/$(TARGET)_full.bin
$(BUILD)/%.o: %.c
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -c $< -o $@
$(BUILD)/$(TARGET).elf: $(OBJS) ld/app.ld
	$(CC) $(LDFLAGS) $(OBJS) -o $@
	$(SIZE) $@
$(BUILD)/$(TARGET).bin: $(BUILD)/$(TARGET).elf
	$(OBJCOPY) -O binary $< $@
# full 256 KiB image for Akai's updater: needs stock/ (python3 tools/get_stock_firmware.py)
$(BUILD)/$(TARGET)_full.bin: $(BUILD)/$(TARGET).bin ../tools/mkimage.py
	cd .. && python3 tools/mkimage.py firmware/$< firmware/$@ --version $(VERSION)

-include $(OBJS:.o=.d)

# host unit tests: the hardware-free music core (same tests as the mk3 firmware), then the storage on a simulated flash
# with power cuts (record store, then projects and patterns)
test:
	@mkdir -p $(BUILD)
	cc -std=c11 -Wall -Wextra -Icore test/test_core.c core/*.c -o $(BUILD)/test_core && $(BUILD)/test_core
	cc -std=c11 -Wall -Wextra -Icore -DLOOP_MAX_EVENTS=2500 test/test_gen_opts.c core/*.c -o $(BUILD)/test_gen_opts && $(BUILD)/test_gen_opts
	cc -std=c11 -O2 -Wall -Wextra -Isrc -DSTORE_PROJECTS=9 test/test_store.c src/store.c -o $(BUILD)/test_store && $(BUILD)/test_store 20000 && $(BUILD)/test_store 4000 4
	cc -std=c11 -O2 -Wall -Wextra -Isrc -Icore -Itest -DLOOP_MAX_EVENTS=2500 test/test_project.c src/project.c src/store.c src/settings.c core/*.c \
	   -o $(BUILD)/test_project && $(BUILD)/test_project
# the keyboard's storage + project backup on the computer (tools/test_projects.py talks to it)
sim: $(BUILD)/sim_device
$(BUILD)/sim_device: test/sim_device.c test/simflash.h src/backup.c src/backup.h src/project.c src/project.h src/store.c src/store.h src/settings.c src/settings.h $(wildcard core/*.c)
	@mkdir -p $(BUILD)
	cc -std=c11 -O2 -Wall -Wextra -Isrc -Icore -Itest -DLOOP_MAX_EVENTS=2500 test/sim_device.c src/backup.c src/project.c src/store.c src/settings.c core/*.c -o $@
# the keyboard's screen drawn on the computer (src/ui.c as it is): build/shots/*.png and sheet.png
shots:
	@mkdir -p $(BUILD)/shots
	cc -std=c11 -O1 -Wall -Wextra -Isrc -Icore -DLOOP_MAX_EVENTS=2500 -Dfx_sounding=shot_sounding -c src/ui.c -o $(BUILD)/ui_shots.o
	cc -std=c11 -O1 -Wall -Wextra -Isrc -Icore -DLOOP_MAX_EVENTS=2500 design/shots.c $(BUILD)/ui_shots.o src/fonts.c \
	   src/settings.c core/*.c -o $(BUILD)/ui_shots && rm -rf $(BUILD)/shots/* && mkdir -p $(BUILD)/shots/frames \
	   && $(BUILD)/ui_shots $(BUILD)/shots && python3 design/sheet.py $(BUILD)/shots
# the screen fonts from Barlow (SIL OFL) installed on this computer: only when the sizes or characters change
fonts:
	python3 design/mkfont.py src/fonts.c src/fonts.h
clean:
	rm -rf $(BUILD)
.PHONY: all test sim shots fonts clean
