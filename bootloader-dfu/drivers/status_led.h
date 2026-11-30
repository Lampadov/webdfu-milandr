/* Загрузчик использует этот вывод, пока работает в DFU. */
#ifndef BOOT_STATUS_LED_H
#define BOOT_STATUS_LED_H

#include <stdbool.h>
#include <MDR32FxQI_rst_clk.h>
#include "boot_config.h"

#if BOOT_STATUS_LED_ENABLED
/* Через bit-band меняем только выбранный вывод, в том числе в RXTX. */
#define LED_GPIO_BIT(field, bit) (*(volatile uint32_t *)(PERIPH_BB_BASE + \
    ((uintptr_t)&BOOT_STATUS_LED_PORT->field - PERIPH_BASE) * 32u + (bit) * 4u))
#define LED_GPIO(field) LED_GPIO_BIT(field, BOOT_STATUS_LED_PIN)
#define LED_GPIO_PAIR(field, bit) LED_GPIO_BIT(field, 2u * BOOT_STATUS_LED_PIN + (bit))

static inline void status_led_set(bool on)
{
    LED_GPIO(RXTX) = on ? BOOT_STATUS_LED_ACTIVE : (1u - BOOT_STATUS_LED_ACTIVE);
}

static inline void status_led_init(void)
{
    MDR_RST_CLK->PER_CLOCK |= BOOT_STATUS_LED_PCLK;
    LED_GPIO(OE) = 0;
    LED_GPIO_PAIR(FUNC, 0) = 0;
    LED_GPIO_PAIR(FUNC, 1) = 0;
    LED_GPIO(PULL) = 0;
    LED_GPIO_BIT(PULL, BOOT_STATUS_LED_PIN + 16u) = 0;
    LED_GPIO(PD) = 0; /* Двухтактный выход. */
    LED_GPIO_PAIR(PWR, 0) = 1; /* Включаем выход, сохраняя старший бит настройки скорости. */
    status_led_set(false);
    LED_GPIO(ANALOG) = 1; /* Цифровой режим. */
    LED_GPIO(OE) = 1;
}

static inline void status_led_release(void)
{
    status_led_set(false);
    LED_GPIO(OE) = 0;
    LED_GPIO(ANALOG) = 0;
}
#else
static inline void status_led_init(void) {}
static inline void status_led_release(void) {}
#endif

#endif /* BOOT_STATUS_LED_H */
