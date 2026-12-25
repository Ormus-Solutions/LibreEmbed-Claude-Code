---
name: g4-can-stacks
description: Running CANopenNode v4 and DroneCAN v0 (libcanard) on STM32G4 FDCAN with FreeRTOS, covering the port layer, what each stack expects from the driver, hardware filters, the 3-deep FIFOs, task structure and priorities, bus-off, two buses with separate stacks, which bus may command actuators, command timeouts, and design notes for a CAN bootloader. Use when adding, porting, reviewing or debugging CANopen or DroneCAN on a G473 or G474, or when a CAN message controls an actuator.
allowed-tools: >-
  Edit Write
  Bash(cmake --preset *)
  Bash(cmake --build --preset *)
  Bash(ctest --preset *)
  Bash(arm-none-eabi-size *)
  Bash(arm-none-eabi-nm *)
  Bash(arm-none-eabi-objdump *)
  Bash(arm-none-eabi-readelf *)
  PowerShell(cmake --preset *)
  PowerShell(cmake --build --preset *)
  PowerShell(ctest --preset *)
  PowerShell(arm-none-eabi-size *)
  PowerShell(arm-none-eabi-nm *)
  PowerShell(arm-none-eabi-objdump *)
  PowerShell(arm-none-eabi-readelf *)
---

# CANopen and DroneCAN on STM32G4

The FDCAN driver and bit timing are in `g4-peripherals`; both ports here use its `g4_fdcan.c`. Protocol
basics are in `communication-buses`, task rules in `rtos-patterns`, bootloader patterns in `bootloader-design`.

**Write, build and test without asking.** Ask only when the answer changes the code and the project does not give it, as set out in
the `stm32g4` skill under "When to ask". Never guess a value that can damage hardware or move an actuator.
**The PCB is fixed** until its next version: work within the board as built, as that skill describes.

| Need | File |
|---|---|
| CANopenNode port | `references/canopen/CO_driver_target.h`, `CO_driver_g4.c` |
| CANopen tasks and communication reset | `references/canopen/co_app.c` |
| DroneCAN node | `references/dronecan/dronecan_g4.c` |
| Which bus may command, command timeout | `references/command_gate.c`, `.h` |

Versions these were compiled against. Pin the same ones, or compile again and read the change log:

| Library | Commit | Licence |
|---|---|---|
| CANopenNode | `9b8beed8` (v4) | Apache-2.0 |
| dronecan/libcanard | `601ed354` (version 0.2) | MIT |

## One driver, one owner task per bus

```text
FDCAN interrupt -> queue of 32 frames -> owner task (high) -> stack callbacks
                                         owner task <- stack TX list, when a TX slot is free
```

- The interrupt only empties the FIFO and wakes the owner. No stack code runs in it, so locks in the stack cannot
  delay it for long.
- **The HAL callbacks (`HAL_FDCAN_RxFifo0Callback` and others) exist once per program.** Two ports that each define them do
  not link together. Share one driver, as here, or use `USE_HAL_FDCAN_REGISTER_CALLBACKS`.
- With 3 RX slots, the interrupt must run within about 0.14 ms at 1 Mbit/s in the worst case (empty frames). Long
  critical sections and flash writes in the bank that runs the code break this.
- Count frames lost in hardware and in the queue separately, and report both.

| Task | Priority | Work |
|---|---|---|
| Owner of the command bus | High | Receive, SYNC, PDO, 1 ms |
| Owner of the other bus | One lower | Receive, broadcasts |
| Actuator control | Above both, if it must meet a hard period | Calls `gate_output()` every cycle |
| CANopen main | Low | SDO, heartbeat, emergency, 5 ms |

Set the FDCAN interrupts to a priority from which FreeRTOS calls are allowed.

## CANopenNode

What the stack expects from the driver (`301/CO_driver.h`), and how the port does it:

| Expectation | On the G4 |
|---|---|
| Lowest matching receive index wins | Hardware filters in the same order, then a software search |
| `CO_CANsend()` never waits; unsent frames stay in `txArray`, lowest index first | The owner task sends them on the transmit complete interrupt |
| `CO_CANrxBufferInit()` may be called while running | Filter elements may be changed after `HAL_FDCAN_Start()` |
| `CO_LOCK_OD` covers the whole PDO run and SDO access | A mutex per bus. CanOpenSTM32 disables interrupts instead, which delays the 3-deep FIFO |
| `CO_CANmodule_process()` sets the error bits | From `ECR`, the bus-off state and the lost-frame counters |

- **Filters:** up to 28 receive objects get one filter each. With more, the port accepts all standard frames and sorts in
  software. Check `useCANrxFilters` after init. Remote frames are rejected, so node guarding does not work; use heartbeat.
- **Communication reset** (`CO_RESET_COMM`): stop the bus task's use of the stack first. `co_app.c` clears `CANnormal`,
  then takes and gives the mutex once.
- With `NMT_CONTROL` at 0 the node waits in pre-operational for a master. PDOs do not run until then.
- **Two CANopen buses** need `CO_MULTIPLE_OD`, a `CO_config_t` per instance, and a port without globals. The port here
  has none. CanOpenSTM32's driver (`64f80da6`) keeps one global module pointer and supports one instance.
- CanOpenSTM32 also restarts a bus-off node at once, by clearing `INIT` in the interrupt. That keeps old frames
  waiting in the FIFO. Prefer the delayed restart in `g4_fdcan.c`.
