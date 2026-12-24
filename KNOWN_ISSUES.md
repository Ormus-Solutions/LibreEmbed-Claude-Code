# Known issues in this fork

This fork is used for STM32G4 and FreeRTOS firmware. The plugins below are kept unchanged from
upstream but are **not installed**, because of the problems listed. Fix a plugin before installing it.
The list covers what was found while comparing the examples with ST's headers. It is not a full review.

| Plugin | Where | Problem |
|---|---|---|
| `arm-cortex-m` | `skills/cortex-m-patterns/SKILL.md`, Pattern 2 | Says a DMA-completion interrupt that signals a semaphore can use any priority. It calls a `FromISR` function, so its priority number must be at or above `configLIBRARY_MAX_SYSCALL_INTERRUPT_PRIORITY`. Otherwise it can corrupt the kernel |
| `arm-cortex-m` | `commands/cortex-m.md`, linker example | The SRAM2 region overlaps SRAM |
| `bare-metal` | `commands/bare-metal.md`, Makefile example | Includes a target that mass-erases the chip |
| `bare-metal` | Examples throughout | STM32F4 registers (`SR`, `DR`, `AHB1ENR`), which the G4 does not have |
| `bootloader-design` | `commands/bootloader.md`, write protection | Writes option bytes directly |
| `bootloader-design` | `agents/bootloader-engineer.md`, rollback section | Burns one-time-programmable memory. This cannot be undone |
| `bootloader-design` | `agents/bootloader-engineer.md`, jump function | The stack check rejects `0x20020000`, the normal stack top on a part with 128 KB of RAM |
| `bootloader-design` | `agents/bootloader-engineer.md`, image header | The struct is 144 bytes, not the 128 its comment says |
| `bootloader-design` | `agents/bootloader-engineer.md`, signature check | Passes a raw 64-byte signature to a function that expects DER encoding |
| `bootloader-design` | `skills/bootloader-patterns/SKILL.md`, linker note | Puts the vector table at offset `0x80`. The STM32G4 table needs 512-byte alignment |
| `bootloader-design` | `skills/bootloader-patterns/SKILL.md`, application linker script | Starts the application at `0x08008080`. On the STM32G4 its vector table must be on 512 bytes, for example `0x08008000` or `0x08008200` |
| `firmware-update` | Flash examples | Assume STM32F4 flash sectors. The G4 erases by page and programs 64 bits at a time |
| `power-management` | Agent, command and skill | Calls `HAL_PWREx_EnterSTOP2Mode`. The G4 has no Stop 2 mode |
| `sensor-integration` | `skills/sensor-patterns/SKILL.md`, Pattern 5 | The pressure correction is too large by a factor of 1,000 at full scale |

`embedded-linux`, `fpga-integration`, `iot-protocols` and `safety-critical` are not installed because
these boards do not need them. They have not been checked in detail.
