#include "g4_fdcan.h"

#define BACKOFF_FIRST_MS 100U
#define BACKOFF_MAX_MS   1600U
#define HEALTHY_MS       5000U
#define ALL_TX_BUFFERS   (FDCAN_TX_BUFFER0 | FDCAN_TX_BUFFER1 | FDCAN_TX_BUFFER2)
#define USED_ITS         (FDCAN_IT_RX_FIFO0_NEW_MESSAGE | FDCAN_IT_RX_FIFO0_MESSAGE_LOST | FDCAN_IT_TX_COMPLETE | \
                          FDCAN_IT_BUS_OFF)

/* Bit timing in functional values: bit = 1 + seg1 + seg2 quanta */
static bool set_timing(FDCAN_InitTypeDef *init, uint32_t kbit)
{
    uint32_t f = HAL_RCCEx_GetPeriphCLKFreq(RCC_PERIPHCLK_FDCAN);

    if (kbit != 1000U && kbit != 500U) {
        return false;
    }
    if (f == 80000000U) {          /* 16 quanta, sample point 87.5 % */
        init->NominalPrescaler = 5000U / kbit;
        init->NominalTimeSeg1  = 13U;
        init->NominalTimeSeg2  = 2U;
    } else if (f == 85000000U) {   /* 17 quanta, sample point 88.2 % */
        init->NominalPrescaler = 5000U / kbit;
        init->NominalTimeSeg1  = 14U;
        init->NominalTimeSeg2  = 2U;
    } else {
        return false;              /* Wrong clock source: refuse instead of guessing */
    }
    init->NominalSyncJumpWidth = 2U;
    return true;
}

bool g4_can_init(g4_can_t *can, FDCAN_GlobalTypeDef *instance, uint32_t kbit,
                 uint32_t n_std, uint32_t n_ext, QueueHandle_t rx_queue)
{
    FDCAN_InitTypeDef *init = &can->hal.Init;

    if (n_std > 28U || n_ext > 8U || rx_queue == NULL) {
        return false;
    }
    g4_can_stop(can);
    (void)xQueueReset(rx_queue);
    can->rx_queue   = rx_queue;
    can->bus_off    = false;
    can->retry_at   = 0U;
    can->backoff_ms = BACKOFF_FIRST_MS;

    can->hal.Instance          = instance;
    init->ClockDivider         = FDCAN_CLOCK_DIV1; /* Shared: the HAL writes it only for FDCAN1 */
    init->FrameFormat          = FDCAN_FRAME_CLASSIC;
    init->Mode                 = FDCAN_MODE_NORMAL;
    init->AutoRetransmission   = ENABLE;
    init->TransmitPause        = DISABLE;
    init->ProtocolException    = DISABLE;
    init->DataPrescaler        = 1U;               /* Data phase is unused in classic CAN */
    init->DataSyncJumpWidth    = 1U;
    init->DataTimeSeg1         = 1U;
    init->DataTimeSeg2         = 1U;
    init->StdFiltersNbr        = n_std;
    init->ExtFiltersNbr        = n_ext;
    init->TxFifoQueueMode      = FDCAN_TX_FIFO_OPERATION;
    if (!set_timing(init, kbit) || HAL_FDCAN_Init(&can->hal) != HAL_OK) { /* Also clears all filters */
        return false;
    }

    /* Drop everything no filter asked for. The reset default accepts it. Only allowed before Start. */
    if (HAL_FDCAN_ConfigGlobalFilter(&can->hal, FDCAN_REJECT, FDCAN_REJECT,
                                     FDCAN_REJECT_REMOTE, FDCAN_REJECT_REMOTE) != HAL_OK) {
        return false;
    }
    return HAL_FDCAN_ActivateNotification(&can->hal, USED_ITS, ALL_TX_BUFFERS) == HAL_OK;
}

bool g4_can_filter(g4_can_t *can, uint32_t index, uint32_t id, uint32_t mask, bool ext)
{
    FDCAN_FilterTypeDef f = {0};

    if (index >= (ext ? can->hal.Init.ExtFiltersNbr : can->hal.Init.StdFiltersNbr)) {
        return false;
    }
    f.IdType       = ext ? FDCAN_EXTENDED_ID : FDCAN_STANDARD_ID;
    f.FilterIndex  = index;
    f.FilterType   = FDCAN_FILTER_MASK;
    f.FilterConfig = FDCAN_FILTER_TO_RXFIFO0;
    f.FilterID1    = id;
    f.FilterID2    = mask;
    return HAL_FDCAN_ConfigFilter(&can->hal, &f) == HAL_OK;
}

bool g4_can_start(g4_can_t *can, TaskHandle_t owner)
{
    can->owner = owner;
    return HAL_FDCAN_Start(&can->hal) == HAL_OK;
}

void g4_can_stop(g4_can_t *can)
{
    if (can->hal.State == HAL_FDCAN_STATE_BUSY) {
        (void)HAL_FDCAN_DeactivateNotification(&can->hal, USED_ITS);
        (void)HAL_FDCAN_Stop(&can->hal);
    }
}

