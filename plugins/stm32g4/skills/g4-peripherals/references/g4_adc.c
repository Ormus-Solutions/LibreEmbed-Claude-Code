/* ADC1 on STM32G4: start-up in the required order, then the real VREF+ from VREFINT.
 * This file never touches VREFBUF: see the warning in SKILL.md.
 */
#include "stm32g4xx_hal.h"
#include <stdbool.h>

static ADC_HandleTypeDef s_adc;

static bool read_once(uint32_t channel, uint32_t sampling, uint32_t *raw)
{
    ADC_ChannelConfTypeDef c = {0};
    bool                   ok;

    c.Channel      = channel;
    c.Rank         = ADC_REGULAR_RANK_1;
    c.SamplingTime = sampling;
    c.SingleDiff   = ADC_SINGLE_ENDED;
    c.OffsetNumber = ADC_OFFSET_NONE;
    if (HAL_ADC_ConfigChannel(&s_adc, &c) != HAL_OK || HAL_ADC_Start(&s_adc) != HAL_OK) {
        return false;
    }
    ok   = HAL_ADC_PollForConversion(&s_adc, 2U) == HAL_OK;
    *raw = HAL_ADC_GetValue(&s_adc);
    (void)HAL_ADC_Stop(&s_adc);
    return ok;
}

/* Erratum 2.7.9: a conversion more than 1 ms after the previous one can be wrong. Throw the first one away. */
bool g4_adc_read(uint32_t channel, uint32_t sampling, uint32_t *raw)
{
    return read_once(channel, sampling, raw) && read_once(channel, sampling, raw);
}

bool g4_adc_init(void)
{
    __HAL_RCC_ADC12_CLK_ENABLE();
    s_adc.Instance                   = ADC1;
    s_adc.Init.ClockPrescaler        = ADC_CLOCK_SYNC_PCLK_DIV4; /* HCLK/4: 42.5 MHz or 40 MHz */
    s_adc.Init.Resolution            = ADC_RESOLUTION_12B;
    s_adc.Init.DataAlign             = ADC_DATAALIGN_RIGHT;
    s_adc.Init.ScanConvMode          = ADC_SCAN_DISABLE;
    s_adc.Init.EOCSelection          = ADC_EOC_SINGLE_CONV;
    s_adc.Init.NbrOfConversion       = 1U;
    s_adc.Init.ExternalTrigConv      = ADC_SOFTWARE_START;
    s_adc.Init.ExternalTrigConvEdge  = ADC_EXTERNALTRIGCONVEDGE_NONE;
    s_adc.Init.Overrun               = ADC_OVR_DATA_OVERWRITTEN;
    if (HAL_ADC_Init(&s_adc) != HAL_OK) { /* Leaves deep power-down, starts the regulator and waits */
        return false;
    }
    /* After Init, before the first Start: the ADC must be disabled */
    return HAL_ADCEx_Calibration_Start(&s_adc, ADC_SINGLE_ENDED) == HAL_OK;
}

/* The real reference voltage in millivolts, 0 on failure. 247.5 cycles are 5.8 us; VREFINT needs 4 us. */
uint32_t g4_adc_vref_mv(void)
{
    uint32_t raw = 0U;

    /* The first two conversions also cover the 12 us start-up of the VREFINT buffer */
    (void)g4_adc_read(ADC_CHANNEL_VREFINT, ADC_SAMPLETIME_247CYCLES_5, &raw);
    if (!g4_adc_read(ADC_CHANNEL_VREFINT, ADC_SAMPLETIME_247CYCLES_5, &raw) || raw == 0U) {
        return 0U;
    }
    return __HAL_ADC_CALC_VREFANALOG_VOLTAGE(raw, ADC_RESOLUTION_12B);
}

uint32_t g4_adc_to_mv(uint32_t raw, uint32_t vref_mv)
{
    return (raw * vref_mv) / 4095U;
}
