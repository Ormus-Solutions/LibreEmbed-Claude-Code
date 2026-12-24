/* DroneCAN (libcanard for v0, MIT) on STM32G4 FDCAN. One task owns the library: libcanard is not thread-safe.
 * Other tasks pass data to this task through queues and never call canard functions.
 */
#include "canard.h"
#include "g4_fdcan.h"
#include <string.h>

#define NODE_ID        20U
#define BITRATE_KBIT   1000U
#define PRIO_DRONECAN  5U

/* Take these from the code that dronecan_dsdlc generates for your messages, not from memory */
typedef struct {
    uint16_t type_id;
    uint64_t signature;
    CanardTransferType kind;
} accepted_t;

extern const accepted_t g_dronecan_accepted[]; /* At most 7 broadcast types: see the filters below */
extern const size_t     g_dronecan_accepted_count;
extern void dronecan_on_transfer(const CanardRxTransfer *t);          /* Copy the data out, do not block */
extern void dronecan_periodic(CanardInstance *ins, uint32_t now_ms);  /* NodeStatus and other broadcasts */

static g4_can_t       s_can;
static CanardInstance s_canard;
static uint8_t        s_pool[2048] __attribute__((aligned(8))); /* Check canardGetPoolAllocatorStatistics() */

void FDCAN2_IT0_IRQHandler(void) { HAL_FDCAN_IRQHandler(&s_can.hal); }

static bool should_accept(const CanardInstance *ins, uint64_t *signature, uint16_t type_id,
                          CanardTransferType kind, uint8_t source)
{
    (void)ins;
    (void)source;
    for (size_t i = 0; i < g_dronecan_accepted_count; i++) {
        if (g_dronecan_accepted[i].type_id == type_id && g_dronecan_accepted[i].kind == kind) {
            *signature = g_dronecan_accepted[i].signature;
            return true;
        }
    }
    return false;
}

static void on_reception(CanardInstance *ins, CanardRxTransfer *t)
{
    (void)ins;
    dronecan_on_transfer(t);
}

/* 29-bit ID: priority 28..24, message type 23..8, service flag 7, source 6..0.
 * For services: type 23..16, request flag 15, destination 14..8. */
static bool set_filters(void)
{
    uint32_t n  = 0U;
    bool     ok = g4_can_filter(&s_can, n++, (NODE_ID << 8) | 0x80U, 0x00007F80U, true); /* Services to us */

    for (size_t i = 0; i < g_dronecan_accepted_count && ok; i++) {
        if (g_dronecan_accepted[i].kind == CanardTransferTypeBroadcast) {
            ok = g4_can_filter(&s_can, n++, (uint32_t)g_dronecan_accepted[i].type_id << 8, 0x00FFFF80U, true);
        }
    }
    return ok; /* False when more than 7 broadcast types are listed: merge some with a wider mask */
}

static void pump_tx(bool drop)
{
    const CanardCANFrame *c;

    while ((c = canardPeekTxQueue(&s_canard)) != NULL) {
        if (!drop) {
            g4_can_frame_t f = {.id = c->id & CANARD_CAN_EXT_ID_MASK, .len = c->data_len, .ext = true};
            (void)memcpy(f.data, c->data, sizeof(f.data));
            if (!g4_can_send(&s_can, &f)) {
                break; /* The transmit complete interrupt wakes this task again */
            }
        }
        canardPopTxQueue(&s_canard);
    }
}

static void dronecan_task(void *arg)
{
    TickType_t last       = xTaskGetTickCount();
    TickType_t last_clean = last;
    uint64_t   now_us     = 0U; /* 64 bits: must never wrap */

    (void)arg;
    if (!g4_can_start(&s_can, xTaskGetCurrentTaskHandle())) {
        vTaskDelete(NULL);
    }
    for (;;) {
        g4_can_frame_t f;
        TickType_t     now;

        (void)ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(10U));
        now     = xTaskGetTickCount();
        now_us += (uint64_t)(now - last) * (1000000U / configTICK_RATE_HZ);
        last    = now;

        while (xQueueReceive(s_can.rx_queue, &f, 0U) == pdTRUE) {
            if (f.ext) {
                CanardCANFrame c = {.id = f.id | CANARD_CAN_FRAME_EFF, .data_len = f.len};
                (void)memcpy(c.data, f.data, sizeof(f.data));
                (void)canardHandleRxFrame(&s_canard, &c, now_us);
            }
        }
        if ((now - last_clean) >= pdMS_TO_TICKS(1000U)) {
            canardCleanupStaleTransfers(&s_canard, now_us);
            last_clean = now;
        }
        dronecan_periodic(&s_canard, (uint32_t)(now_us / 1000U));
        (void)g4_can_service(&s_can);
        pump_tx(s_can.bus_off); /* During bus-off nothing may pile up: it would go out late, and use up the pool */
    }
}

bool dronecan_start(void)
{
    QueueHandle_t q = xQueueCreate(32U, sizeof(g4_can_frame_t));

    if (q == NULL || !g4_can_init(&s_can, FDCAN2, BITRATE_KBIT, 0U, 8U, q) || !set_filters()) {
        return false;
    }
    canardInit(&s_canard, s_pool, sizeof(s_pool), on_reception, should_accept, NULL);
    canardSetLocalNodeID(&s_canard, NODE_ID);
    return xTaskCreate(dronecan_task, "dronecan", 768U, NULL, PRIO_DRONECAN, NULL) == pdPASS;
}
