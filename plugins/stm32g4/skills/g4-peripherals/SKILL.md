---
name: g4-peripherals
description: Peripheral setup for STM32G473/G474 (also G471, G483, G484) with ST HAL/LL and FreeRTOS, covering the 170 and 160 MHz clock trees, FDCAN bit timing, filters and bus-off restart, DMAMUX, UART DMA with idle line, the SPI receive threshold, ADC start-up and VREFINT, flash erase and write in both DBANK modes, ECC NMI, vector table alignment and IWDG. Use when writing or reviewing drivers, clock code, CAN timing, ADC readings or flash storage for one of these parts.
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

# STM32G4 peripherals

Family facts are in `stm32g4`, protocols in `communication-buses`, task design in `rtos-patterns`. Checked
against RM0440 Rev 9, the data sheets, errata ES0430 Rev 10 and HAL driver 1.2.7.

**Write, build and test without asking.** Ask only when the answer changes the code and the project does not give it, as set out in
the `stm32g4` skill under "When to ask". Never guess a value that can damage hardware or move an actuator.
**The PCB is fixed** until its next version: work within the board as built, as that skill describes.

**Two things that can damage hardware or a chip:**

- **Never enable VREFBUF on a board where VREF+ is tied to a supply.** With `ENVR=1, HIZ=0` it drives VREF+
  against that supply. `ENVR=0, HIZ=0` pulls VREF+ to VSSA. Leave `VREFBUF->CSR` at its reset value. Unless the
  schematic shows VREF+ with only a capacitor, assume it is tied.
- **Never write option bytes, change read protection or mass erase.** `HAL_FLASHEx_Erase()` contains the mass
  erase branch, so calling it for one page still links that code. The example uses `FLASH_PageErase()`.

## Which file to read

Copy from these; they compile with `-std=c11 -Wall -Wextra -Werror`.

| Task | File |
|---|---|
| Clock tree, FDCAN clock | `references/g4_clock.c` |
| CAN driver | `references/g4_fdcan.c`, `.h` |
| UART receive | `references/g4_uart_rx.c` |
| ADC and VREF+ | `references/g4_adc.c` |
| Flash data area, `NMI_Handler` | `references/g4_flash.c`, `.h` |

## Clock

Pass `HSE_VALUE` on the command line. The HAL template assumes 8 MHz and `system_stm32g4xx.c` assumes 24 MHz.

| SYSCLK | M for 8 / 16 / 24 MHz | N | VCO | R | PLLQ | Choose it when |
|---|---|---|---|---|---|---|
| 170 MHz | 2 / 4 / 6 | 85 | 340 MHz | 2 | /4 = 85 MHz | Speed matters most |
| **160 MHz** | 2 / 4 / 6 | 80 | 320 MHz | 2 | /4 = **80 MHz** | CAN is used |

Both need **range 1 boost** and **4 wait states**. Neither gives 48 MHz for USB: use HSI48 (`g4-build-flash`).

Order: boost, HSE and PLL on, switch with **AHB /2** (required above 80 MHz), wait at least 1 us, then AHB /1.
`HAL_RCC_ClockConfig()` does the step but not the wait, so call it twice.

If the crystal fails, the core falls back to HSI16 and the clock security NMI repeats until its flag is cleared.

## FDCAN

Bit = 1 + seg1 + seg2 quanta. HAL fields take these real values, not value minus one.

| Kernel clock | Prescaler 1 Mbit/s | Prescaler 500 kbit/s | seg1, seg2, SJW | Sample point |
|---|---|---|---|---|
| **80 MHz** (PLLQ, SYSCLK 160) | 5 | 10 | 13, 2, 2 | 87.5 % |
| 85 MHz (PLLQ, SYSCLK 170) | 5 | 10 | 14, 2, 2 | 88.2 % |
| 170 MHz (PCLK1) | 10 | 20 | 14, 2, 2 | 88.2 % |
| 16 MHz (HSE) | 1 | 2 | 13, 2, 2 | 87.5 % |

All rates are exact. 87.5 % is not reachable from 85 or 170 MHz.

- The reset clock source is HSE, not PCLK1. Set it explicitly.
- **All FDCANs share one clock source, one divider and one bus clock enable.** The HAL writes the divider only when
  it initialises FDCAN1. Do not disable or reset the FDCAN clock when closing one instance.
