# Third-party code

| Folder | What | Version | License |
|---|---|---|---|
| `tinyusb/` | TinyUSB USB stack (`src/` only), github.com/hathach/tinyusb | 0.21.0 (dae3f9a) | MIT, `tinyusb/LICENSE` |
| `at32f402_405/cmsis/at32f402_405.h`, `system_at32f402_405.h`, `drivers/inc/` | ArteryTek AT32F402/405 register headers, github.com/ArteryTek/AT32F402_405_Firmware_Library | periph lib 2.1.7 (b7892df) | BSD 3-Clause, `at32f402_405/LICENSE.md` |
| `at32f402_405/cmsis/core_cm4.h`, `cmsis_*.h`, `mpu_armv7.h` | Arm CMSIS-Core headers (as shipped in Artery's library) | CMSIS 5 | Apache 2.0, `at32f402_405/cmsis/LICENSE-Apache-2.0.txt` |

Only headers are taken from Artery's library: the firmware talks to the registers directly, like the mk3 firmware.
