#ifndef MINIFI_CDC_BOARD_H
#define MINIFI_CDC_BOARD_H

/* Вызвать один раз в начале main(). */
void board_init(void);
unsigned long millis(void);  /* Миллисекунды с запуска. */

#endif
