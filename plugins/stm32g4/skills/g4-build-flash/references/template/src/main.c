/* Smallest useful start: clock, watchdog, one task, a record of why the last run ended. */
#include "FreeRTOS.h"
#include "stm32g4xx_hal.h"
#include "task.h"
#include <stdbool.h>
#ifdef G4_USB_LOG
#include "usb_log.h"
#else
#define log_printf(...) ((void)0)
#endif

extern bool           g4_clock_init(void);  /* g4_clock.c, from the g4-peripherals skill */
extern const uint32_t g_pfnVectors[];       /* Start-up file */

/* Survives a reset, not a power loss. The debug-trace skill has a full fault record. */
#define NOTE_MAGIC 0x4E4F5445U
static struct {
    uint32_t magic;
    int      line;
    char     text[40];
} s_note __attribute__((section(".noinit")));

static IWDG_HandleTypeDef s_iwdg;

void fatal_error(const char *file, int line)
{
    __disable_irq();
    /* Outputs to their safe state here, with direct register writes */
    s_note.magic = NOTE_MAGIC;
    s_note.line  = line;
    for (size_t i = 0U; i < sizeof(s_note.text); i++) {
        s_note.text[i] = *file;
        if (*file != '\0') {
            file++;
        }
    }
    s_note.text[sizeof(s_note.text) - 1U] = '\0';
    __DSB();
    NVIC_SystemReset();
}

void vApplicationStackOverflowHook(TaskHandle_t task, char *name)
{
    (void)task;
    (void)name;
    fatal_error("stack overflow", 0);
}

void vApplicationMallocFailedHook(void) { fatal_error("heap", 0); }

/* ST's default handler loops for ever with the outputs frozen. The debug-trace skill has a full version */
void HardFault_Handler(void);
void HardFault_Handler(void) { fatal_error("hard fault", 0); }

/* One SysTick for both. FreeRTOS keeps it at 1 kHz, which the HAL needs */
extern void xPortSysTickHandler(void);
void SysTick_Handler(void)
{
    HAL_IncTick();
    if (xTaskGetSchedulerState() != taskSCHEDULER_NOT_STARTED) {
        xPortSysTickHandler();
    }
}

static bool watchdog_start(void)
{
    __HAL_DBGMCU_FREEZE_IWDG();
    s_iwdg.Instance       = IWDG;
    s_iwdg.Init.Prescaler = IWDG_PRESCALER_32; /* 1000 x 32 / LSI: 0.94 to 1.09 s */
    s_iwdg.Init.Reload    = 999U;
    s_iwdg.Init.Window    = IWDG_WINDOW_DISABLE;
    return HAL_IWDG_Init(&s_iwdg) == HAL_OK;
}

static void main_task(void *arg)
{
    TickType_t wake = xTaskGetTickCount();
    uint32_t   n    = 0U;

    (void)arg;
    for (;;) {
        (void)HAL_IWDG_Refresh(&s_iwdg); /* Better: only when every important task has reported (rtos-patterns) */
        if ((n++ % 50U) == 0U) {
            log_printf("alive %lu\r\n", (unsigned long)xTaskGetTickCount());
        }
        (void)xTaskDelayUntil(&wake, pdMS_TO_TICKS(100U));
    }
}

int main(void)
{
    bool crystal_ok;

    SCB->VTOR = (uint32_t)g_pfnVectors; /* Correct at any link address, also behind a bootloader */
    __DSB();
    (void)HAL_Init();
    crystal_ok = g4_clock_init();       /* False: runs on HSI16, so leave CAN off */
    if (!watchdog_start()) {
        NVIC_SystemReset();
    }

    /* From here no HAL call may wait until the scheduler runs: see rtos-patterns */
#ifdef G4_USB_LOG
    if (!usb_log_start()) {
        fatal_error("usb", 0);
    }
#endif
    if (s_note.magic == NOTE_MAGIC) {
        log_printf("last reset: %s:%d\r\n", s_note.text, s_note.line);
        s_note.magic = 0U;
    }
    log_printf("crystal %s\r\n", crystal_ok ? "ok" : "FAILED");
    (void)crystal_ok;

    if (xTaskCreate(main_task, "main", 256U, NULL, 2U, NULL) != pdPASS) {
        fatal_error("main task", 0);
    }
    vTaskStartScheduler();
    fatal_error("scheduler", 0);
}
