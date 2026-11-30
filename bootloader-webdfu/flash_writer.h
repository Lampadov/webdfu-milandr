/* Запись и чтение приложения по блокам DFU. На плате используем flash_hw.c,
 * а в тестах - модель Flash. Назначение слов 7–9 описано в flash_writer.c. */
#ifndef __FLASH_WRITER_H
#define __FLASH_WRITER_H

#include <stdbool.h>
#include <stdint.h>
#include "boot_config.h"

/* Аппаратный уровень (адреса - абсолютные адреса Flash) */
void            flash_hw_erase_page(uint32_t addr);
void            flash_hw_program_word(uint32_t addr, uint32_t data);
/* На плате Flash доступна по адресу. В тестах чтение идёт из модели. */
#if defined(__CC_ARM)
static __forceinline const uint8_t *flash_hw_ptr(uint32_t addr) { return (const uint8_t *)addr; }
#elif defined(__arm__) || defined(__thumb__)
static inline const uint8_t *flash_hw_ptr(uint32_t addr) { return (const uint8_t *)addr; }
#else
const uint8_t *flash_hw_ptr(uint32_t addr);
#endif

/* Коды результата совпадают со стандартным полем DFU bStatus. */
#define FW_OK           0x00u
#define FW_ERR_WRITE    0x03u  /* errWRITE    */
#define FW_ERR_VERIFY   0x07u  /* errVERIFY   */
#define FW_ERR_ADDRESS  0x08u  /* errADDRESS  */
#define FW_ERR_NOTDONE  0x09u  /* errNOTDONE  */
#define FW_ERR_USB      0x0Cu
#define FW_ERR_FIRMWARE 0x0Au  /* errFIRMWARE: файл не похож на программу */

/* Начинаем запись заново с блока 0 и сбрасываем ошибку. */
void     fw_begin(void);
/* В WebDFU браузер может передать ожидаемые длину и CRC32 файла. */
#if BOOT_HOST_CRC
void     fw_set_expected(uint32_t length, uint32_t crc32, bool stay);
bool     fw_stay_after_write(void);
#endif
/* Принимаем последовательные блоки с номера 0, до 4 КиБ каждый. */
uint8_t  fw_block(uint16_t block, const uint8_t *data, uint32_t len);
/* Проверяем образ и пишем длину, CRC и исходный Reset_Handler в этом порядке. */
uint8_t  fw_finish(void);
/* Первая ошибка запоминается до fw_begin(). */
uint8_t  fw_fail(uint8_t error);
uint16_t fw_next_block(void);

/* Читаем подтверждённый BIN. Его можно снова записать по BOOT_APP_BASE. */
uint16_t fw_read_block(uint16_t block, uint8_t *data, uint16_t length);
/* Возвращаем исходный Reset_Handler или 0, если приложение не прошло проверку. */
uint32_t fw_app_entry(void);
/* Указатель стека программы */
#if defined(__CC_ARM)
/* MSP лежит в выровненном слове таблицы векторов. Читаем его прямо здесь. */
static __forceinline uint32_t fw_app_sp(void) { return *(const uint32_t *)BOOT_APP_BASE; }
#elif defined(__arm__) || defined(__thumb__)
static inline uint32_t fw_app_sp(void) { return *(const uint32_t *)BOOT_APP_BASE; }
#else
uint32_t fw_app_sp(void);
#endif

/* Проверка MSP и Thumb Reset. size должен лежать в [BOOT_HEADER_SIZE, BOOT_APP_SIZE]. */
bool fw_vectors_valid(uint32_t sp, uint32_t reset, uint32_t size);

#endif /* __FLASH_WRITER_H */
