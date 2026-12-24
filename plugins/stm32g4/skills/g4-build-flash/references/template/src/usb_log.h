#ifndef USB_LOG_H
#define USB_LOG_H

#include <stdbool.h>
#include <stdint.h>

bool     usb_log_start(void);              /* Before the scheduler starts */
void     log_printf(const char *fmt, ...) __attribute__((format(printf, 1, 2))); /* Tasks only. Never waits */
uint32_t log_dropped(void);

#endif