bool g4_can_send(g4_can_t *can, const g4_can_frame_t *frame)
{
    FDCAN_TxHeaderTypeDef h = {0};
    bool                  ok = false;

    if (frame->len > 8U) {
        return false;
    }
    h.Identifier          = frame->id;
    h.IdType              = frame->ext ? FDCAN_EXTENDED_ID : FDCAN_STANDARD_ID;
    h.TxFrameType         = FDCAN_DATA_FRAME;
    h.DataLength          = frame->len; /* FDCAN_DLC_BYTES_0..8 are 0..8 in this HAL */
    h.ErrorStateIndicator = FDCAN_ESI_ACTIVE;
    h.BitRateSwitch       = FDCAN_BRS_OFF;
    h.FDFormat            = FDCAN_CLASSIC_CAN;
    h.TxEventFifoControl  = FDCAN_NO_TX_EVENTS;

    /* The HAL takes no lock here. Asking for room first also keeps ErrorCode clean. */
    taskENTER_CRITICAL();
    if (!can->bus_off && HAL_FDCAN_GetTxFifoFreeLevel(&can->hal) > 0U) {
        ok = HAL_FDCAN_AddMessageToTxFifoQ(&can->hal, &h, frame->data) == HAL_OK;
    }
    taskEXIT_CRITICAL();
    return ok;
}

static void wake_owner(g4_can_t *can, BaseType_t *woken)
{
    if (can->owner != NULL) {
        vTaskNotifyGiveFromISR(can->owner, woken);
    }
}

void HAL_FDCAN_RxFifo0Callback(FDCAN_HandleTypeDef *hfdcan, uint32_t its)
{
    g4_can_t  *can   = (g4_can_t *)hfdcan;
    BaseType_t woken = pdFALSE;

    if ((its & FDCAN_IT_RX_FIFO0_MESSAGE_LOST) != 0U) {
        can->lost_in_hw++;
    }
    while (HAL_FDCAN_GetRxFifoFillLevel(hfdcan, FDCAN_RX_FIFO0) > 0U) {
        FDCAN_RxHeaderTypeDef h;
        uint8_t               raw[64]; /* A classic frame may carry DLC 9 to 15, and the HAL then copies up to 64 bytes */
        g4_can_frame_t        f = {0};

        if (HAL_FDCAN_GetRxMessage(hfdcan, FDCAN_RX_FIFO0, &h, raw) != HAL_OK) {
            break;
        }
        f.id  = h.Identifier;
        f.ext = h.IdType == FDCAN_EXTENDED_ID;
        f.len = (uint8_t)((h.DataLength > 8U) ? 8U : h.DataLength);
        for (uint32_t i = 0U; i < f.len; i++) {
            f.data[i] = raw[i];
        }
        if (xQueueSendFromISR(can->rx_queue, &f, &woken) != pdTRUE) {
            can->lost_in_sw++;
        }
    }
    wake_owner(can, &woken);
    portYIELD_FROM_ISR(woken);
}

void HAL_FDCAN_TxBufferCompleteCallback(FDCAN_HandleTypeDef *hfdcan, uint32_t buffers)
{
    BaseType_t woken = pdFALSE;

    (void)buffers;
    wake_owner((g4_can_t *)hfdcan, &woken);
    portYIELD_FROM_ISR(woken);
}

/* Runs when bus-off is entered and again when it is left, so read the state */
void HAL_FDCAN_ErrorStatusCallback(FDCAN_HandleTypeDef *hfdcan, uint32_t its)
{
    g4_can_t  *can   = (g4_can_t *)hfdcan;
    BaseType_t woken = pdFALSE;

    if ((its & FDCAN_IT_BUS_OFF) != 0U) {
        can->bus_off = (hfdcan->Instance->PSR & FDCAN_PSR_BO) != 0U;
        wake_owner(can, &woken);
    }
    portYIELD_FROM_ISR(woken);
}

bool g4_can_service(g4_can_t *can)
{
    TickType_t now = xTaskGetTickCount();

    if ((can->hal.Instance->PSR & FDCAN_PSR_BO) == 0U) {
        can->bus_off  = false;
        can->retry_at = 0U;
        if ((now - can->last_bad) > pdMS_TO_TICKS(HEALTHY_MS)) {
            can->backoff_ms = BACKOFF_FIRST_MS;
        }
        return false;
    }

    can->bus_off  = true;
    can->last_bad = now;
    if (can->retry_at == 0U) {
        can->retry_at   = (now + pdMS_TO_TICKS(can->backoff_ms)) | 1U; /* 0 means that no retry is planned */
        can->backoff_ms = (can->backoff_ms * 2U > BACKOFF_MAX_MS) ? BACKOFF_MAX_MS : can->backoff_ms * 2U;
        return false;
    }
    if ((int32_t)(now - can->retry_at) < 0) {
        return false;
    }
    /* Stop sets CCE, which drops the frames in the TX FIFO: no old command goes out late */
    can->retry_at = 0U; /* If the bus stays bad, the next call plans a longer delay */
    return HAL_FDCAN_Stop(&can->hal) == HAL_OK && HAL_FDCAN_Start(&can->hal) == HAL_OK;
}
