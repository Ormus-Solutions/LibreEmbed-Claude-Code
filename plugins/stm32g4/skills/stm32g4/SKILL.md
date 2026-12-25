---
name: stm32g4
description: Facts that hold only for the STM32G4 family, with their ST sources, covering memory maps, flash pages, vector table alignment, DMAMUX, FDCAN limits, SPI and USART register differences. Use when writing, porting, or reviewing firmware for any STM32G4 part (G431, G441, G471, G473, G474, G483, G484, G491, G4A1), or when STM32F4 example code is being adapted to a G4.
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

# STM32G4

Use this with the general skills (`communication-buses`, `linker-scripts`, `rtos-patterns`). They stay
family-neutral. Where they disagree with this file on a G4, this file wins.

More detail for G473 and G474, with code that compiles:

| Skill | For |
|---|---|
| `g4-peripherals` | Clock, FDCAN, UART DMA, SPI, ADC, flash writes, ECC NMI, IWDG |
| `g4-can-stacks` | CANopenNode and DroneCAN, two buses, command timeouts, CAN bootloader notes |
| `g4-build-flash` | CMake template, host tests, size check, USB flashing, USB logs |

**Do not apply this file to another STM32 family.** For other parts, look the same facts up in their own
device header and reference manual.

## The PCB is fixed

These skills cover firmware only. **Take the board as built.** It does not change until its next version.

- Read the schematic, netlist or pin list to learn the pins, parts, pull resistors and power. Never edit the PCB project.
- Solve a problem within the board: another pin function that is already wired, timing, a lower bit rate, filtering, a software limit.
  Do not offer a new part, a wire or a layout change as the fix.
- If firmware cannot solve it, say so plainly: what does not work, the best workaround and the risk that stays. Put the hardware change
  in one line under "For the next PCB version" in the summary, and go on with the workaround.
- If that risk can damage hardware or move an actuator, disable that function in firmware and tell the person.

## When to ask

**Write, build, test and fix without asking.** Do not ask for a go-ahead, for approval of a plan, or whether to continue.

Ask only when the answer changes the code **and** the project does not already give it. Look first in the source, `.ioc`,
CMake files, schematic and notes. Typical cases: the exact part, crystal frequency, pins, bit rate, node ID, which bus may
command an actuator, the safe output state, a timeout, or CubeMX against hand-written init.

- Put all open questions in one message, each with a recommended answer. Meanwhile, do the work that does not depend on them.
- For a choice that is easy to change later, take the default, name it in a comment or the summary, and go on.
- Never guess a value that can damage hardware or move an actuator. Ask for it.

This does not cover writing to a real board: a person does that.

## Memory map

| Parts | SRAM1 at `0x20000000` | SRAM2 | CCM SRAM at `0x10000000` | CCM alias | Total RAM |
|---|---|---|---|---|---|
| G471, G473, G474, G483, G484 | 80 KB | 16 KB at `0x20014000` | 32 KB | `0x20018000` | 128 KB |
| G491, G4A1 | 80 KB | 16 KB at `0x20014000` | 16 KB | `0x20018000` | 112 KB |
| G431, G441 | 16 KB | 6 KB at `0x20004000` | 10 KB | `0x20005800` | 32 KB |

Flash starts at `0x08000000`. The size letter in the part number gives its size: 6 = 32 KB, 8 = 64 KB,
B = 128 KB, C = 256 KB, E = 512 KB.

- **Choose one view of the CCM SRAM.** The alias places it directly after SRAM2, so ST's G474 script uses a
  single 128 KB `RAM` region that already includes it. If you add a `CCMRAM` region at `0x10000000`,
  shorten `RAM` by the CCM size. Otherwise two variables can share memory with no linker error.
- **DMA cannot use the `0x10000000` address.** Keep DMA buffers in SRAM1 or SRAM2.
- CCM SRAM can hold code, unlike on the STM32F4.

## Flash and vector table

- Programming is 64 bits at a time, and erasing is by page. There are no F4-style sectors.
- Pages are 2 KB. On parts with the `DBANK` option (G471, G473, G474, G483, G484), single-bank mode makes
  them 4 KB. Start each separately erased area on a 4 KB boundary so it is valid in both modes.
- On a G47x or G48x in dual-bank mode, bank 2 starts at `0x08040000` for every flash size. A 256 KB part has a gap
  between its two 128 KB banks.
- Flash carries ECC per 64 bits. A write cut short by a reset or power loss can leave a double word that raises
  an **NMI** when it is read (`FLASH->ECCR`, `ECCD` or `ECCD2`). Code that reads a log or settings area must expect
  this: set a flag around the read, and in `NMI_Handler` clear the bits by writing 1 and mark that entry as bad.
  Do not ignore an NMI that has another cause.
- The vector table has 118 entries (16 system, 102 device), 472 bytes. `VTOR` needs the next power of two,
  so align the table to **512 bytes**.

An application behind a 32 KB bootloader, on a 512 KB G474:

```ld
MEMORY
{
    /* The bootloader's own script uses ORIGIN = 0x08000000, LENGTH = 32K */
    FLASH (rx)  : ORIGIN = 0x08008000, LENGTH = 512K - 32K
    RAM   (rwx) : ORIGIN = 0x20000000, LENGTH = 128K
}
```

Set `SCB->VTOR = 0x08008000` before enabling interrupts. An image header placed in front of the vectors
must be padded to 512 bytes, or stored elsewhere.

## DMA and DMAMUX

The G4 has DMA channels, not streams. Any channel can serve any request, which the DMAMUX selects.

