/* Приложение собирается с 0x08000000. Загрузчик занимает последние страницы Flash.
 * Если питание пропадёт, пока первая страница стёрта и слова 0 и 1 ещё
 * не восстановлены, для запуска может понадобиться программатор через SWD. */
#ifndef __BOOT_CONFIG_H
#define __BOOT_CONFIG_H

#define BOOT_FLASH_BASE    0x08000000u
#define BOOT_FLASH_END     0x08020000u
#define BOOT_PAGE_SIZE     0x1000u            /* Одна страница Flash занимает 4 КиБ. */

#define BOOT_APP_BASE      BOOT_FLASH_BASE    /* программа пользователя */
#define BOOT_LOADER_BASE   0x0801E000u        /* загрузчик */
#define BOOT_APP_END       BOOT_LOADER_BASE
#define BOOT_APP_SIZE      (BOOT_APP_END - BOOT_APP_BASE)

#define BOOT_RAM_BASE      0x20000000u
#define BOOT_RAM_END       0x20008000u

/* Ячейки таблицы векторов программы (номер слова) */
#define BOOT_VEC_SP        0
#define BOOT_VEC_RESET     1
#define BOOT_VEC_SAVED     7                  /* сюда переносится исходный вектор сброса */
#define BOOT_VEC_CRC       8                  /* CRC записанного образа с учётом исходного Reset_Handler. */
#define BOOT_VEC_LENGTH    9                  /* Проверенная длина приложения в байтах. */
/* Размер первых десяти слов. Полная таблица векторов длиннее. */
#define BOOT_HEADER_SIZE   40u
#define BOOT_HOST_CRC      0
/* Поставьте 1, чтобы после записи из dfu-util оставаться в DFU.
 * Страница WebDFU может выбрать, что сделать после одной записи. */
#ifndef BOOT_DFU_STAY_AFTER_WRITE
#define BOOT_DFU_STAY_AFTER_WRITE 0
#endif
#define BOOT_DFU_CAN_STAY (BOOT_HOST_CRC || BOOT_DFU_STAY_AFTER_WRITE)
#define BOOT_DFU_CAN_AUTO_START (BOOT_HOST_CRC || !BOOT_DFU_STAY_AFTER_WRITE)



#define BOOT_NO_APP        0xFFFFFFFFu        /* в ячейке 7: программы нет */

/* RESET сохраняет содержимое этого регистра. */
#define BOOT_BKP_REG            (MDR_BKP->REG_00)
#define BOOT_BKP_DOUBLE_RESET   0xB007D0B1u   /* "был сброс, ждём второго" */
#define BOOT_BKP_STAY_IN_DFU    0xB007DF00u   /* остаться в загрузчике (можно ставить из своей программы) */
#define BOOT_BKP_RUN_APP        0xB007A990u   /* сразу запустить программу (после записи) */

/* К1986ВЕ92FI-Mini: SB1 замыкает PB6 на GND.
 * На другой плате задайте BOOT_DFU_BUTTON_ENABLED=0 или укажите свой вход. */
#ifndef BOOT_DFU_BUTTON_ENABLED
#define BOOT_DFU_BUTTON_ENABLED 1
#endif
#define BOOT_DFU_BUTTON_PORT    MDR_PORTB
#define BOOT_DFU_BUTTON_PIN     6u
#define BOOT_DFU_BUTTON_PCLK    RST_CLK_PCLK_PORTB

/* К1986ВЕ92FI-Mini: USR на PB7, высокий уровень зажигает LED. */
#ifndef BOOT_STATUS_LED_ENABLED
#define BOOT_STATUS_LED_ENABLED 1
#endif
#define BOOT_STATUS_LED_PORT    MDR_PORTB
#define BOOT_STATUS_LED_PIN     7u
#define BOOT_STATUS_LED_PCLK    RST_CLK_PCLK_PORTB
#define BOOT_STATUS_LED_ACTIVE  1u

#if BOOT_STATUS_LED_ENABLED && (BOOT_STATUS_LED_PIN > 15u || BOOT_STATUS_LED_ACTIVE > 1u)
#error "Invalid DFU status LED pin or active level"
#endif

/* Второй RESET в это время оставляет плату в DFU. */
#define BOOT_DOUBLE_RESET_MS    500u

#define BOOT_USB_VID       0xCAFE
#define BOOT_USB_PID       0x7778

/* Один блок DFU занимает одну страницу Flash. */
#define BOOT_DFU_XFER_SIZE BOOT_PAGE_SIZE

/* Проверяем границы Flash, размер блока DFU и место под служебные слова. */
#if (BOOT_APP_BASE != BOOT_FLASH_BASE) || (BOOT_APP_END != BOOT_LOADER_BASE) || \
    (BOOT_FLASH_END != 0x08020000u) || (BOOT_PAGE_SIZE != 0x1000u) || \
    (BOOT_DFU_XFER_SIZE != BOOT_PAGE_SIZE) || \
    (BOOT_APP_SIZE % BOOT_PAGE_SIZE != 0u) || \
    ((BOOT_FLASH_END - BOOT_LOADER_BASE) % BOOT_PAGE_SIZE != 0u) || \
    (BOOT_HEADER_SIZE != (BOOT_VEC_LENGTH + 1u) * 4u)
#error "Inconsistent flash geometry / DFU page size / reserved vector header"
#endif

#endif /* __BOOT_CONFIG_H */
