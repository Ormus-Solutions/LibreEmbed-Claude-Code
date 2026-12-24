/* Log text over USB CDC. log_printf() only copies into a ring, and one low-priority task talks to USB.
 *
 * Needs ST's stm32_mw_usb_device and, for your board, usbd_conf.c/.h and usbd_desc.c. In usbd_conf.c the USB
 * interrupt must have a priority of 5 to 15, and USBD_static_malloc() must hold a USBD_CDC_HandleTypeDef.
 */
#include "usb_log.h"
#include "FreeRTOS.h"
#include "log_ring.h"
#include "stm32g4xx_hal.h"
#include "task.h"
#include "usbd_cdc.h"
#include "usbd_core.h"
#include <stdarg.h>
#include <stdio.h>

#define PACKET 64U
#define DTR    0x01U /* Bit 0 of wValue in SET_CONTROL_LINE_STATE */

extern USBD_DescriptorsTypeDef FS_Desc; /* usbd_desc.c */

USBD_HandleTypeDef hUsbDeviceFS;

static uint8_t       s_mem[4096];
static log_ring_t    s_ring;
static uint8_t       s_packet[PACKET]; /* Must stay unchanged until TransmitCplt */
static size_t        s_packet_len;
static uint8_t       s_rx[PACKET];
static volatile bool s_open;           /* A terminal has the port open */
static volatile bool s_sent;
static TaskHandle_t  s_task;

static void notify_task(void)
{
    BaseType_t woken = pdFALSE;
    if (s_task != NULL) {
        vTaskNotifyGiveFromISR(s_task, &woken);
    }
    portYIELD_FROM_ISR(woken);
}

/* These five run in the USB interrupt */
static int8_t cdc_init(void)
{
    s_open = false;
    (void)USBD_CDC_SetRxBuffer(&hUsbDeviceFS, s_rx);
    return (int8_t)USBD_OK;
}

static int8_t cdc_deinit(void)
{
    s_open = false;
    return (int8_t)USBD_OK;
}

static int8_t cdc_control(uint8_t cmd, uint8_t *buf, uint16_t len)
{
    static uint8_t line[7] = {0x00, 0xC2, 0x01, 0x00, 0, 0, 8}; /* 115200 8N1: only stored for the host */

    if (cmd == CDC_SET_CONTROL_LINE_STATE) {
        s_open = (((const USBD_SetupReqTypedef *)(const void *)buf)->wValue & DTR) != 0U;
        notify_task();
    } else if (len >= sizeof(line) && cmd == CDC_SET_LINE_CODING) {
        (void)memcpy(line, buf, sizeof(line));
    } else if (len >= sizeof(line) && cmd == CDC_GET_LINE_CODING) {
        (void)memcpy(buf, line, sizeof(line));
    } else {
        /* Nothing to do */
    }
    return (int8_t)USBD_OK;
}

static int8_t cdc_receive(uint8_t *buf, uint32_t *len)
{
    (void)buf;
    (void)len; /* Input is ignored. Never let it command an actuator without its own safety design */
    (void)USBD_CDC_ReceivePacket(&hUsbDeviceFS);
    return (int8_t)USBD_OK;
}

static int8_t cdc_sent(uint8_t *buf, uint32_t *len, uint8_t ep)
{
    (void)buf;
    (void)len;
    (void)ep;
    s_sent = true;
    notify_task();
    return (int8_t)USBD_OK;
}

static USBD_CDC_ItfTypeDef s_cdc = {cdc_init, cdc_deinit, cdc_control, cdc_receive, cdc_sent};

