/* CANopenNode v4 target header for STM32G4 with FreeRTOS. Sits on g4_fdcan.c from the g4-peripherals skill.
 *
 * All CANopenNode code runs in tasks. The CAN interrupt only fills a queue, so the locks below never
 * have to block it for long. Field names follow the list in CANopenNode's 301/CO_driver.h (Apache-2.0).
 */
#ifndef CO_DRIVER_TARGET_H
#define CO_DRIVER_TARGET_H

#include "g4_fdcan.h"
#include "semphr.h"
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* The two CANopen instances use one configuration. Storage needs your own code: see 301/CO_storage.h. */
#define CO_CONFIG_STORAGE 0

/* Heap: from FreeRTOS, because newlib's calloc() needs its own heap and locks */
#define CO_alloc(num, size) pvPortCalloc((num), (size))
#define CO_free(ptr)        vPortFree(ptr)

#define CO_LITTLE_ENDIAN
#define CO_SWAP_16(x) x
#define CO_SWAP_32(x) x
#define CO_SWAP_64(x) x

typedef uint_fast8_t bool_t;
typedef float        float32_t;
typedef double       float64_t;

/* A received message is a g4_can_frame_t */
#define CO_CANrxMsg_readIdent(msg) ((uint16_t)((const g4_can_frame_t *)(msg))->id)
#define CO_CANrxMsg_readDLC(msg)   (((const g4_can_frame_t *)(msg))->len)
#define CO_CANrxMsg_readData(msg)  (((const g4_can_frame_t *)(msg))->data)

typedef struct {
    uint16_t ident;
    uint16_t mask;
    void    *object;
    void (*CANrx_callback)(void *object, void *message);
} CO_CANrx_t;

typedef struct {
    uint32_t        ident;
    uint8_t         DLC;
    uint8_t         data[8];
    volatile bool_t bufferFull;
    volatile bool_t syncFlag;
} CO_CANtx_t;

/* CANptr points to one of these, one per bus. Fill in instance and rx_queue, leave the rest zero. */
typedef struct {
    g4_can_t             can;
    FDCAN_GlobalTypeDef *instance;
    QueueHandle_t        rx_queue;
    TaskHandle_t         owner;     /* The task that runs co_g4_poll() */
    SemaphoreHandle_t    od_mutex;
} co_g4_bus_t;

typedef struct {
    void             *CANptr;
    CO_CANrx_t       *rxArray;
    uint16_t          rxSize;
    CO_CANtx_t       *txArray;
    uint16_t          txSize;
    uint16_t          CANerrorStatus;
    volatile bool_t   CANnormal;
    volatile bool_t   useCANrxFilters;
    volatile bool_t   bufferInhibitFlag;
    volatile bool_t   firstCANtxMessage;
    volatile uint16_t CANtxCount;
    uint32_t          errOld;
} CO_CANmodule_t;

/* The type must exist even with storage off */
typedef struct {
    void   *addr;
    size_t  len;
    uint8_t subIndexOD;
    uint8_t attr;
} CO_storage_entry_t;

#define CO_G4_BUS(module) ((co_g4_bus_t *)((module)->CANptr))

/* Short sections, called from tasks only. They mask interrupts up to configMAX_SYSCALL_INTERRUPT_PRIORITY. */
#define CO_LOCK_CAN_SEND(module)   do { (void)(module); taskENTER_CRITICAL(); } while (0)
#define CO_UNLOCK_CAN_SEND(module) do { (void)(module); taskEXIT_CRITICAL(); } while (0)
#define CO_LOCK_EMCY(module)       do { (void)(module); taskENTER_CRITICAL(); } while (0)
#define CO_UNLOCK_EMCY(module)     do { (void)(module); taskEXIT_CRITICAL(); } while (0)

/* Held for the whole 1 ms run, so a mutex. Not recursive: never take it inside a CANopenNode callback. */
#define CO_LOCK_OD(module)         (void)xSemaphoreTake(CO_G4_BUS(module)->od_mutex, portMAX_DELAY)
#define CO_UNLOCK_OD(module)       (void)xSemaphoreGive(CO_G4_BUS(module)->od_mutex)

/* The receive callbacks run in one task and the processing in another */
#define CO_FLAG_READ(rxNew)  ((rxNew) != NULL)
#define CO_FLAG_SET(rxNew)   do { __DMB(); (rxNew) = (void *)1L; } while (0)
#define CO_FLAG_CLEAR(rxNew) do { __DMB(); (rxNew) = NULL; } while (0)

/* Called by the owner task only: receive, send what is waiting, restart after bus-off */
void co_g4_poll(CO_CANmodule_t *module);

#endif
