#ifndef BOOT_USB_REQUESTS_H
#define BOOT_USB_REQUESTS_H
/* Запрос WebDFU передаёт длину и CRC32 файла. По wValue выбираем, остаться ли в DFU. */
#define BOOT_REQ_SET_EXPECTED 0x40u
#define BOOT_EXPECTED_STAY    1u

/* Отменяем запуск приложения, если началась новая передача или произошла ошибка. */
void boot_cancel_leave(void);
#endif
