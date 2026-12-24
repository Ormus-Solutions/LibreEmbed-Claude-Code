/* STM32G473xC and G474xC, 256 KB, only for DBANK=1 as delivered.
 * Bank 1 is 0x08000000-0x0801FFFF and bank 2 is 0x08040000-0x0805FFFF, with a gap between them.
 * 120 KB of bank 2 is free at 0x08040000: add a region and a section for it when bank 1 is full.
 * With DBANK=0 the flash is contiguous to 0x0803FFFF and this LOG address does not exist.
 */
MEMORY
{
    FLASH (rx)  : ORIGIN = 0x08000000, LENGTH = 128K
    LOG   (r)   : ORIGIN = 0x0805E000, LENGTH = 8K
    RAM   (rwx) : ORIGIN = 0x20000000, LENGTH = 128K
}
INCLUDE g4_sections.ld
