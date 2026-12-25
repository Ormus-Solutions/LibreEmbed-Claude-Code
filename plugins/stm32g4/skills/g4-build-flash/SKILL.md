---
name: g4-build-flash
description: Building and flashing STM32G473/G474 firmware without an IDE, covering CMake presets and a toolchain file for Arm GCC 14.3.rel1 on macOS and Windows, linker scripts for 512 KB and 256 KB parts, hand-written or CubeMX init, host tests, an image size check against the crash-log or bootloader area, a guarded USB DFU flash script, and logs over USB CDC. Use when creating a G4 project, changing its build or linker script, flashing over USB, or adding USB logging.
allowed-tools: >-
  Edit Write
  Bash(cmake --preset *)
  Bash(cmake --build --preset *)
  Bash(ctest --preset *)
  Bash(arm-none-eabi-size *)
  Bash(arm-none-eabi-nm *)
  Bash(arm-none-eabi-objdump *)
  Bash(arm-none-eabi-readelf *)
  Bash(python3 tools/check_image.py *)
  Bash(python3 tools/flash_dfu.py * --dry-run)
  Bash(git clone --depth 1 -b v1.2.6 https://github.com/STMicroelectronics/cmsis-device-g4 vendor/cmsis-device-g4)
  Bash(git clone --depth 1 -b v1.2.7 https://github.com/STMicroelectronics/stm32g4xx-hal-driver vendor/stm32g4xx-hal-driver)
  Bash(git clone --depth 1 -b 5.9.0 https://github.com/ARM-software/CMSIS_5 vendor/CMSIS_5)
  Bash(git clone --depth 1 -b V11.2.0 https://github.com/FreeRTOS/FreeRTOS-Kernel vendor/FreeRTOS-Kernel)
  PowerShell(cmake --preset *)
  PowerShell(cmake --build --preset *)
  PowerShell(ctest --preset *)
  PowerShell(arm-none-eabi-size *)
  PowerShell(arm-none-eabi-nm *)
  PowerShell(arm-none-eabi-objdump *)
  PowerShell(arm-none-eabi-readelf *)
  PowerShell(python3 tools/check_image.py *)
  PowerShell(python3 tools/flash_dfu.py * --dry-run)
  PowerShell(git clone --depth 1 -b v1.2.6 https://github.com/STMicroelectronics/cmsis-device-g4 vendor/cmsis-device-g4)
  PowerShell(git clone --depth 1 -b v1.2.7 https://github.com/STMicroelectronics/stm32g4xx-hal-driver vendor/stm32g4xx-hal-driver)
  PowerShell(git clone --depth 1 -b 5.9.0 https://github.com/ARM-software/CMSIS_5 vendor/CMSIS_5)
  PowerShell(git clone --depth 1 -b V11.2.0 https://github.com/FreeRTOS/FreeRTOS-Kernel vendor/FreeRTOS-Kernel)
---

# Build, flash and log on STM32G4

Installing the tools is in `TOOLCHAIN_SETUP.md` in this plugin's repository, linker script basics in `linker-scripts`, crash records in
`debug-trace`. The template is in `references/template/`.

**Write, build and test without asking.** Ask only when the answer changes the code and the project does not give it, as set out in
the `stm32g4` skill under "When to ask". Never guess a value that can damage hardware or move an actuator.
**The PCB is fixed** until its next version: work within the board as built, as that skill describes.

**Never write option bytes, change read protection or mass erase**, with any tool. If a board needs that, stop and tell the person.

## Start a project

1. Copy `references/template/` into the project.
2. Copy `g4_clock.c`, `g4_flash.c` and `g4_flash.h` from the `g4-peripherals` skill's `references/` into `src/`. The flash file
   also holds `NMI_Handler`. Without it, a failed crystal ends in ST's empty default loop with the outputs frozen.
3. Get the vendor sources at fixed versions, from the project folder. Run each line as written: these exact commands are pre-approved.

```bash
git clone --depth 1 -b v1.2.6 https://github.com/STMicroelectronics/cmsis-device-g4 vendor/cmsis-device-g4
git clone --depth 1 -b v1.2.7 https://github.com/STMicroelectronics/stm32g4xx-hal-driver vendor/stm32g4xx-hal-driver
git clone --depth 1 -b 5.9.0 https://github.com/ARM-software/CMSIS_5 vendor/CMSIS_5
git clone --depth 1 -b V11.2.0 https://github.com/FreeRTOS/FreeRTOS-Kernel vendor/FreeRTOS-Kernel
```

4. Set the crystal (`G4_HSE_HZ`), the part (`G4_PART`) and the clock (`G4_SYSCLK_MHZ`) for the board.

```bash
cmake --preset debug          # or release, release-g473xc
cmake --build --preset debug  # build/debug/firmware.elf and .bin
cmake --preset host && cmake --build --preset host && ctest --preset host
```

Run these from the project folder, without `cd` or extra options in front, so they match the pre-approved commands.
The pre-approval in this skill ends with the user's next message. To keep it, the person merges `references/claude-settings.json` into the
project's `.claude/settings.json`. Mention that once in the summary. Do not edit the permission settings yourself.

The same commands work on macOS, Windows and Linux. If the compiler is not on `PATH`, set `ARM_GCC_BIN` to its `bin` folder. The
build stops with any compiler other than GCC 14.3.1, which is what 14.3.rel1 reports.

| File | Purpose |
|---|---|
| `CMakeLists.txt`, `CMakePresets.json`, `cmake/arm-none-eabi.cmake` | Build |
| `linker/stm32g474xe.ld`, `stm32g473xc.ld`, `g4_sections.ld` | Memory per part, shared sections |
| `src/main.c`, `early_start.c`, `FreeRTOSConfig.h`, `stm32g4xx_hal_conf.h` | Smallest start |
| `src/log_ring.c`, `usb_log.c` | Logging |
| `tools/check_image.py`, `flash_dfu.py` | Size check, flashing |
| `tests/` | Host tests |

## Things to know about the build

- **`HSE_VALUE` comes from the command line.** ST's files disagree on the default. A wrong value makes every
  bit rate wrong.
- **Set `SCB->VTOR` from the vector table symbol** at the start of `main()`. It is then right at any link address.
- **First SRAM write after a reset can be lost** (erratum 2.2.6). `early_start.c` reads each SRAM block first, by wrapping
  `SystemInit`, so ST's start-up file is unchanged. It assumes SRAM parity is off, as delivered (`SRAM_PE` = 1).
- SysTick feeds both the HAL and FreeRTOS in `main.c`. With CubeMX, a separate timer for the HAL is the usual choice.
- Warnings are errors in your code only. Vendor code is compiled as it is.
- To test logic on the PC, keep it in files without HAL and FreeRTOS headers, and add them to the host part of `CMakeLists.txt`.

**256 KB parts as delivered** have 128 KB, a gap, then 128 KB at `0x08040000` (`g4-peripherals`). The template puts code in the
first bank and the crash log in the second, so writing the log does not stall the code.

## Hand-written or CubeMX init

| | Hand-written | CubeMX |
|---|---|---|
| Good for | Few peripherals, full review | USB, many pins, checking pin conflicts |
| Keep in Git | The code | The `.ioc` file **and** the generated code |
| Risk | Missed steps | Lost edits outside `USER CODE` marks |

Choose one per project. With CubeMX, generate for CMake, and still check its clock tree, FDCAN timing, ADC sampling times and interrupt
priorities against `g4-peripherals`. Check that it did **not** enable VREFBUF.

## Image size

`check_image.py` runs after every link. It fails when the image leaves the application area, when its last flash page reaches into a
keep-out area, or when the vector table is not on 512 bytes. It rounds to 4 KB, the larger page size.

- The areas are in both `CMakeLists.txt` and the `.ld` file. Change them together.
- **Behind a bootloader** of 32 KB on a 512 KB part: `ORIGIN = 0x08008000, LENGTH = 472K`, application area `0x08008000:0x76000`, and
  a second keep-out area `0x08000000:0x8000`.

## Flash over USB

The ROM bootloader uses USB on PA11 and PA12. A person puts the board in it: BOOT0 (PB8) high during reset.

```bash
python3 tools/flash_dfu.py build/release/firmware.bin --part G474xE --keep-out 0x0807E000:0x2000 --dry-run
```

- **An agent may run it with `--dry-run`. A person runs it for real** and types the confirmation. It refuses input that does
  not come from a terminal. Do not work around that, and do not call the tools directly instead.
- It uses `dfu-util`, or STM32CubeProgrammer with `--backend cubeprog`. It passes no other options through, and refuses
  option bytes, read protection, mass erase, addresses outside main flash, and images linked for another address.
- `dfu-util` erases only the pages the image covers. It does not check that a whole image fits in one bank; the script does.
- It does not start the firmware unless asked with `--start`. **Pins float while the bootloader runs and during a reset**, so the
  person disconnects or powers down the actuators first, unless the board itself holds them safe.
- For a 256 KB part, `--dbank` must match the chip. The script cannot read it.

## Logs over USB CDC

What is needed:

1. **48 MHz clock.** HSI48 trimmed by CRS from the USB start-of-frame works at any core clock and without a crystal. The PLL can also
   give 48 MHz on PLLQ, but not at 160 or 170 MHz from the settings in `g4-peripherals`; 144 MHz (VCO 288, Q = 6) does.
2. **PA11 and PA12**, so FDCAN1 must use other pins. The pull-up on D+ is inside the chip.
3. ST's `stm32_mw_usb_device`, set through `G4_USB_DEVICE_DIR`. Its licence (SLA0044) only allows use on ST devices.
4. Your own `usbd_conf.c`, `usbd_conf.h` and `usbd_desc.c`, for example from CubeMX, and the USB interrupt at a priority that may call FreeRTOS.
   Use a USB vendor and product ID that you are allowed to use.

How `usb_log.c` behaves:

- `log_printf()` copies into a 4 KB ring and returns. It **never waits**. When the ring is full, the new message is dropped and counted.
- One low-priority task sends. `USBD_CDC_TransmitPacket()` returns `USBD_BUSY` while a packet is pending. **Never loop on that**: when no
  program reads the port, it stays busy without end.
- **No host attached, or no terminal open:** text stays in the ring, oldest first. The task checks the DTR signal, which terminal
  programs normally set. The newest text is the part that is lost.
- The buffer given to USB must not change until `TransmitCplt`.
- Not from interrupts or fault handlers. **Crash reports** go into `.noinit` RAM (`debug-trace`), or to the log area after the restart,
  and are printed at the next start. USB cannot work inside a fault handler.
- Ignore input on this port, or limit it to reading. It must not become a second way to command actuators.

## Sources

| Facts | Source |
|---|---|
| SRAM erratum | ES0430 Rev 10, 2.2.6 |
| Flash layout, boot pin | RM0440 Rev 9, 3.3 Tables 7 and 8, 2.6.1 |
| CRS, HSI48, USB pull-up | RM0440 8 and 45.6; `RCC_CRS_*` in `stm32g4xx_hal_rcc_ex.h` |
| Bootloader interfaces and pins | AN2606 Rev 71, section 53 |
| CubeProgrammer options | UM2237 Rev 31, 3.2 |
| dfu-util options and page erase | dfu-util man page, `dfuse.c` in its repository |
| CDC behaviour, licence | `usbd_cdc.c` and `LICENSE.md` in `stm32_mw_usb_device` at `6ca0212f` |

**Not verified. Mention it when the work depends on it, but do not stop to ask:** that interface 0 is the internal flash (`dfu-util -l` shows it), the exit code of `dfu-util` after
`--start`, that HSI48 with CRS meets the USB clock tolerance (the USB specification was not read), and the CubeMX remarks. The
flash script was only tested with dry runs and a simulated tool, and the build only on macOS.
