#ifndef BOOT_FLASH_MAIN_H
#define BOOT_FLASH_MAIN_H
#include <stdbool.h>
#include <stdint.h>

/* Работаем с основной Flash. Вызывающий код проверяет адрес, отключает
 * прерывания и передаёт нулевые данные для стирания. Перед возвратом обновляем кэш. */
void boot_flash_apply(uint32_t address, uint32_t data, bool erase);
#endif
