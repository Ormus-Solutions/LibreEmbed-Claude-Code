/* Two tasks per CANopen bus. OD.h and OD.c come from the object dictionary editor for your device. */
#include "CANopen.h"
#include "OD.h"

#define NODE_ID       10U
#define BITRATE_KBIT  1000U
#define NMT_CONTROL   0U /* Stay pre-operational until a master sends NMT start. Other flags: CO_NMT_Heartbeat.h */
#define PRIO_CO_BUS   6U /* High: receive, SYNC and PDO */
#define PRIO_CO_MAIN  2U /* Low: SDO, heartbeat, emergency */

static co_g4_bus_t s_bus = {.instance = FDCAN1};
static CO_t       *s_co;

void FDCAN1_IT0_IRQHandler(void) { HAL_FDCAN_IRQHandler(&s_bus.can.hal); }

/* Runs every 1 ms, and at once when a frame arrives or leaves */
static void co_bus_task(void *arg)
{
    TickType_t last = xTaskGetTickCount();

    (void)arg;
    for (;;) {
        TickType_t now;

        (void)ulTaskNotifyTake(pdTRUE, 1U);
        now = xTaskGetTickCount();
        CO_LOCK_OD(s_co->CANmodule);
        if (s_co->CANmodule->CANnormal) {
            co_g4_poll(s_co->CANmodule);
            if (now != last && !s_co->nodeIdUnconfigured) {
                uint32_t us   = (now - last) * (1000000U / configTICK_RATE_HZ);
                bool_t   sync = CO_process_SYNC(s_co, us, NULL);
                CO_process_RPDO(s_co, sync, us, NULL);
                /* Read new commands from the OD here and pass them to the command gate */
                CO_process_TPDO(s_co, sync, us, NULL);
            }
        }
        CO_UNLOCK_OD(s_co->CANmodule);
        last = now;
    }
}

static bool co_comm_init(void)
{
    uint32_t info = 0U;

    if (CO_CANinit(s_co, &s_bus, BITRATE_KBIT) != CO_ERROR_NO) {
        return false;
    }
    if (CO_CANopenInit(s_co, NULL, NULL, OD, NULL, NMT_CONTROL, 500U, 1000U, 500U, false,
                       NODE_ID, &info) != CO_ERROR_NO) {
        return false; /* info holds the index of the faulty OD entry */
    }
    if (CO_CANopenInitPDO(s_co, s_co->em, OD, NODE_ID, &info) != CO_ERROR_NO) {
        return false;
    }
    CO_CANsetNormalMode(s_co->CANmodule);
    return s_co->CANmodule->CANnormal;
}

static void co_main_task(void *arg)
{
    TickType_t         last  = xTaskGetTickCount();
    CO_NMT_reset_cmd_t reset = CO_RESET_COMM;
    bool               ran   = false;

    (void)arg;
    for (;;) {
        if (reset == CO_RESET_COMM) {
            /* Take and give the mutex once: after that the bus task sees CANnormal == false and stays out */
            s_co->CANmodule->CANnormal = false;
            CO_LOCK_OD(s_co->CANmodule);
            CO_UNLOCK_OD(s_co->CANmodule);
            if (!co_comm_init()) {
                if (!ran) {
                    /* Wrong clock (failed crystal) or OD: a reset would not help and would repeat for ever.
                     * Stay off this bus, and report it another way */
                    vTaskDelete(NULL);
                }
                NVIC_SystemReset(); /* Outputs to their safe state first */
            }
            ran = true;
        } else if (reset != CO_RESET_NOT) {
            NVIC_SystemReset();     /* Outputs to their safe state first */
        } else {
            /* Running */
        }
        vTaskDelay(pdMS_TO_TICKS(5U));
        TickType_t now = xTaskGetTickCount();
        reset = CO_process(s_co, false, (now - last) * (1000000U / configTICK_RATE_HZ), NULL);
        last  = now;
    }
}

bool co_app_start(void)
{
    CO_config_t *config = NULL; /* With CO_MULTIPLE_OD: one filled-in CO_config_t per instance, kept for ever */
    uint32_t     heap   = 0U;

    s_bus.rx_queue = xQueueCreate(32U, sizeof(g4_can_frame_t));
    s_bus.od_mutex = xSemaphoreCreateMutex();
    s_co           = CO_new(config, &heap);
    if (s_bus.rx_queue == NULL || s_bus.od_mutex == NULL || s_co == NULL) {
        return false;
    }
    s_co->CANmodule->CANptr = &s_bus; /* The locks need it before CO_CANinit() */
    return xTaskCreate(co_bus_task, "co_bus", 512U, NULL, PRIO_CO_BUS, &s_bus.owner) == pdPASS &&
           xTaskCreate(co_main_task, "co_main", 768U, NULL, PRIO_CO_MAIN, NULL) == pdPASS;
}
