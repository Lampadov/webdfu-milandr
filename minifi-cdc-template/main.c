#include <stdio.h>
#include <MDR32FxQI_port.h>
#include <MDR32FxQI_rst_clk.h>
#include <MDR32FxQI_utils.h>

#include "board.h"

#define LED_PIN PORT_Pin_7   /* USR на К1986ВЕ92FI-Mini */
#define LED_DELAY_MS 500u

static void led_init(void);

int main(void)
{
    /* Запускаем плату, таймер и USB-порт для printf. */
    board_init();

		/* Здесь настройте периферию, которая нужна вашей программе. */
    led_init();
    printf("MiniFI ready at %lu ms\n", millis());

		/* Здесь пишите код, который должен выполняться в цикле. */
    while (1) {
        PORT_SetBits(MDR_PORTB, LED_PIN);
        printf("LED on, uptime %lu ms\n", millis());
        DELAY_WaitMs(LED_DELAY_MS);

        PORT_ResetBits(MDR_PORTB, LED_PIN);
        printf("LED off, uptime %lu ms\n", millis());
        DELAY_WaitMs(LED_DELAY_MS);
    }
}

/* Настроить PB7 как цифровой выход. */
static void led_init(void)
{
    PORT_InitTypeDef gpio;

    RST_CLK_PCLKcmd(RST_CLK_PCLK_PORTB, ENABLE);
    PORT_ResetBits(MDR_PORTB, LED_PIN);
    PORT_StructInit(&gpio);
    gpio.PORT_Pin   = LED_PIN;
    gpio.PORT_OE    = PORT_OE_OUT;
    gpio.PORT_SPEED = PORT_SPEED_SLOW;
    gpio.PORT_MODE  = PORT_MODE_DIGITAL;
    PORT_Init(MDR_PORTB, &gpio);
}
