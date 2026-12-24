/* CANopenNode v4 driver for STM32G4 FDCAN on top of g4_fdcan.c. Any number of instances: no globals. */
#include "301/CO_driver.h"
#include <string.h>

#define MAX_STD_FILTERS 28U

void CO_CANsetConfigurationMode(void *CANptr)
{
    if (CANptr != NULL) {
        g4_can_stop(&((co_g4_bus_t *)CANptr)->can);
    }
}

void CO_CANsetNormalMode(CO_CANmodule_t *CANmodule)
{
    co_g4_bus_t *bus = CO_G4_BUS(CANmodule);

    if (g4_can_start(&bus->can, bus->owner)) {
        CANmodule->CANnormal = true;
    }
}

CO_ReturnError_t CO_CANmodule_init(CO_CANmodule_t *CANmodule, void *CANptr, CO_CANrx_t rxArray[], uint16_t rxSize,
                                   CO_CANtx_t txArray[], uint16_t txSize, uint16_t CANbitRate)
{
    co_g4_bus_t *bus = CANptr;
    uint32_t     n_filters;

    if (CANmodule == NULL || bus == NULL || rxArray == NULL || txArray == NULL || bus->od_mutex == NULL) {
        return CO_ERROR_ILLEGAL_ARGUMENT;
    }
    taskENTER_CRITICAL(); /* The bus task reads CANptr to find the mutex */
    (void)memset(CANmodule, 0, sizeof(*CANmodule));
    CANmodule->CANptr = CANptr;
    taskEXIT_CRITICAL();
    CANmodule->rxArray           = rxArray;
    CANmodule->rxSize            = rxSize;
    CANmodule->txArray           = txArray;
    CANmodule->txSize            = txSize;
    CANmodule->useCANrxFilters   = rxSize <= MAX_STD_FILTERS;
    CANmodule->firstCANtxMessage = true;
    (void)memset(rxArray, 0, rxSize * sizeof(rxArray[0]));
    (void)memset(txArray, 0, txSize * sizeof(txArray[0]));
    for (uint16_t i = 0U; i < rxSize; i++) {
        rxArray[i].mask = 0xFFFFU;
    }

    /* One hardware filter per receive object if they fit, else one that passes every standard frame */
    n_filters = CANmodule->useCANrxFilters ? rxSize : 1U;
    if (!g4_can_init(&bus->can, bus->instance, CANbitRate, n_filters, 0U, bus->rx_queue)) {
        return CO_ERROR_ILLEGAL_BAUDRATE; /* Or a wrong FDCAN clock */
    }
    if (!CANmodule->useCANrxFilters && !g4_can_filter(&bus->can, 0U, 0U, 0U, false)) {
        return CO_ERROR_ILLEGAL_ARGUMENT;
    }
    return CO_ERROR_NO;
}

void CO_CANmodule_disable(CO_CANmodule_t *CANmodule)
{
    if (CANmodule != NULL && CANmodule->CANptr != NULL) {
        CANmodule->CANnormal = false;
        g4_can_stop(&CO_G4_BUS(CANmodule)->can);
    }
}

/* Also called while running, when an SDO write changes a COB-ID */
CO_ReturnError_t CO_CANrxBufferInit(CO_CANmodule_t *CANmodule, uint16_t index, uint16_t ident, uint16_t mask,
                                    bool_t rtr, void *object, void (*CANrx_callback)(void *object, void *message))
{
    bool ok = true;

    /* Remote frames are rejected in hardware. Only node guarding needs them, which is off by default. */
    if (CANmodule == NULL || object == NULL || CANrx_callback == NULL || index >= CANmodule->rxSize || rtr) {
        return CO_ERROR_ILLEGAL_ARGUMENT;
    }
    taskENTER_CRITICAL();
    CANmodule->rxArray[index].object         = object;
    CANmodule->rxArray[index].CANrx_callback = CANrx_callback;
    CANmodule->rxArray[index].ident          = ident & 0x7FFU;
    CANmodule->rxArray[index].mask           = mask & 0x7FFU;
    if (CANmodule->useCANrxFilters) {
        ok = g4_can_filter(&CO_G4_BUS(CANmodule)->can, index, ident & 0x7FFU, mask & 0x7FFU, false);
    }
    taskEXIT_CRITICAL();
    return ok ? CO_ERROR_NO : CO_ERROR_ILLEGAL_ARGUMENT;
}

CO_CANtx_t *CO_CANtxBufferInit(CO_CANmodule_t *CANmodule, uint16_t index, uint16_t ident, bool_t rtr,
                               uint8_t noOfBytes, bool_t syncFlag)
{
    CO_CANtx_t *b;

    if (CANmodule == NULL || index >= CANmodule->txSize || rtr || noOfBytes > 8U) {
        return NULL;
    }
    b             = &CANmodule->txArray[index];
    b->ident      = ident & 0x7FFU;
    b->DLC        = noOfBytes;
    b->bufferFull = false;
    b->syncFlag   = syncFlag;
    return b;
}

static bool send_now(CO_CANmodule_t *CANmodule, const CO_CANtx_t *b)
{
    g4_can_frame_t f = {.id = b->ident, .len = b->DLC, .ext = false};

    (void)memcpy(f.data, b->data, sizeof(f.data));
    if (!g4_can_send(&CO_G4_BUS(CANmodule)->can, &f)) {
        return false;
    }
    CANmodule->bufferInhibitFlag = b->syncFlag;
    return true;
}

