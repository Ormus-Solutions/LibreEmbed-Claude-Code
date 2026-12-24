/* Decides which actuator command is used. Plain C11: no HAL, no FreeRTOS, so it can be tested on the PC.
 * One task owns the gate. Other tasks pass received commands to it through a queue.
 * Read now_ms after taking a command from the queue: a command that seems to come from the future is refused.
 */
#ifndef COMMAND_GATE_H
#define COMMAND_GATE_H

#include <stdbool.h>
#include <stdint.h>

typedef struct {
    uint8_t  command_bus;  /* The only bus that may command. Fixed at build time, never changed by a message */
    uint32_t timeout_ms;
    int32_t  min, max;     /* Accepted range */
    int32_t  safe;         /* Output without a valid command */
    int32_t  neutral_band; /* Around safe. After a timeout, a command in this band is needed first */
} gate_config_t;

typedef struct {
    gate_config_t cfg;
    int32_t       value;
    uint32_t      last_ms;
    bool          active;
    uint32_t      rejected;
} gate_t;

void    gate_init(gate_t *g, const gate_config_t *cfg);
bool    gate_command(gate_t *g, uint8_t bus, int32_t value, uint32_t received_ms, uint32_t now_ms);
void    gate_trip(gate_t *g);                       /* Bus-off, emergency stop, a failed self-test */
int32_t gate_output(gate_t *g, uint32_t now_ms);    /* Every control cycle, also when no message came */

#endif
