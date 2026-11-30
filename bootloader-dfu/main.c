/* После сброса загрузчик проверяет приложение и решает, запускать ли его.
 * В DFU можно войти кнопкой, двойным RESET или по запросу приложения через BKP. */
#include <MDR32FxQI_rst_clk.h>
#include <MDR32FxQI_usb.h>

#include "tusb.h"
#include "device/dcd.h"
#include "boot_config.h"
#include "dfu_session.h"
#include "usb_requests.h"
#include "drivers/usb_io.h"
#include "drivers/status_led.h"

/* При работающем USB ядро тактируется на 80 МГц. */
#define BOOT_HSI_HZ 8000000u
#define BOOT_USB_CPU_HZ 80000000u


static volatile uint32_t s_ms;

void SysTick_Handler(void);

void SysTick_Handler(void)
{
    s_ms++;
}

/* Ждём заданное число тактов через SysTick без прерываний. */
static __attribute__((noinline)) void wait_cpu_cycles(uint32_t cycles)
{
    SysTick->LOAD = cycles - 1u;
    SysTick->VAL  = 0;
    SysTick->CTRL = SysTick_CTRL_CLKSOURCE_Msk | SysTick_CTRL_ENABLE_Msk;
    while (!(SysTick->CTRL & SysTick_CTRL_COUNTFLAG_Msk)) { }
    SysTick->CTRL = 0;
}

#if BOOT_DFU_BUTTON_ENABLED
static bool boot_button_pressed(void)
{
    MDR_PORT_TypeDef *const port = BOOT_DFU_BUTTON_PORT;
    const uint32_t pin = 1u << BOOT_DFU_BUTTON_PIN;
    const uint32_t pull_up = pin << 16;
    const uint32_t clock = MDR_RST_CLK->PER_CLOCK;
    MDR_RST_CLK->PER_CLOCK = clock | BOOT_DFU_BUTTON_PCLK;

    const uint32_t oe = port->OE;
    const uint32_t function = port->FUNC;
    const uint32_t analog = port->ANALOG;
    const uint32_t pull = port->PULL;

    /* Подтягиваем вход вверх. При нажатии кнопка замыкает его на землю. */
    port->OE = oe & ~pin;
    port->FUNC = function & ~(3u << (2u * BOOT_DFU_BUTTON_PIN));
    port->PULL = (pull & ~pin) | pull_up;
    port->ANALOG = analog | pin;

    uint32_t levels = port->RXTX;
    wait_cpu_cycles(BOOT_HSI_HZ / 1000u * 5u);
    levels |= port->RXTX;

    /* Возвращаем настройки вывода перед запуском USB или приложения. */
    port->ANALOG = analog;
    port->PULL = pull;
    port->FUNC = function;
    port->OE = oe;
    MDR_RST_CLK->PER_CLOCK = clock;
    return !(levels & pin);
}
#endif



/* Сразу после установки MSP переходим по адресу Reset_Handler.
 * Так компилятор не обратится к старому стеку. r0 хранит новый MSP, r1 - адрес входа. */
#if defined(__ARMCC_VERSION)
extern __attribute__((noreturn)) void boot_jump(uint32_t sp, uint32_t entry);
#else
__attribute__((naked, noreturn, noipa)) static void boot_jump(
    uint32_t sp __attribute__((unused)), uint32_t entry __attribute__((unused)))
{
    __asm volatile("msr msp, r0\n cpsie i\n bx r1\n");
}
#endif


__attribute__((noinline)) static void disable_and_clear_interrupts(void)
{
    __disable_irq();
    SysTick->CTRL = 0;
    /* Все 32 внешних прерывания К1986ВЕ9х находятся в банке 0 NVIC. */
    NVIC->ICER[0] = UINT32_MAX;
    NVIC->ICPR[0] = UINT32_MAX;
    SCB->ICSR = SCB_ICSR_PENDSTCLR_Msk | SCB_ICSR_PENDSVCLR_Msk;
}

__attribute__((noreturn)) static void start_app(uint32_t entry)
{
    uint32_t sp = fw_app_sp();

    disable_and_clear_interrupts();
    MDR_RST_CLK->PER_CLOCK = RST_CLK_PER_CLOCK_PCLK_EN_RST_CLK;
    SysTick->VAL = 0;
    SCB->VTOR = BOOT_APP_BASE;                /* таблица векторов программы */
    __DSB();
    __ISB();
    boot_jump(sp, entry);
}

