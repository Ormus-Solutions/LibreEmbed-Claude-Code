#include "g4_flash.h"
#include "stm32g4xx_hal.h"

#define BANK2_START 0x08040000U /* All G47x/G48x sizes, dual bank: RM0440 Tables 7 and 8 */

static volatile bool s_guarded;
static volatile bool s_ecc_error;

static bool dual_bank(void)
{
    return (FLASH->OPTR & FLASH_OPTR_DBANK) != 0U;
}

uint32_t g4_flash_page_size(void)
{
    return dual_bank() ? 0x800U : 0x1000U; /* FLASH_PAGE_SIZE in the HAL is always 0x800 */
}

static bool inside(const g4_flash_area_t *area, uint32_t addr, uint32_t len)
{
    return addr >= area->start && addr < area->end && len <= area->end - addr;
}

/* HAL_FLASHEx_Erase() also contains the mass erase branch. FLASH_PageErase() can only erase one page, and
 * with -ffunction-sections and --gc-sections no mass erase code stays in the image. */
bool g4_flash_erase_page(const g4_flash_area_t *area, uint32_t addr)
{
    uint32_t          size = g4_flash_page_size();
    uint32_t          bank = FLASH_BANK_1;
    uint32_t          offset;
    HAL_StatusTypeDef st;

    if ((addr % size) != 0U || !inside(area, addr, size)) {
        return false;
    }
    offset = addr - FLASH_BASE;
    if (dual_bank() && addr >= BANK2_START) {
        bank   = FLASH_BANK_2;
        offset = addr - BANK2_START;
    }

    if (HAL_FLASH_Unlock() != HAL_OK) { /* FLASH_CR only. The option bytes stay locked. */
        return false;
    }
    __HAL_FLASH_CLEAR_FLAG(FLASH_FLAG_SR_ERRORS);
    __HAL_FLASH_DATA_CACHE_DISABLE();
    st = FLASH_WaitForLastOperation(FLASH_TIMEOUT_VALUE);
    if (st == HAL_OK) {
        FLASH_PageErase(offset / size, bank);
        st = FLASH_WaitForLastOperation(FLASH_TIMEOUT_VALUE);
        CLEAR_BIT(FLASH->CR, FLASH_CR_PER | FLASH_CR_PNB);
    }
    __HAL_FLASH_INSTRUCTION_CACHE_DISABLE(); /* Both caches may hold the old contents */
    __HAL_FLASH_INSTRUCTION_CACHE_RESET();
    __HAL_FLASH_INSTRUCTION_CACHE_ENABLE();
    __HAL_FLASH_DATA_CACHE_RESET();
    __HAL_FLASH_DATA_CACHE_ENABLE();
    (void)HAL_FLASH_Lock();
    return st == HAL_OK;
}

bool g4_flash_write(const g4_flash_area_t *area, uint32_t addr, const uint64_t *data, size_t count)
{
    bool ok = true;

    if ((addr % 8U) != 0U || count > 0x10000U || !inside(area, addr, (uint32_t)count * 8U)) {
        return false;
    }
    if (HAL_FLASH_Unlock() != HAL_OK) {
        return false;
    }
    __HAL_FLASH_CLEAR_FLAG(FLASH_FLAG_SR_ERRORS); /* An old error flag makes the next write fail */
    for (size_t i = 0; i < count && ok; i++) {
        ok = HAL_FLASH_Program(FLASH_TYPEPROGRAM_DOUBLEWORD, addr + (uint32_t)i * 8U, data[i]) == HAL_OK;
    }
    (void)HAL_FLASH_Lock();
    return ok;
}

/* One reader at a time: call it from one task only */
bool g4_flash_read(uint32_t addr, uint64_t *out)
{
    s_ecc_error = false;
    s_guarded   = true;
    __DSB();
    *out = *(const volatile uint64_t *)addr;
    __DSB(); /* The NMI has been taken before the next line runs */
    __ISB();
    s_guarded = false;
    return !s_ecc_error;
}

/* NMI sources on the G4: flash ECC, SRAM parity, and the crystal failure detector (RM0440 Table 100) */
void NMI_Handler(void)
{
    uint32_t ecc = FLASH->ECCR & (FLASH_ECCR_ECCD | FLASH_ECCR_ECCD2);

    if (ecc != 0U && s_guarded) {
        FLASH->ECCR = (FLASH->ECCR & FLASH_ECCR_ECCIE) | ecc; /* Write 1 to clear */
        s_ecc_error = true;
        return;
    }
    if (__HAL_RCC_GET_IT(RCC_IT_CSS)) {
        __HAL_RCC_CLEAR_IT(RCC_IT_CSS); /* Not cleared, the NMI repeats for ever */
        /* The core now runs on HSI16 and every bit rate is wrong. Outputs to safe state, then reset. */
    }
    NVIC_SystemReset(); /* Never return from an NMI with an unknown cause. Save a record first: debug-trace */
}
