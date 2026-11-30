#ifndef BOOT_DFU_SESSION_H
#define BOOT_DFU_SESSION_H

#include "flash_writer.h"

/* Вызываем после передачи результата записи в TinyUSB. В режиме
 * «остаться в DFU» готовимся принять новый образ. true означает, что
 * приложение нужно запустить после подтверждения последнего GETSTATUS. */
static inline bool boot_dfu_complete_session(uint8_t status)
{
    if (status != FW_OK) return false;
#if BOOT_HOST_CRC
    const bool stay = fw_stay_after_write();
#else
    const bool stay = BOOT_DFU_STAY_AFTER_WRITE;
#endif
    if (stay) fw_begin();
    return !stay;
}

#endif
