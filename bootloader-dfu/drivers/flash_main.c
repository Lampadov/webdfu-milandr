/* Стирание и запись основной Flash К1986ВЕ9x.
 * Стираем четыре сектора страницы в порядке из SPL. Код и задержка SPL
 * выполняются из ОЗУ. */
#include "flash_main.h"
#include <MDR32FxQI_eeprom.h>
#include <MDR32FxQI_utils.h>

/* Отдельная секция в ОЗУ позволяет убрать неиспользуемый код SPL при линковке.
 * Атрибуты не дают компилятору встроить этот код во Flash. */
#if defined(__GNUC__) && !defined(__ARMCC_VERSION)
#define BOOT_RAM __attribute__((section("BOOT_FLASH_RAM"), noipa))
#else
#define BOOT_RAM __attribute__((section("BOOT_FLASH_RAM"), noinline))
#endif

#define EEPROM_REG_ACCESS_KEY 0x8AAA5551u
#define EEPROM_ADDR_SECTOR_POS 2

#define DELAY_US(us) DELAY_PROGRAM_WaitLoopsAsm(DELAY_PROGRAM_GET_US_LOOPS((us), delay))

BOOT_RAM void boot_flash_apply(uint32_t address, uint32_t data, bool erase)
{
    const uint32_t delay = DELAY_PROGRAM_GET_CONST_US((uint32_t)(FLASH_PROG_FREQ_MHZ * 1E6));
    const uint32_t mode = erase ? EEPROM_CMD_ERASE : EEPROM_CMD_PROG;
    const unsigned sectors = erase ? 4u : 1u;

    MDR_EEPROM->KEY = EEPROM_REG_ACCESS_KEY;
    uint32_t cmd = (MDR_EEPROM->CMD & EEPROM_CMD_DELAY_Msk) | EEPROM_CMD_CON;
    MDR_EEPROM->CMD = cmd;

    /* flash_hw.c передаёт адрес начала страницы и нулевые данные для стирания. */
    for (unsigned sector = 0; sector < sectors; ++sector) {
        MDR_EEPROM->ADR = address + (sector << EEPROM_ADDR_SECTOR_POS);
        MDR_EEPROM->DI = data;
        cmd |= EEPROM_CMD_XE | mode;
        MDR_EEPROM->CMD = cmd;
        DELAY_US(EEPROM_TNVS_US);
        cmd |= EEPROM_CMD_NVSTR;
        MDR_EEPROM->CMD = cmd;

        if (erase) {
            DELAY_US(EEPROM_TERASE_US);
        } else {
            DELAY_US(EEPROM_TPGS_US);
            MDR_EEPROM->CMD = cmd | EEPROM_CMD_YE;
            DELAY_US(EEPROM_TPROG_US);
            MDR_EEPROM->CMD = cmd;
        }

        cmd &= ~mode;
        MDR_EEPROM->CMD = cmd;
        DELAY_US(EEPROM_TNVH_US);
        cmd &= ~(EEPROM_CMD_XE | EEPROM_CMD_NVSTR);
        MDR_EEPROM->CMD = cmd;
        DELAY_US(EEPROM_TRCV_US);
    }

    MDR_EEPROM->CMD = cmd & EEPROM_CMD_DELAY_Msk;
    MDR_EEPROM->KEY = 0;
    if (erase) DELAY_US(EEPROM_THV_US);

    /* После команды обновляем кэш, как в SPL. */
    const volatile uint32_t *const eeprom = (const volatile uint32_t *)EEPROM_BASE;
    for (unsigned i = 5; i != 0; i--)
        (void)eeprom[i << 2];
}
