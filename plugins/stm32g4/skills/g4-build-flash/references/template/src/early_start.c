/* Runs before .data is copied. Linked with -Wl,--wrap=SystemInit, so ST's start-up file stays unchanged. */
#include "stm32g4xx.h"

/* Erratum ES0430 2.2.6: the first SRAM access after a reset can fail if it is a write.
 * SRAM parity must be off, as delivered (option bit SRAM_PE = 1): with parity on, reading memory that was never
 * written raises an NMI, and each block needs a first write that is repeated instead.
 * Read each SRAM block once first. Naked: a normal function could push registers, which is a write. */
__attribute__((naked, used)) void __wrap_SystemInit(void)
{
    __asm volatile("movs r0, #0            \n"
                   "movt r0, #0x2000       \n" /* 0x20000000 SRAM1 */
                   "ldr  r1, [r0]          \n"
                   "movw r1, #0x8000       \n"
                   "ldr  r2, [r0, r1]      \n" /* 0x20008000 */
                   "movt r0, #0x2001       \n"
                   "ldr  r2, [r0]          \n" /* 0x20010000 */
                   "movw r1, #0x4000       \n"
                   "ldr  r2, [r0, r1]      \n" /* 0x20014000 SRAM2 */
                   "movt r0, #0x1000       \n"
                   "ldr  r2, [r0]          \n" /* 0x10000000 CCM SRAM */
                   "b    __real_SystemInit \n");
}

/* newlib's __libc_init_array() calls this. The link uses -nostartfiles, so GCC's own copy is not there. */
void _init(void);
void _init(void) {}