```c
static DMA_HandleTypeDef s_hdma_spi1_tx;

HAL_StatusTypeDef spi1_tx_dma_init(SPI_HandleTypeDef *hspi)
{
    __HAL_RCC_DMAMUX1_CLK_ENABLE();      /* Easy to miss: without it no request arrives */
    __HAL_RCC_DMA1_CLK_ENABLE();

    s_hdma_spi1_tx.Instance                 = DMA1_Channel1;       /* Any free channel */
    s_hdma_spi1_tx.Init.Request             = DMA_REQUEST_SPI1_TX;
    s_hdma_spi1_tx.Init.Direction           = DMA_MEMORY_TO_PERIPH;
    s_hdma_spi1_tx.Init.PeriphInc           = DMA_PINC_DISABLE;
    s_hdma_spi1_tx.Init.MemInc              = DMA_MINC_ENABLE;
    s_hdma_spi1_tx.Init.PeriphDataAlignment = DMA_PDATAALIGN_BYTE;
    s_hdma_spi1_tx.Init.MemDataAlignment    = DMA_MDATAALIGN_BYTE;
    s_hdma_spi1_tx.Init.Mode                = DMA_NORMAL;
    s_hdma_spi1_tx.Init.Priority            = DMA_PRIORITY_HIGH;
    if (HAL_DMA_Init(&s_hdma_spi1_tx) != HAL_OK) { return HAL_ERROR; }
    __HAL_LINKDMA(hspi, hdmatx, s_hdma_spi1_tx);

    HAL_NVIC_SetPriority(DMA1_Channel1_IRQn, 5, 0);
    HAL_NVIC_EnableIRQ(DMA1_Channel1_IRQn);
    return HAL_OK;
}

void DMA1_Channel1_IRQHandler(void) { HAL_DMA_IRQHandler(&s_hdma_spi1_tx); }
```

For receive, use another channel with `DMA_REQUEST_SPI1_RX` and `DMA_PERIPH_TO_MEMORY`.

## FDCAN

- The driver is `HAL_FDCAN_*`. The bxCAN `HAL_CAN_*` driver does not exist on the G4.
- Each FDCAN has **28 standard and 8 extended filters**, and two RX FIFOs **3 messages deep**. The TX FIFO
  also holds 3. The layout is fixed, so H7 examples that size the message RAM do not apply.
- With FIFOs this shallow, drain them from the interrupt into a queue. Polling from a slow task loses frames.
- **Bus-off does not end by itself.** The hardware sets `CCCR.INIT`; the node stays silent until software clears
  it. From a task, call `HAL_FDCAN_Stop()` and `HAL_FDCAN_Start()`, with a growing delay between attempts.
- **Clock FDCAN from the crystal.** The internal HSI16 is not accurate enough for 1 Mbit/s over temperature. If the
  crystal fails, stay off the bus instead of transmitting from the HSI16.
- Number of FDCANs: G431 and G441 have 1; G471, G491 and G4A1 have 2; G473, G474, G483 and G484 have 3.
- The boot loader in ROM on G47x and G48x parts cannot load firmware over FDCAN. That needs your own bootloader.

## SPI

The SPI has a receive FIFO. For 8-bit frames with LL or register code, set the threshold once before
enabling the SPI, or `RXNE` waits for 16 bits and a one-byte transfer hangs:

```c
LL_SPI_SetRxFIFOThreshold(SPI1, LL_SPI_RX_FIFO_TH_QUARTER);
```

The HAL does this itself.

## USART

- `ISR` and `RDR`/`TDR` replace the F4's `SR` and `DR`.
- Clear an overrun by writing `USART_ICR_ORECF` to `ICR`. Reading the data register does not clear it, so an
  interrupt handler written for the F4 re-enters forever.

## Common mistakes when porting from an STM32F4

| F4 code | On the G4 |
|---|---|
| `RCC->AHB1ENR` GPIO clock bits | GPIO clocks are in `RCC->AHB2ENR`. Bit 0 of `AHB1ENR` is DMA1 |
| `DMA2_Stream3`, `Init.Channel` | `DMA1_Channel1`, `Init.Request`, and the DMAMUX clock |
| `HAL_CAN_*` | `HAL_FDCAN_*`, set up again from the start |
| Flash sectors | 2 KB pages, or 4 KB in single-bank mode |
| 64 KB of data-only CCM | Up to 32 KB of CCM, also visible through the SRAM alias |

## Sources

| Facts | Source |
|---|---|
| RAM and FDCAN counts, vectors, `DBANK`, register names | ST `cmsis-device-g4`, `stm32g4*xx.h` |
| Flash page sizes | `stm32g4xx_hal_flash.h` |
| FDCAN filters, FIFOs, stop and start | `SRAMCAN_*_NBR`, `HAL_FDCAN_Stop()`, `HAL_FDCAN_Start()` in `stm32g4xx_hal_fdcan.c` |
| ECC flag names | `FLASH_ECCR_*` in `stm32g4*xx.h` |
| SPI threshold, DMA requests | `stm32g4xx_ll_spi.h`, `stm32g4xx_hal_dma.h` |
| CCM alias follows SRAM2 | ST AN4296 |

| Bank 2 at `0x08040000`, ECC and NMI, `DBANK` as delivered | RM0440 Rev 9, 3.3 |
| DMA reaches CCM only through the alias | RM0440 2.4 |
| Bus-off needs software to clear `INIT` | RM0440 44.4 |
| HSI16 drift | DS12288 Rev 6 Table 43 |
| ROM bootloader has no FDCAN | AN2606 Rev 71, section 53 |

The RM0440 and data sheet entries were checked for G473 and G474. Look them up again for a smaller G4 part.
