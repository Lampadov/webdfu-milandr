#ifndef DISK_IMAGE_H_
#define DISK_IMAGE_H_

#include <stdint.h>

/* В disk_image.c храним только нужные участки образа FAT12.
 * Промежутки между ними при чтении заполняем нулями. */
typedef struct {
    uint32_t       offset;    // смещение участка от начала диска, байт
    uint32_t       size;      // размер участка, байт
    const uint8_t* data;
} disk_extent_t;

extern const uint32_t      disk_image_blocks;   // размер диска в секторах по 512 байт
extern const disk_extent_t disk_extents[];
extern const uint32_t      disk_extent_count;

#endif
