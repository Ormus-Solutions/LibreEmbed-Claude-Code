/* UART receive on STM32G4: circular DMA with half, full and idle events, into a FreeRTOS stream buffer.
 *
 * The HAL stops reception on any parity, framing, noise or overrun error in DMA mode. This restarts it.
 * If the interrupts are held off for a whole buffer (256 bytes: 2.8 ms at 921600 baud), data is overwritten without a sign.
 * Use a check value in your protocol, and a larger buffer when flash writes can stall the core.
 * Give the UART interrupt and the DMA channel interrupt the same priority. Pins and NVIC are set by the caller.
 */
#include "FreeRTOS.h"
#include "stm32g4xx_hal.h"
#include "stream_buffer.h"
#include <stdbool.h>

#define RX_DMA_SIZE 256U

static uint8_t              s_dma[RX_DMA_SIZE]; /* SRAM1 or SRAM2, not the CCM region at 0x10000000 */
static uint32_t             s_tail;             /* Next byte to take out of s_dma */
static StreamBufferHandle_t s_out;
static UART_HandleTypeDef  *s_uart;
static DMA_HandleTypeDef    s_hdma;
static volatile uint32_t    s_errors, s_dropped;
static volatile bool        s_stopped;

static bool rx_start(void)
{
    /* Bytes that arrive while reception is stopped set ORE. Left set, it aborts the new reception at once. */
    __HAL_UART_CLEAR_FLAG(s_uart, UART_CLEAR_PEF | UART_CLEAR_FEF | UART_CLEAR_NEF | UART_CLEAR_OREF);
    __HAL_UART_SEND_REQ(s_uart, UART_RXDATA_FLUSH_REQUEST);
    s_tail    = 0U;
    s_stopped = HAL_UARTEx_ReceiveToIdle_DMA(s_uart, s_dma, RX_DMA_SIZE) != HAL_OK;
    return !s_stopped;
}

/* Example for USART1. The DMAMUX request is the only part that ties the channel to the UART. */
bool g4_uart_rx_init(UART_HandleTypeDef *huart, StreamBufferHandle_t out)
{
    s_uart = huart;
    s_out  = out;

    __HAL_RCC_DMAMUX1_CLK_ENABLE();
    __HAL_RCC_DMA1_CLK_ENABLE();
    s_hdma.Instance                 = DMA1_Channel2;
    s_hdma.Init.Request             = DMA_REQUEST_USART1_RX;
    s_hdma.Init.Direction           = DMA_PERIPH_TO_MEMORY;
    s_hdma.Init.PeriphInc           = DMA_PINC_DISABLE;
    s_hdma.Init.MemInc              = DMA_MINC_ENABLE;
    s_hdma.Init.PeriphDataAlignment = DMA_PDATAALIGN_BYTE;
    s_hdma.Init.MemDataAlignment    = DMA_MDATAALIGN_BYTE;
    s_hdma.Init.Mode                = DMA_CIRCULAR;
    s_hdma.Init.Priority            = DMA_PRIORITY_HIGH;
    if (HAL_DMA_Init(&s_hdma) != HAL_OK) {
        return false;
    }
    __HAL_LINKDMA(huart, hdmarx, s_hdma);
    return rx_start();
}

void DMA1_Channel2_IRQHandler(void) { HAL_DMA_IRQHandler(&s_hdma); }
void USART1_IRQHandler(void) { HAL_UART_IRQHandler(s_uart); }

/* The position is read from the DMA counter, not from `size`: with both interrupts pending, `size` can repeat */
void HAL_UARTEx_RxEventCallback(UART_HandleTypeDef *huart, uint16_t size)
{
    BaseType_t woken = pdFALSE;
    uint32_t   head;

    (void)size;
    if (huart != s_uart) {
        return;
    }
    head = (RX_DMA_SIZE - __HAL_DMA_GET_COUNTER(&s_hdma)) % RX_DMA_SIZE;
    while (s_tail != head) {
        uint32_t end = (head > s_tail) ? head : RX_DMA_SIZE;
        uint32_t n   = end - s_tail;
        s_dropped += n - xStreamBufferSendFromISR(s_out, &s_dma[s_tail], n, &woken);
        s_tail = end % RX_DMA_SIZE;
    }
    portYIELD_FROM_ISR(woken);
}

void HAL_UART_ErrorCallback(UART_HandleTypeDef *huart)
{
    if (huart != s_uart) {
        return;
    }
    s_errors++;
    if (huart->RxState == HAL_UART_STATE_READY) { /* The HAL has already ended the reception */
        (void)rx_start();
    }
}

/* Call from a slow task: covers a restart that failed inside the interrupt */
void g4_uart_rx_service(void)
{
    if (s_stopped) {
        (void)rx_start();
    }
}
