/* 170 MHz or 160 MHz from an 8, 16 or 24 MHz crystal, STM32G47x/G48x.
 *
 * Build with -DHSE_VALUE=<crystal in Hz>U and -DG4_SYSCLK_MHZ=170 or 160.
 * Call after HAL_Init() and before the first FreeRTOS call. PLL limits: DS12288 Table 46.
 */
#include "stm32g4xx_hal.h"
#include <stdbool.h>

#ifndef G4_SYSCLK_MHZ
#define G4_SYSCLK_MHZ 160
#endif

#if (HSE_VALUE != 8000000U) && (HSE_VALUE != 16000000U) && (HSE_VALUE != 24000000U)
#error "Work out M for this crystal: PLL input must be 4 MHz here"
#endif

/* RCC_PLLM_DIVx are encoded as (x - 1) << PLLM_Pos */
#define G4_PLLM (((HSE_VALUE / 4000000U) - 1U) << RCC_PLLCFGR_PLLM_Pos)

#if G4_SYSCLK_MHZ == 170
#define G4_PLLN 85U /* VCO 340 MHz, SYSCLK 170, PLLQ/4 = 85 MHz */
#elif G4_SYSCLK_MHZ == 160
#define G4_PLLN 80U /* VCO 320 MHz, SYSCLK 160, PLLQ/4 = 80 MHz */
#else
#error "G4_SYSCLK_MHZ must be 170 or 160"
#endif

bool g4_clock_init(void)
{
    RCC_OscInitTypeDef osc = {0};
    RCC_ClkInitTypeDef clk = {0};
    RCC_PeriphCLKInitTypeDef per = {0};

    /* Above 150 MHz the core needs range 1 boost, set before the frequency goes up */
    __HAL_RCC_PWR_CLK_ENABLE();
    if (HAL_PWREx_ControlVoltageScaling(PWR_REGULATOR_VOLTAGE_SCALE1_BOOST) != HAL_OK) {
        return false;
    }

    osc.OscillatorType = RCC_OSCILLATORTYPE_HSE;
    osc.HSEState       = RCC_HSE_ON;
    osc.PLL.PLLState   = RCC_PLL_ON;
    osc.PLL.PLLSource  = RCC_PLLSOURCE_HSE;
    osc.PLL.PLLM       = G4_PLLM;
    osc.PLL.PLLN       = G4_PLLN;
    osc.PLL.PLLP       = RCC_PLLP_DIV4;
    osc.PLL.PLLQ       = RCC_PLLQ_DIV4;
    osc.PLL.PLLR       = RCC_PLLR_DIV2;
    if (HAL_RCC_OscConfig(&osc) != HAL_OK) {
        return false; /* No crystal: still on HSI16. Do not start CAN on it. */
    }

    /* Step 1: switch to the PLL with HCLK halved and the final wait states */
    clk.ClockType      = RCC_CLOCKTYPE_SYSCLK | RCC_CLOCKTYPE_HCLK | RCC_CLOCKTYPE_PCLK1 | RCC_CLOCKTYPE_PCLK2;
    clk.SYSCLKSource   = RCC_SYSCLKSOURCE_PLLCLK;
    clk.AHBCLKDivider  = RCC_SYSCLK_DIV2;
    clk.APB1CLKDivider = RCC_HCLK_DIV1;
    clk.APB2CLKDivider = RCC_HCLK_DIV1;
    if (HAL_RCC_ClockConfig(&clk, FLASH_LATENCY_4) != HAL_OK) {
        return false;
    }

    /* Step 2: at least 1 us at the halved clock (RM0440 7.2.7). 200 loops are over 200 cycles at 85 MHz. */
    for (volatile uint32_t i = 0U; i < 200U; i++) {
    }

    /* Step 3: full speed */
    clk.ClockType     = RCC_CLOCKTYPE_HCLK;
    clk.AHBCLKDivider = RCC_SYSCLK_DIV1;
    if (HAL_RCC_ClockConfig(&clk, FLASH_LATENCY_4) != HAL_OK) {
        return false;
    }

    /* FDCAN from PLLQ. This also turns the PLLQ output on. One setting for all FDCANs. */
    per.PeriphClockSelection = RCC_PERIPHCLK_FDCAN;
    per.FdcanClockSelection  = RCC_FDCANCLKSOURCE_PLL;
    if (HAL_RCCEx_PeriphCLKConfig(&per) != HAL_OK) {
        return false;
    }

    HAL_RCC_EnableCSS(); /* A failed crystal raises NMI: see NMI_Handler in g4_flash.c */
    return true;
}