/* Если нет запроса остаться в DFU и приложение прошло проверку,
 * запускаем его. Возвращаемся отсюда, только когда нужно поднять USB. */
static void select_boot_mode(void)
{
    /* При переходе из приложения без сброса могут остаться его SysTick
     * и настроенные прерывания NVIC. */
    disable_and_clear_interrupts();
    __enable_irq();

    RST_CLK_PCLKcmd(RST_CLK_PCLK_BKP, ENABLE);
    uint32_t flag = BOOT_BKP_REG;
    BOOT_BKP_REG = BOOT_BKP_DOUBLE_RESET; /* Время проверки CRC тоже входит в ожидание второго RESET. */
    bool stay_in_dfu = flag == BOOT_BKP_DOUBLE_RESET || flag == BOOT_BKP_STAY_IN_DFU;
#if BOOT_DFU_BUTTON_ENABLED
    stay_in_dfu = stay_in_dfu || boot_button_pressed();
#endif
    if (!stay_in_dfu) {
        const uint32_t entry = fw_app_entry();
        if (entry) {
            if (flag != BOOT_BKP_RUN_APP)
                wait_cpu_cycles(BOOT_HSI_HZ / 1000u * BOOT_DOUBLE_RESET_MS);
            BOOT_BKP_REG = 0;
            start_app(entry);
        }
    }
    BOOT_BKP_REG = 0;
}


static volatile uint32_t s_app_start_at;  /* 0 = автозапуск отменён */
#if BOOT_DFU_CAN_AUTO_START
static bool s_await_manifest_status;
#endif
static uint32_t s_initial_flash_delay;    /* настройки Flash до разгона PLL */

static void schedule_app_start(uint32_t delay_ms)
{
    /* Ноль означает, что запуск отменён. */
    s_app_start_at = (s_ms + delay_ms + 1u) | 1u;
}

/* Перед запуском отключаем USB и возвращаем настройки тактирования.
 * На испытанной плате SYSRESETREQ зависал в NVIC_SystemReset(), поэтому
 * запускаем приложение прямым переходом к его Reset_Handler. */
static void try_start_app_from_dfu(void)
{
    /* USB-прерывание может отменить запуск или начать запись.
     * Держим IRQ выключенными с проверки таймера до отключения USB. */
    __disable_irq();
    const uint32_t deadline = s_app_start_at;
    if (!deadline || (int32_t)(s_ms - deadline) < 0) {
        __enable_irq();
        return;
    }
    uint32_t entry = fw_app_entry();
    if (entry == 0) {
        s_app_start_at = 0;
        __enable_irq(); /* программы нет или CRC неверная - остаёмся в DFU */
        return;
    }

    status_led_release();

    /* Снимаем подтяжку D+, чтобы хост увидел отключение. */
    USB_SetHSCR(USB_HSCR_DP_PULLUP_Reset);
    /* Даём хосту 50 мс заметить отключение USB. */
    wait_cpu_cycles(BOOT_USB_CPU_HZ / 1000u * 50u);

    /* Сбрасываем регистры USB перед запуском приложения.
     * Функции USB_SetSC, USB_SetSIM и USB_SetSEPxCTRL добавляют биты
     * к текущим значениям, поэтому старые настройки нужно убрать здесь. */
    for (int ep = 0; ep < 4; ep++)
        MDR_USB->USB_SEP[ep].CTRL = 0;
    MDR_USB->SIM = 0;
    MDR_USB->SC  = 0;
    MDR_USB->SA  = 0;
    MDR_USB->SIS = 0xFFFFu;                   /* флаги сбрасываются записью 1 */
    USB_Reset();
    MDR_USB->HSCR = 0;                        /* приём/передача и подтяжка D+ выключены */
    RST_CLK_PCLKcmd(RST_CLK_PCLK_USB, DISABLE);
    MDR_RST_CLK->USB_CLOCK = 0;

    /* Переводим ядро на HSI 8 МГц, выключаем PLL и HSE. */
    MDR_RST_CLK->CPU_CLOCK   = 0;
    MDR_RST_CLK->PLL_CONTROL = 0;
    MDR_RST_CLK->HS_CONTROL  = 0;
    /* Возвращаем исходные такты ожидания Flash. Например, порт TinyUSB
     * из USB_Examples может включить PLL, рассчитывая на настройки после сброса. */
    MDR_EEPROM->CMD = (MDR_EEPROM->CMD & ~EEPROM_CMD_DELAY_Msk) | s_initial_flash_delay;

    start_app(entry);
}