CO_ReturnError_t CO_CANsend(CO_CANmodule_t *CANmodule, CO_CANtx_t *buffer)
{
    CO_ReturnError_t err = CO_ERROR_NO;

    CO_LOCK_CAN_SEND(CANmodule);
    if (buffer->bufferFull) {
        if (!CANmodule->firstCANtxMessage) {
            CANmodule->CANerrorStatus |= CO_CAN_ERRTX_OVERFLOW;
        }
        err = CO_ERROR_TX_OVERFLOW;
    } else if (CANmodule->CANtxCount != 0U || !send_now(CANmodule, buffer)) {
        buffer->bufferFull = true; /* co_g4_poll() sends it when a slot is free */
        CANmodule->CANtxCount++;
    } else {
        /* Sent */
    }
    CO_UNLOCK_CAN_SEND(CANmodule);
    return err;
}

/* Drops what waits in software. Up to 3 frames already in the FDCAN still go out. */
void CO_CANclearPendingSyncPDOs(CO_CANmodule_t *CANmodule)
{
    bool deleted = false;

    CO_LOCK_CAN_SEND(CANmodule);
    if (CANmodule->bufferInhibitFlag) {
        CANmodule->bufferInhibitFlag = false;
        deleted                      = true;
    }
    for (uint16_t i = 0U; i < CANmodule->txSize && CANmodule->CANtxCount != 0U; i++) {
        CO_CANtx_t *b = &CANmodule->txArray[i];
        if (b->bufferFull && b->syncFlag) {
            b->bufferFull = false;
            CANmodule->CANtxCount--;
            deleted = true;
        }
    }
    if (deleted) {
        CANmodule->CANerrorStatus |= CO_CAN_ERRTX_PDO_LATE;
    }
    CO_UNLOCK_CAN_SEND(CANmodule);
}

/* Called by CO_process() */
void CO_CANmodule_process(CO_CANmodule_t *CANmodule)
{
    g4_can_t *can  = &CO_G4_BUS(CANmodule)->can;
    uint32_t  ecr  = can->hal.Instance->ECR;
    uint32_t  tec  = (ecr & FDCAN_ECR_TEC) >> FDCAN_ECR_TEC_Pos;
    uint32_t  rec  = (ecr & FDCAN_ECR_REC) >> FDCAN_ECR_REC_Pos;
    bool      rp   = (ecr & FDCAN_ECR_RP) != 0U;
    uint32_t  lost = can->lost_in_hw + can->lost_in_sw;
    uint16_t  s;

    CO_LOCK_CAN_SEND(CANmodule);
    s = CANmodule->CANerrorStatus & (CO_CAN_ERRTX_OVERFLOW | CO_CAN_ERRTX_PDO_LATE | CO_CAN_ERRRX_OVERFLOW);
    if (can->bus_off) {
        s |= CO_CAN_ERRTX_BUS_OFF;
    }
    if (tec >= 96U)  { s |= CO_CAN_ERRTX_WARNING; }
    if (tec >= 128U) { s |= CO_CAN_ERRTX_PASSIVE; } else { s &= (uint16_t)~CO_CAN_ERRTX_OVERFLOW; }
    if (rec >= 96U || rp) { s |= CO_CAN_ERRRX_WARNING; }
    if (rp)          { s |= CO_CAN_ERRRX_PASSIVE; }
    if (lost != CANmodule->errOld) { /* Reported once per loss, then cleared on the next call */
        CANmodule->errOld = lost;
        s |= CO_CAN_ERRRX_OVERFLOW;
    } else {
        s &= (uint16_t)~CO_CAN_ERRRX_OVERFLOW;
    }
    CANmodule->CANerrorStatus = s;
    CO_UNLOCK_CAN_SEND(CANmodule);
}

static void dispatch(CO_CANmodule_t *CANmodule, g4_can_frame_t *f)
{
    for (uint16_t i = 0U; i < CANmodule->rxSize; i++) { /* The lowest matching index wins */
        const CO_CANrx_t *b = &CANmodule->rxArray[i];
        if (b->CANrx_callback != NULL && ((f->id ^ b->ident) & b->mask) == 0U) {
            b->CANrx_callback(b->object, f);
            return;
        }
    }
}

void co_g4_poll(CO_CANmodule_t *CANmodule)
{
    co_g4_bus_t   *bus = CO_G4_BUS(CANmodule);
    g4_can_frame_t f;
    bool           restarted;

    while (xQueueReceive(bus->rx_queue, &f, 0U) == pdTRUE) {
        dispatch(CANmodule, &f);
    }

    restarted = g4_can_service(&bus->can);
    CO_LOCK_CAN_SEND(CANmodule);
    if (HAL_FDCAN_GetTxFifoFreeLevel(&bus->can.hal) == 3U) {
        CANmodule->firstCANtxMessage = false; /* The boot-up message has gone out */
        CANmodule->bufferInhibitFlag = false;
    }
    for (uint16_t i = 0U; i < CANmodule->txSize && CANmodule->CANtxCount != 0U; i++) {
        CO_CANtx_t *b = &CANmodule->txArray[i];
        if (b->bufferFull) {
            if (!restarted && !send_now(CANmodule, b)) {
                break;
            }
            b->bufferFull = false; /* Sent, or dropped because it dates from before the bus-off */
            CANmodule->CANtxCount--;
        }
    }
    CO_UNLOCK_CAN_SEND(CANmodule);
}