- **Reject by default.** After reset, frames that match no filter are accepted. Call
  `HAL_FDCAN_ConfigGlobalFilter()` with reject, before `HAL_FDCAN_Start()`; afterwards it returns an error.
- Three full-length 11-bit frames last about 0.4 ms at 1 Mbit/s, and empty ones 0.14 ms. That is how long the
  interrupt can be held off.
- **Pass a 64-byte buffer to `HAL_FDCAN_GetRxMessage()`** even for classic CAN. A classic frame can carry DLC 9 to 15,
  and the HAL then copies 12 to 64 bytes.
- `HAL_FDCAN_AddMessageToTxFifoQ()` takes no lock. Serialise the callers. When the FIFO is full it sets `ErrorCode`,
  and `HAL_FDCAN_ErrorCallback()` then runs on every interrupt until that is cleared. Check the free level first.
- Use interrupt line 0 only: `HAL_FDCAN_IRQHandler()` handles every flag, whichever line called it.
- **Bus-off:** the hardware sets `CCCR.INIT`. After software clears it, the node waits for 129 x 11 recessive bits
  (1.4 ms at 1 Mbit/s). `HAL_FDCAN_Stop()` sets `CCE`, which discards waiting transmissions. Clearing only `INIT` keeps
  them, so an old command could go out late.
- Do not mix dedicated TX buffers with the TX FIFO, and leave edge filtering off (errata 2.19.1, 2.19.2).
- **PB8 is both FDCAN1_RX and BOOT0.** With the factory option bytes, a transceiver holding PB8 high at reset starts the
  ROM bootloader. Do not change option bytes to fix it. The other pins, PA11/PA12, are the USB pins.

## DMA and DMAMUX

Enable the DMAMUX clock, choose any channel, and set `Init.Request`. Setup code is in `stm32g4`.

- DMA reaches CCM SRAM only through the alias at `0x20018000`.
- With LL code, do not clear the global flag `CGIFx` while the channel runs; clear the single flags (erratum 2.3.1).

## UART

- In DMA mode **any** parity, framing, noise or overrun error ends the reception. `HAL_UART_ErrorCallback()` is the only sign.
- Before restarting, clear PE, FE, NE and ORE and flush the data register. Bytes received while stopped set
  ORE, which would abort the new reception at once.
- In circular mode, use the DMA counter as the position. The `Size` argument can repeat a full buffer.

Rate errors at 160 and 170 MHz: at most 0.02 % at 115200, 0.25 % at 921600, none at 1 and 2 Mbit/s.

## SPI

`HAL_SPI_Init()` sets the receive threshold. With LL, set it and use 8-bit data access:

```c
#include "stm32g4xx_ll_spi.h"

void spi_8bit_prepare(SPI_TypeDef *spi)
{
    LL_SPI_SetDataWidth(spi, LL_SPI_DATAWIDTH_8BIT);
    LL_SPI_SetRxFIFOThreshold(spi, LL_SPI_RX_FIFO_TH_QUARTER); /* RXNE after 1 byte, not 2 */
}

uint8_t spi_transfer8(SPI_TypeDef *spi, uint8_t out)
{
    while (LL_SPI_IsActiveFlag_TXE(spi) == 0U) { }
    LL_SPI_TransmitData8(spi, out);              /* A 16-bit write would send two frames */
    while (LL_SPI_IsActiveFlag_RXNE(spi) == 0U) { }
    return LL_SPI_ReceiveData8(spi);
}
```

Add a timeout to both loops. In slave mode, do not use `BSY` to detect the end (erratum 2.18.2).

## ADC

1. Leave deep power-down, start the regulator, wait 20 us. `HAL_ADC_Init()` does this.
2. Calibrate while disabled, separately for single-ended and differential. Deep power-down loses the result.
3. Enable. `HAL_ADC_Start()` does this and waits for `ADRDY`.

- Clock limit: 60 MHz with one ADC running, 52 MHz with several (VDDA of 2.7 V or more). HCLK/4 fits: 42.5 or 40 MHz.
- A high-impedance source needs a long sampling time or a capacitor at the pin.
- **Correct for the real VREF+** with VREFINT: factory value at `0x1FFF75AA`, taken at 3.0 V. It needs at least 4 us of
  sampling: 247.5 cycles at these clocks. It is on ADC1, 3, 4 and 5, not ADC2.