/* После GETSTATUS хост ждёт 300 мс. Финальная проверка обходится без стирания. */
uint32_t tud_dfu_get_timeout_cb(uint8_t alt, uint8_t state)
{
    (void)alt;
    (void)state;
    return 300u;
}

void tud_dfu_download_cb(uint8_t alt, uint16_t block_num, uint8_t const *data, uint16_t length)
{
    (void)alt;
    tud_dfu_finish_flashing(fw_block(block_num, data, length));
}

/* Когда получены все блоки, проверяем и подтверждаем образ. */
void tud_dfu_manifest_cb(uint8_t alt)
{
    (void)alt;
    const uint8_t st = fw_finish();
    tud_dfu_finish_flashing(st);
    /* Держим USB подключённым, пока хост не получит итоговый статус. */
#if BOOT_DFU_CAN_AUTO_START
    s_await_manifest_status = boot_dfu_complete_session(st);
#else
    boot_dfu_complete_session(st);
#endif
}

#if BOOT_DFU_CAN_AUTO_START
void dcd_edpt0_status_complete(uint8_t rhport, const tusb_control_request_t *request)
{
    (void)rhport;
    /* В первом GETSTATUS этот обработчик срабатывает до tud_dfu_manifest_cb().
     * Для запуска ждём подтверждения следующего GETSTATUS. */
    const uint16_t getstatus = 0xa1u | (DFU_REQUEST_GETSTATUS << 8);
    if (s_await_manifest_status && tu_unaligned_read16(request) == getstatus &&
        request->wIndex == CFG_TUD_MSC) {
        s_await_manifest_status = false;
        schedule_app_start(50);
    }
}
#endif

void boot_cancel_leave(void)
{
    s_app_start_at = 0;
#if BOOT_DFU_CAN_AUTO_START
    s_await_manifest_status = false;
#endif
}

void tud_dfu_abort_cb(uint8_t alt)
{
    (void)alt;
    boot_cancel_leave();
    fw_begin();
}

/* DFU_DETACH запускает уже записанное приложение. */
void tud_dfu_detach_cb(void)
{
#if BOOT_DFU_CAN_AUTO_START
    s_await_manifest_status = false;
#endif
    schedule_app_start(50);
}

uint16_t tud_dfu_upload_cb(uint8_t alt, uint16_t block_num, uint8_t *data, uint16_t length)
{
    if (alt != 0) return 0;
    const uint16_t count = fw_read_block(block_num, data, length);
    if (count) boot_cancel_leave();
    return count;
}


int main(void)
{
    select_boot_mode();

    /* Перед переходом на 80 МГц ставим три такта ожидания Flash.
     * Исходное значение понадобится при запуске приложения. */
    RST_CLK_PCLKcmd(RST_CLK_PCLK_EEPROM, ENABLE);
    s_initial_flash_delay = MDR_EEPROM->CMD & EEPROM_CMD_DELAY_Msk;
    MDR_EEPROM->CMD = (MDR_EEPROM->CMD & ~EEPROM_CMD_DELAY_Msk) | (3u << EEPROM_CMD_DELAY_Pos);

    static const tusb_rhport_init_t dev_init = { .role = TUSB_ROLE_DEVICE, .speed = TUSB_SPEED_FULL };
    tud_rhport_init(0, &dev_init);                  /* Ядро 80 МГц, USB 48 МГц. */

    /* Порт MDR поднимает частоту ядра с 8 до 80 МГц. SysTick считает миллисекунды. */
    SysTick_Config(BOOT_USB_CPU_HZ / 1000u);
    status_led_init();

    for (;;) {
        /* TinyUSB работает и в USB IRQ. На время tud_task_ext() выключаем
         * прерывания, чтобы два обработчика не обратились к очереди одновременно. */
        __disable_irq();
        tud_task_ext(0, false); /* Обрабатываем события без ожидания. */
        __enable_irq();

        const uint32_t now = s_ms;
#if BOOT_STATUS_LED_ENABLED
        /* Светодиод меняет состояние каждые 128 мс. */
        status_led_set(!(now & 128u));
#endif

        const uint32_t deadline = s_app_start_at;
        if (deadline && (int32_t)(now - deadline) >= 0)
            try_start_app_from_dfu();
    }
}
