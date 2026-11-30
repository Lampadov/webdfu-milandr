/* При первичной прошивке программатор пишет эту таблицу в начало Flash
 * вместе с загрузчиком. После сброса ядро берёт отсюда стек и адрес входа
 * в загрузчик. Слово 7 стёрто, пока приложение не записано. При обновлении
 * на это место ляжет таблица приложения с заменённым вектором сброса. */
#include <stdint.h>
#include "boot_config.h"

extern void Reset_Handler(void);

#if defined(__ARMCC_VERSION)
  #define STUB_SECTION __attribute__((section("BOOT_STUB"), used))
#else
  #define STUB_SECTION __attribute__((section(".boot_stub"), used))
#endif

STUB_SECTION const uint32_t boot_stub[8] =
{
    BOOT_RAM_END,               /* Слово 0 хранит адрес стека. */
    (uint32_t)Reset_Handler,    /* Слово 1 ведёт в загрузчик. */
    0, 0, 0, 0, 0,
    BOOT_NO_APP                 /* Слово 7 показывает, что приложения пока нет. */
};
