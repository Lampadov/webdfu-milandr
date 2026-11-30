#include <MDR32FxQI_rst_clk.h>
#include <MDR32FxQI_utils.h>

#include "board.h"
#include "usb_console.h"
#include "system_K1986VE9xI.h"

static volatile uint32_t ticks;

void SysTick_Handler(void)
{
    ++ticks;
    usb_console_poll();
}

unsigned long millis(void)
{
    return ticks;
}

void board_init(void)
{
    /* USB-порт поднимает частоту ядра до 80 МГц. Сначала настраиваем задержку Flash. */
    RST_CLK_PCLKcmd(RST_CLK_PCLK_EEPROM, ENABLE);
    MDR_EEPROM->CMD = (MDR_EEPROM->CMD & ~EEPROM_CMD_DELAY_Msk) | (3u << EEPROM_CMD_DELAY_Pos);

    /* Вызываем tud_task() и из SysTick, и из USB IRQ. Одинаковый приоритет
     * не даёт этим обработчикам прервать друг друга. */
    NVIC_SetPriority(USB_IRQn, (1u << __NVIC_PRIO_BITS) - 1u);
    usb_console_init();
    SystemCoreClockUpdate();
    DELAY_Init(DELAY_MODE_PROGRAM);
    SysTick_Config(SystemCoreClock / 1000u);
}
