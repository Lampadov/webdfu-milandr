/* Дескрипторы описывают устройство и его интерфейсы. Через Microsoft OS 1.0
 * Windows подключает WinUSB к интерфейсу DFU.
 * Основа - примеры TinyUSB (MIT), copyright 2019 Ha Thach. */
#include "tusb.h"
#include "flash_writer.h"
#include "usb_requests.h"

#define MS_VENDOR_CODE     0x03
#define MS_REQ_COMPAT_ID   4
#define MS_REQ_PROPERTIES  5

static tusb_desc_device_t const desc_device = {
    .bLength            = sizeof(tusb_desc_device_t),
    .bDescriptorType    = TUSB_DESC_DEVICE,
    .bcdUSB             = 0x0200,
    .bDeviceClass       = 0x00,
    .bDeviceSubClass    = 0x00,
    .bDeviceProtocol    = 0x00,
    .bMaxPacketSize0    = CFG_TUD_ENDPOINT0_SIZE,
    .idVendor           = BOOT_USB_VID,
    .idProduct          = BOOT_USB_PID,
    .bcdDevice          = CFG_TUD_MSC ? 0x0101 : 0x0100,
    .iManufacturer      = 0x01,
    .iProduct           = 0x02,
    .iSerialNumber      = 0x03,
    .bNumConfigurations = 0x01
};

uint8_t const *tud_descriptor_device_cb(void) {
  return (uint8_t const *) &desc_device;
}

/* DFU принимает запись и сам отсоединяется при DFU_DETACH. */
#define DFU_ATTRS (DFU_ATTR_CAN_DOWNLOAD | DFU_ATTR_CAN_UPLOAD | DFU_ATTR_WILL_DETACH | \
                   (BOOT_DFU_CAN_STAY ? DFU_ATTR_MANIFESTATION_TOLERANT : 0))
enum { STRID_DFU = 4, STRID_MSC };
enum { ITF_NUM_MSC = 0, ITF_NUM_DFU = CFG_TUD_MSC, ITF_NUM_TOTAL };

#define EPNUM_MSC_OUT     0x01   // EP1 OUT
#define EPNUM_MSC_IN      0x82   // EP2 IN (у контроллера точки однонаправленные)

#define CONFIG_TOTAL_LEN  (TUD_CONFIG_DESC_LEN + CFG_TUD_MSC * TUD_MSC_DESC_LEN + TUD_DFU_DESC_LEN(1))

static uint8_t const desc_configuration[] = {
    TUD_CONFIG_DESCRIPTOR(1, ITF_NUM_TOTAL, 0, CONFIG_TOTAL_LEN, 0x00, 100),
#if CFG_TUD_MSC
    TUD_MSC_DESCRIPTOR(ITF_NUM_MSC, STRID_MSC, EPNUM_MSC_OUT, EPNUM_MSC_IN, 64),
#endif
    /* Интерфейс DFU: 1 alternate, имя, тайм-аут, блок 4 КиБ. */
    TUD_DFU_DESCRIPTOR(ITF_NUM_DFU, 1, STRID_DFU, DFU_ATTRS, 1000, CFG_TUD_DFU_XFER_BUFSIZE),
};

uint8_t const *tud_descriptor_configuration_cb(uint8_t index) {
  return index == 0 ? desc_configuration : NULL;
}

/* В Extended Compat ID указываем WINUSB для интерфейса DFU.
 * Ответ хранится в статическом буфере, пока EP0 отдаёт его пакетами. */
static uint32_t desc_ms_compat_id[10];

static void make_ms_compat_id(void)
{
    desc_ms_compat_id[0] = sizeof desc_ms_compat_id;
    desc_ms_compat_id[1] = (MS_REQ_COMPAT_ID << 16) | 0x0100u;
    desc_ms_compat_id[2] = 1;
    desc_ms_compat_id[4] = (('I' << 24) | ('W' << 16) | (1u << 8)) | ITF_NUM_DFU;
    desc_ms_compat_id[5] = ('B' << 24) | ('S' << 16) | ('U' << 8) | 'N';
}

/* Extended Properties передаёт Windows свойство DeviceInterfaceGUID.
 * Собираем 142 байта ответа в UTF-16LE в статическом буфере.
 * TinyUSB использует этот буфер до окончания передачи по EP0. */
static union {
    uint8_t bytes[142];
    uint16_t words[71];
} ms_properties;

/* Копируем символы ASCII в UTF-16LE. Конечный ноль уже есть в буфере. */
static __attribute__((noinline)) size_t copy_utf16_ascii(uint16_t *dst, const char *src)
{
    size_t count = 0;
    while (*src) {
        dst[count++] = (uint8_t)*src++;
    }
    return count;
}

/* Смещения взяты из формата Extended Properties 1.0. */
static void make_ms_properties(void)
{
    /* Младшие байты 16-битных слов в порядке передачи. */
    static const uint8_t properties[] =
        "\x8e\0" /* dwLength = 142 */
        "\0\x05\x01" /* Версию заполним ниже. Здесь индекс и число свойств. */
        "\x84\0\x01\0\x28" /* Размер свойства, тип и длина имени. */
        "DeviceInterfaceGUID\0"
        "\x4e\0" /* Длина значения. */
        "{E1B5C7A2-3F1D-4B8A-9C6E-0D2F4A7B9E31}";
    TU_VERIFY_STATIC(sizeof properties == TU_ARRAY_SIZE(ms_properties.words), "Incorrect MS OS descriptor size");
    for (unsigned i = 0; i < sizeof properties; ++i)
        ms_properties.words[i] = properties[i];
    ms_properties.words[2] = 0x0100; /* bcdVersion */
}