/* HSI48 trimmed by the USB start-of-frame: works at any PLL setting and without a crystal */
static bool usb_clock_init(void)
{
    RCC_OscInitTypeDef       osc = {0};
    RCC_PeriphCLKInitTypeDef per = {0};
    RCC_CRSInitTypeDef       crs = {0};

    osc.OscillatorType = RCC_OSCILLATORTYPE_HSI48;
    osc.HSI48State     = RCC_HSI48_ON;
    osc.PLL.PLLState   = RCC_PLL_NONE;
    if (HAL_RCC_OscConfig(&osc) != HAL_OK) {
        return false;
    }
    per.PeriphClockSelection = RCC_PERIPHCLK_USB;
    per.UsbClockSelection    = RCC_USBCLKSOURCE_HSI48;
    if (HAL_RCCEx_PeriphCLKConfig(&per) != HAL_OK) {
        return false;
    }
    __HAL_RCC_CRS_CLK_ENABLE();
    crs.Prescaler             = RCC_CRS_SYNC_DIV1;
    crs.Source                = RCC_CRS_SYNC_SOURCE_USB;
    crs.Polarity              = RCC_CRS_SYNC_POLARITY_RISING;
    crs.ReloadValue           = RCC_CRS_RELOADVALUE_DEFAULT; /* 48 MHz / 1 kHz - 1 */
    crs.ErrorLimitValue       = RCC_CRS_ERRORLIMIT_DEFAULT;
    crs.HSI48CalibrationValue = RCC_CRS_HSI48CALIBRATION_DEFAULT;
    HAL_RCCEx_CRSConfig(&crs);
    return true;
}

static void usb_log_task(void *arg)
{
    (void)arg;
    for (;;) {
        (void)ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(50U));
        if (!s_open || hUsbDeviceFS.dev_state != USBD_STATE_CONFIGURED) {
            s_packet_len = 0U; /* Not confirmed, so still in the ring: sent again when a terminal opens */
            continue;
        }
        if (s_packet_len != 0U) {
            if (!s_sent) {
                continue;      /* The host is not reading. Only this task waits */
            }
            taskENTER_CRITICAL();
            log_ring_drop(&s_ring, s_packet_len);
            taskEXIT_CRITICAL();
            s_packet_len = 0U;
        }
        taskENTER_CRITICAL();
        size_t n = log_ring_peek(&s_ring, s_packet, sizeof(s_packet));
        taskEXIT_CRITICAL();
        if (n != 0U) {
            uint8_t st;
            s_sent = false;
            taskENTER_CRITICAL(); /* The USB interrupt uses the same driver state */
            (void)USBD_CDC_SetTxBuffer(&hUsbDeviceFS, s_packet, n);
            st = USBD_CDC_TransmitPacket(&hUsbDeviceFS); /* USBD_BUSY: the old packet is still pending */
            taskEXIT_CRITICAL();
            s_packet_len = (st == (uint8_t)USBD_OK) ? n : 0U;
        }
    }
}

bool usb_log_start(void)
{
    log_ring_init(&s_ring, s_mem, sizeof(s_mem));
    return usb_clock_init() &&
           USBD_Init(&hUsbDeviceFS, &FS_Desc, 0U) == USBD_OK &&
           USBD_RegisterClass(&hUsbDeviceFS, USBD_CDC_CLASS) == USBD_OK &&
           USBD_CDC_RegisterInterface(&hUsbDeviceFS, &s_cdc) == (uint8_t)USBD_OK &&
           USBD_Start(&hUsbDeviceFS) == USBD_OK &&
           /* Last: after the first FreeRTOS call the HAL tick stands still until the scheduler runs */
           xTaskCreate(usb_log_task, "usb_log", 256U, NULL, 1U, &s_task) == pdPASS;
}

void log_printf(const char *fmt, ...)
{
    char    line[128]; /* Longer text is cut */
    va_list ap;
    int     n;

    va_start(ap, fmt);
    n = vsnprintf(line, sizeof(line), fmt, ap);
    va_end(ap);
    if (n <= 0) {
        return;
    }
    if ((size_t)n >= sizeof(line)) {
        n = (int)sizeof(line) - 1;
    }
    taskENTER_CRITICAL();
    (void)log_ring_put(&s_ring, line, (size_t)n);
    taskEXIT_CRITICAL();
    if (s_task != NULL && xTaskGetSchedulerState() == taskSCHEDULER_RUNNING) {
        (void)xTaskNotifyGive(s_task);
    }
}

uint32_t log_dropped(void)
{
    return s_ring.dropped;
}
