/* Во время стирания и записи читать Flash нельзя. Код flash_main.c и задержка
 * SPL выполняются из ОЗУ. На это время выключаем прерывания, потому что
 * таблица векторов и обработчики находятся во Flash. USB отвечает хосту NAK.
 * Задержки SPL рассчитаны на 80 МГц, как задано в FLASH_PROG_FREQ_MHZ. */
#include <MDR32FxQI_eeprom.h>
#include "flash_writer.h"
#include "boot_config.h"

#include "drivers/flash_main.h"

static __attribute__((noinline)) void apply(uint32_t addr, uint32_t data, bool erase)
{
    if (addr - BOOT_APP_BASE >= BOOT_APP_SIZE)
        return;
    uint32_t mask = __get_PRIMASK();
    __disable_irq();
    boot_flash_apply(addr, data, erase);
    __set_PRIMASK(mask);
}

void flash_hw_erase_page(uint32_t addr)
{
    if (!(addr & (BOOT_PAGE_SIZE - 1u)))
        apply(addr, 0, true);
}

void flash_hw_program_word(uint32_t addr, uint32_t data)
{
    if (!(addr & 3u))
        apply(addr, data, false);
}