TU_VERIFY_STATIC(sizeof(desc_ms_compat_id) == 40, "Incorrect size");

/* Здесь отвечаем на запросы WinUSB и принимаем длину и CRC файла от WebDFU. */
bool tud_vendor_control_xfer_cb(uint8_t rhport, uint8_t stage, tusb_control_request_t const *request) {
#if BOOT_HOST_CRC
  static uint8_t exp_buf[8];
  if (request->bmRequestType == 0x41 && request->bRequest == BOOT_REQ_SET_EXPECTED &&
      request->wIndex == ITF_NUM_DFU && request->wValue <= BOOT_EXPECTED_STAY &&
      request->wLength == sizeof(exp_buf)) {
    if (stage == CONTROL_STAGE_SETUP) {
      return tud_control_xfer(rhport, request, exp_buf, sizeof(exp_buf));
    }
    if (stage == CONTROL_STAGE_DATA) {
      fw_set_expected(tu_le32toh(tu_unaligned_read32(exp_buf)),
                      tu_le32toh(tu_unaligned_read32(exp_buf + 4)),
                      request->wValue == BOOT_EXPECTED_STAY);
    }
    return true;
  }
#endif
  if (stage != CONTROL_STAGE_SETUP) return true;
  if ((request->bmRequestType & 0xFEu) != 0xC0u || request->bRequest != MS_VENDOR_CODE) return false;
  if (request->wIndex == MS_REQ_COMPAT_ID) {
    make_ms_compat_id();
    return tud_control_xfer(rhport, request, desc_ms_compat_id, sizeof desc_ms_compat_id);
  }
  if (request->wIndex == MS_REQ_PROPERTIES) {
    make_ms_properties();
    return tud_control_xfer(rhport, request, ms_properties.bytes, sizeof ms_properties.bytes);
  }
  return false;
}

/* Из строки 0xEE Windows узнаёт код запроса 0x03 для дескрипторов Microsoft. */
#define STRID_MS_OS  0xEE

#define USB_MANUFACTURER "Milandr"
#if CFG_TUD_MSC
#define USB_PRODUCT "Milandr WebDFU"
#define USB_DFU_TARGET "WebDFU Updater"
#define USB_MSC_NAME "WebDFU Files"
#define USB_SERIAL "WEBDFU-K1986VE9x"
#else
#define USB_PRODUCT "Milandr DFU"
#define USB_DFU_TARGET "DFU Updater"
#define USB_SERIAL "DFU-K1986VE9x"
#endif

/* Строки лежат в одном массиве Flash; string_offsets указывает начала. */
static const char usb_strings[] =
    USB_MANUFACTURER "\0" USB_PRODUCT "\0" USB_SERIAL "\0" USB_DFU_TARGET
#if CFG_TUD_MSC
    "\0" USB_MSC_NAME
#endif
    ;

static const uint8_t string_offsets[] = {
    0, 0, sizeof USB_MANUFACTURER, sizeof USB_MANUFACTURER + sizeof USB_PRODUCT,
    sizeof USB_MANUFACTURER + sizeof USB_PRODUCT + sizeof USB_SERIAL,
#if CFG_TUD_MSC
    sizeof USB_MANUFACTURER + sizeof USB_PRODUCT + sizeof USB_SERIAL + sizeof USB_DFU_TARGET,
#endif
};

static uint16_t _desc_str[32 + 1];
TU_VERIFY_STATIC(sizeof USB_MANUFACTURER <= TU_ARRAY_SIZE(_desc_str) &&
                 sizeof USB_PRODUCT <= TU_ARRAY_SIZE(_desc_str) &&
                 sizeof USB_SERIAL <= TU_ARRAY_SIZE(_desc_str) &&
                 sizeof USB_DFU_TARGET <= TU_ARRAY_SIZE(_desc_str),
                 "USB string too long");
#if CFG_TUD_MSC
TU_VERIFY_STATIC(sizeof USB_MSC_NAME <= TU_ARRAY_SIZE(_desc_str), "MSC string too long");
#endif

uint16_t const *tud_descriptor_string_cb(uint8_t index, uint16_t langid) {
  (void) langid;
  size_t chr_count;

  if (index == 0) {
    _desc_str[1] = 0x0409;
    chr_count = 1;
  } else if (index == STRID_MS_OS) {
    static const char signature[] = {'M', 'S', 'F', 'T', '1', '0', '0', MS_VENDOR_CODE, 0};
    chr_count = copy_utf16_ascii(_desc_str + 1, signature);
  } else {
    if (index >= sizeof string_offsets) return NULL;
    chr_count = copy_utf16_ascii(_desc_str + 1, usb_strings + string_offsets[index]);
  }
  _desc_str[0] = (uint16_t) ((TUSB_DESC_STRING << 8) | (2 * chr_count + 2));
  return _desc_str;
}
