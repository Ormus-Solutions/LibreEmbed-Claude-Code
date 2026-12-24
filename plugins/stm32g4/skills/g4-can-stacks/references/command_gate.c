#include "command_gate.h"

void gate_init(gate_t *g, const gate_config_t *cfg)
{
    *g = (gate_t){.cfg = *cfg, .value = cfg->safe};
}

void gate_trip(gate_t *g)
{
    g->active = false;
    g->value  = g->cfg.safe;
}

bool gate_command(gate_t *g, uint8_t bus, int32_t value, uint32_t received_ms, uint32_t now_ms)
{
    bool neutral;

    (void)gate_output(g, now_ms); /* Apply a timeout that has already passed */
    if (bus != g->cfg.command_bus || value < g->cfg.min || value > g->cfg.max ||
        (now_ms - received_ms) >= g->cfg.timeout_ms) { /* Also refuses a time in the future */
        g->rejected++;
        return false;
    }
    neutral = value >= g->cfg.safe - g->cfg.neutral_band && value <= g->cfg.safe + g->cfg.neutral_band;
    if (!g->active && !neutral) {
        g->rejected++;
        return false; /* No jump back to full power when the link returns */
    }
    g->active  = true;
    g->value   = value;
    g->last_ms = received_ms;
    return true;
}

int32_t gate_output(gate_t *g, uint32_t now_ms)
{
    /* Correct when the counter wraps. The second test: now_ms may have been read just before the command arrived */
    if (g->active && (now_ms - g->last_ms) >= g->cfg.timeout_ms && (g->last_ms - now_ms) >= g->cfg.timeout_ms) {
        gate_trip(g);
    }
    return g->value;
}
