/*
 * The MIT License (MIT)
 *
 * Copyright (c) 2019 Ha Thach (tinyusb.org)
 *
 * Permission is hereby granted, free of charge, to any person obtaining a copy
 * of this software and associated documentation files (the "Software"), to deal
 * in the Software without restriction, including without limitation the rights
 * to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
 * copies of the Software, and to permit persons to whom the Software is
 * furnished to do so, subject to the following conditions:
 *
 * The above copyright notice and this permission notice shall be included in
 * all copies or substantial portions of the Software.
 *
 * THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
 * IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
 * FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
 * AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
 * LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
 * OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN
 * THE SOFTWARE.
 *
 */

#include <string.h>

#include "tusb.h"

/* Образ диска с index.htm и README.TXT собирает tools/make_disk.py.
 * Храним его во Flash и отдаём хосту только на чтение. */

enum { DISK_BLOCK_SIZE = 512 };

#include "disk_image.h"

static bool ejected;

//--------------------------------------------------------------------+
// Обратные вызовы MSC
//--------------------------------------------------------------------+
uint32_t tud_msc_inquiry2_cb(uint8_t lun, scsi_inquiry_resp_t* inquiry_resp, uint32_t bufsize)
{
  (void)lun; (void)bufsize;
  /* SCSI INQUIRY uses fixed-width ASCII fields padded with spaces. */
  memcpy(inquiry_resp->vendor_id, "Milandr ", 8);
  memcpy(inquiry_resp->product_id, "WebDFU Files    ", 16);
  memcpy(inquiry_resp->product_rev, "1.1 ", 4);
  return sizeof(scsi_inquiry_resp_t);
}

// Диск готов, пока его не извлекли
bool tud_msc_test_unit_ready_cb(uint8_t lun)
{
  if (ejected) {
    return tud_msc_set_sense(lun, SCSI_SENSE_NOT_READY, 0x3a, 0x00);   // носитель не найден
  }
  return true;
}

void tud_msc_capacity_cb(uint8_t lun, uint32_t* block_count, uint16_t* block_size)
{
  (void)lun;
  *block_count = disk_image_blocks;
  *block_size  = DISK_BLOCK_SIZE;
}

bool tud_msc_start_stop_cb(uint8_t lun, uint8_t power_condition, bool start, bool load_eject)
{
  (void)lun; (void)power_condition;
  if (load_eject) ejected = !start;          // "Безопасное извлечение"
  return true;
}

int32_t tud_msc_read10_cb(uint8_t lun, uint32_t lba, uint32_t offset, void* buffer, uint32_t bufsize)
{
  (void)lun;
  if (lba >= disk_image_blocks || offset >= DISK_BLOCK_SIZE ||
      bufsize > (disk_image_blocks - lba) * DISK_BLOCK_SIZE - offset) return -1;
  uint32_t start = lba * DISK_BLOCK_SIZE + offset;
  uint32_t end   = start + bufsize;
  if (end > disk_image_blocks * DISK_BLOCK_SIZE) return -1;

  // Образ разреженный: сначала нули, затем поверх - участки, попавшие в запрошенный диапазон
  memset(buffer, 0, bufsize);
  for (uint32_t i = 0; i < disk_extent_count; i++) {
    const disk_extent_t* e = &disk_extents[i];
    uint32_t from = e->offset > start ? e->offset : start;
    uint32_t to   = (e->offset + e->size) < end ? (e->offset + e->size) : end;
    if (from < to) {
      memcpy((uint8_t*)buffer + (from - start), e->data + (from - e->offset), to - from);
    }
  }
  return (int32_t)bufsize;
}

// Диск защищён от записи: Windows показывает его как заблокированный
bool tud_msc_is_writable_cb(uint8_t lun)
{
  (void)lun;
  return false;
}

int32_t tud_msc_write10_cb(uint8_t lun, uint32_t lba, uint32_t offset, uint8_t* buffer, uint32_t bufsize)
{
  (void)lun; (void)lba; (void)offset; (void)buffer; (void)bufsize;
  tud_msc_set_sense(lun, SCSI_SENSE_DATA_PROTECT, 0x27, 0x00);   // запись запрещена
  return -1;
}

// Остальные SCSI-команды не поддерживаются
int32_t tud_msc_scsi_cb(uint8_t lun, uint8_t const scsi_cmd[16], void* buffer, uint16_t bufsize)
{
  (void)scsi_cmd; (void)buffer; (void)bufsize;
  tud_msc_set_sense(lun, SCSI_SENSE_ILLEGAL_REQUEST, 0x20, 0x00);   // неверная команда
  return -1;
}