- The object dictionary files `OD.c` and `OD.h` come from the CANopen editor. Do not edit them by hand.

## DroneCAN

- libcanard is not thread-safe. **Only the owner task may call it.** Other tasks use queues.
- **Keep the FDCAN in FIFO mode.** Frames of one multi-frame transfer have the same CAN ID. In TX queue mode the
  hardware sends equal IDs by buffer number, which can swap them and break the toggle bit.
- libcanard's own `drivers/stm32` is for bxCAN. It does not work on the G4.
- All frames have 29-bit IDs, so there are only **8 filters**: one for services to this node, and up to 7 message types. With
  more types, widen a mask; `should_accept()` still sorts exactly.
- Take data type signatures from code generated by `dronecan_dsdlc`. A wrong one gives CRC errors on multi-frame transfers.
- Use a 64-bit microsecond time, and call `canardCleanupStaleTransfers()` about once a second.
- During bus-off, keep emptying the TX queue. Otherwise it fills the memory pool, and old data goes out later.
- Watch `canardGetPoolAllocatorStatistics()` and size the pool from the measured peak.
- The example has a fixed node ID. Dynamic allocation also needs the allocation messages.

## Two buses

- FDCAN1, 2 and 3 have separate interrupts, message RAM and filters. They **share** the kernel clock, its divider and the
  bus clock enable. Set these once at start-up, and never turn them off for one bus.
- Different bit rates are fine: each instance has its own prescaler.
- Separate queue, owner task, stack instance and counters per bus. A failure on one must not stop the other.
- Do not copy frames from one bus to the other. If data must cross, take single values, check them, and send them again.

## Safety: who may command an actuator

1. **One designated bus may command.** Fix it at build time. A command on another bus is counted and dropped, even when the
   designated bus is silent. No automatic takeover.
2. **Commands expire.** The control task asks for the output every cycle. Without a valid command within the timeout, it gets
   the safe value. The time is taken at reception, not when the command is used.
3. **After a timeout, require neutral first**, so an actuator does not jump back to its old command.
4. **Bus-off, NMT stop and heartbeat loss** call `gate_trip()` at once.
5. Check range and sequence before use. A CAN CRC does not show that the sender is healthy.
6. **The safe state must also hold without software:** during reset, a crash, the ROM bootloader and flashing, pins float. Only
   pull resistors or a hardware enable can do that. Check in the schematic whether this board has them. If not, report the risk: firmware
   cannot remove it, so the actuators must be unpowered while flashing.

```c
#include "command_gate.h"

static gate_t s_gate;

void control_init(void)
{
    /* Values are examples: the timeout comes from how far the actuator may move without a command */
    static const gate_config_t cfg = {
        .command_bus = 1U, .timeout_ms = 100U, .min = -1000, .max = 1000, .safe = 0, .neutral_band = 20};
    gate_init(&s_gate, &cfg);
}

int32_t control_step(uint32_t now_ms)
{
    return gate_output(&s_gate, now_ms); /* Every control cycle, never only on reception */
}
```

This is a pattern, not a certified safety function. See `safety-critical`.

## CAN bootloader: design notes only

The ROM bootloader of the G47x offers USART, I2C, SPI and USB, **not FDCAN**. Updates over CAN need your own.

- **Layout:** 16 KB if it only handles raw frames, 32 KB with a CANopen SDO server. Borders on 4 KB. With 32 KB, the
  application starts at `0x08008000`, which is also valid for its vector table (512 bytes).
- On a 256 KB part as delivered, 128 KB minus the bootloader is free in one piece. Mind the gap before `0x08040000`.
- **Recovery:** the bootloader never erases itself. Erase the "application valid" record first and write it last, after a CRC over
  the image. At start without a valid record, stay in the bootloader and answer on CAN.
- A second image in the other bank allows going back. Do not use the bank swap: it is an option byte.
- A reset during a write can leave an ECC error. Read the application area only through a guarded read.
- Enter through a flag in `.noinit` RAM plus a reset, only with actuators in the safe state. Outputs stay safe throughout.
- Keep the ROM bootloader over USB as the last way in. Check signatures if others can reach the bus.
- **CiA 302-3** (program download) is restricted to members and was not read. From general knowledge, **unverified**: program data
  in object 1F50h, program control in 1F51h, software identification in 1F56h, flash status in 1F57h.

## Sources

| Facts | Source |
|---|---|
| Driver expectations, locks, threads | CANopenNode `301/CO_driver.h`, `README.md`, `example/main_blank.c` |
| Single instance, interrupts off, immediate restart | CanOpenSTM32 `CO_driver_STM32.c`, `CO_driver_target.h` |
| Thread rule, IDs, clean-up, signatures | libcanard `DESIGN.md`, `canard.h`, `canard.c`, `drivers/stm32/README.md` |
| TX queue order, filters, FIFOs, discarded transmissions | RM0440 Rev 9, 44.3 |
| ROM bootloader interfaces | AN2606 Rev 71, section 53 |
| CiA 302-3 title and access | can-cia.org, technical documents: version 4.1.0, members only |

**Not verified. Mention it when the work depends on it, but do not stop to ask:** everything about CiA documents, the DroneCAN specification (only the code was read),
stack sizes, bus load, and the bootloader sizes, which are estimates. Tested on a PC with a simulated FDCAN, not on hardware.