- Errata: discard the first result after a pause of more than 1 ms (2.7.9). After a software stop, the next
  conversion can return 0 (2.7.10); `HAL_ADC_Stop()` also disables the ADC, which avoids it.

## Flash

| | `DBANK=1` (factory) | `DBANK=0` |
|---|---|---|
| Page | 2 KB | 4 KB |
| 512 KB part | Bank 2 at `0x08040000`, no gap | Contiguous |
| **256 KB part** | `0x08000000`-`0x0801FFFF` and `0x08040000`-`0x0805FFFF`, **with a gap** | Contiguous to `0x0803FFFF` |

- **A 256 KB part has only 128 KB in one piece as delivered.** The HAL is misleading here: `FLASH_BANK_SIZE`
  is 128 KB, so `FLASH_BASE + FLASH_BANK_SIZE` points into the gap. With `USE_FULL_ASSERT`, the address check rejects bank 2.
- Read `FLASH->OPTR & FLASH_OPTR_DBANK` at run time. `FLASH_PAGE_SIZE` is always 2 KB.
- Write 64 bits, aligned, once per erase. Clear old error flags first. Do not use fast programming: it needs a mass erase.
- **Reading a bank that is being erased stalls the CPU**, interrupts included: about 22 ms per page, 82 us per write. With
  `DBANK=1`, code running in one bank can change the other without a stall. Otherwise do it only with actuators safe.
- An uncorrectable ECC error raises NMI on read. A reset during a write or erase can cause one. Read data areas through
  a guarded function, and erase a page whose write was interrupted (erratum 2.2.3). SRAM parity and a failed crystal
  also raise NMI.

The vector table is 472 bytes, so align it to **512 bytes**. ST's `SystemInit()` leaves `VTOR` alone unless
`USER_VECT_TAB_ADDRESS` is defined.

## IWDG

The LSI runs from 29.5 to 34 kHz over the full range, so a nominal 1 s is 0.94 to 1.09 s. Feed with that margin.

```c
#include "stm32g4xx_hal.h"

static IWDG_HandleTypeDef s_iwdg;

/* Call before the scheduler starts and before the first FreeRTOS call: the HAL waits on its own tick */
HAL_StatusTypeDef watchdog_start(void)
{
    __HAL_DBGMCU_FREEZE_IWDG();              /* Stops while a debugger halts the core */
    s_iwdg.Instance       = IWDG;
    s_iwdg.Init.Prescaler = IWDG_PRESCALER_32;
    s_iwdg.Init.Reload    = 999U;            /* 1000 x 32 / LSI */
    s_iwdg.Init.Window    = IWDG_WINDOW_DISABLE;
    return HAL_IWDG_Init(&s_iwdg);           /* Cannot be stopped again */
}
```

## Sources

| Facts | Source |
|---|---|
| Boost, wait states, AHB step, clock security | RM0440 6.1.5, 3.3.3 Table 9, 7.2.7, 7.2.9 |
| PLL, LSI, flash times, ADC clock, VREFINT | DS12288 Rev 6 Tables 46, 45, 47, 66, 20 |
| FDCAN clock, filters, init, bus-off | RM0440 7.4 `RCC_CCIPR`, 44.3, 44.4.13, 44.4.37 |
| ADC order, VREFINT, VREFBUF | RM0440 21.4, 23 Table 197 |
| Flash layout, ECC, NMI | RM0440 3.3 Tables 7 and 8, 3.7.7, Table 100 |
| CCM alias and DMA, boot pin | RM0440 2.4, 2.6.1, 3.4.1 |
| CAN pins | DS12288 and DS12712 alternate function tables |
| HAL behaviour | `HAL_RCC_ClockConfig`, `HAL_FDCAN_*`, `DLCtoBytes`, `UART_Start_Receive_DMA`, `HAL_FLASHEx_Erase` in driver 1.2.7 |
| Errata | ES0430 Rev 10 |

**Not verified. Mention it when the work depends on it, but do not stop to ask:** 87.5 % as the sample point your network requires (the CiA documents were not read);
the real CAN bus load and interrupt latency on your board; the sampling time for each analog source. RM0440 states the
bus-off wait as 129 sequences in 44.4.13 and 128 in 44.3.5. Nothing here was run on hardware.
