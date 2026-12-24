/* STM32G474xE and G473xE, 512 KB. Valid for DBANK=1 and DBANK=0: all borders are on 4 KB.
 * RAM is SRAM1 + SRAM2 + CCM SRAM through its alias.
 * Behind a bootloader: move ORIGIN of FLASH up to a 4 KB border and shorten LENGTH by the same amount.
 */
MEMORY
{
    FLASH (rx)  : ORIGIN = 0x08000000, LENGTH = 504K
    LOG   (r)   : ORIGIN = 0x0807E000, LENGTH = 8K
    RAM   (rwx) : ORIGIN = 0x20000000, LENGTH = 128K
}
INCLUDE g4_sections.ld
