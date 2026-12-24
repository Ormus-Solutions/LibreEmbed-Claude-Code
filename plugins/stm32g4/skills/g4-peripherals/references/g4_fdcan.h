/* Classic CAN on STM32G4 FDCAN with FreeRTOS: fixed filters, interrupt drain, bus-off restart.
 *
 * Use, for each bus:
 *   static g4_can_t s_bus;                      zero-initialised
 *   g4_can_init(&s_bus, FDCAN1, 1000U, n_std, n_ext, queue);
 *   g4_can_filter(&s_bus, ...);                 once per filter, before or after the start
 *   g4_can_start(&s_bus, owner_task);
 *   void FDCAN1_IT0_IRQHandler(void) { HAL_FDCAN_IRQHandler(&s_bus.hal); }
 * The owner task waits with ulTaskNotifyTake(), empties the queue, sends, and calls g4_can_service().
 * The caller sets up the pins, the FDCAN bus clock and the NVIC. The interrupt priority must allow FreeRTOS calls.
 */
#ifndef G4_FDCAN_H
#define G4_FDCAN_H

#include "FreeRTOS.h"
#include "queue.h"
#include "stm32g4xx_hal.h"
#include "task.h"
#include <stdbool.h>

typedef struct {
    uint32_t id;
    uint8_t  len;     /* 0 to 8 */
    bool     ext;
    uint8_t  data[8];
} g4_can_frame_t;

typedef struct {
    FDCAN_HandleTypeDef hal;          /* Must stay first: the callbacks cast back from it */
    QueueHandle_t       rx_queue;     /* Of g4_can_frame_t, 32 or more */
    TaskHandle_t        owner;        /* Notified on receive, transmit complete and bus-off. May be NULL */
    volatile uint32_t   lost_in_hw;   /* RX FIFO was full */
    volatile uint32_t   lost_in_sw;   /* rx_queue was full */
    volatile bool       bus_off;
    TickType_t          retry_at;
    TickType_t          last_bad;
    uint32_t            backoff_ms;
} g4_can_t;

/* kbit is 1000 or 500. Up to 28 standard and 8 extended filters. May be called again to start over. */
bool g4_can_init(g4_can_t *can, FDCAN_GlobalTypeDef *instance, uint32_t kbit,
                 uint32_t n_std, uint32_t n_ext, QueueHandle_t rx_queue);

/* In the mask, 1 means that this bit must match. Filters never set accept nothing. */
bool g4_can_filter(g4_can_t *can, uint32_t index, uint32_t id, uint32_t mask, bool ext);

bool g4_can_start(g4_can_t *can, TaskHandle_t owner);
void g4_can_stop(g4_can_t *can);

/* From tasks only. False: no free slot, or bus-off. */
bool g4_can_send(g4_can_t *can, const g4_can_frame_t *frame);

/* Every 10 to 50 ms from the owner. True: the bus was restarted, so drop everything still waiting to be sent. */
bool g4_can_service(g4_can_t *can);

#endif
