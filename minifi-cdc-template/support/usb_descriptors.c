#include "tusb.h"

/* У COM-порта шаблона свои USB-идентификаторы. */
#define USB_VID 0xCAFE
#define USB_PID 0x4009

static const tusb_desc_device_t device = {
    .bLength = sizeof(tusb_desc_device_t),
    .bDescriptorType = TUSB_DESC_DEVICE,
    .bcdUSB = 0x0200,
    .bDeviceClass = TUSB_CLASS_MISC,
    .bDeviceSubClass = MISC_SUBCLASS_COMMON,
    .bDeviceProtocol = MISC_PROTOCOL_IAD,
    .bMaxPacketSize0 = CFG_TUD_ENDPOINT0_SIZE,
    .idVendor = USB_VID,
    .idProduct = USB_PID,
    .bcdDevice = 0x0100,
    .iManufacturer = 1,
    .iProduct = 2,
    .bNumConfigurations = 1,
};

enum { CONFIG_LEN = TUD_CONFIG_DESC_LEN + TUD_CDC_DESC_LEN };

static const uint8_t configuration[] = {
    TUD_CONFIG_DESCRIPTOR(1, 2, 0, CONFIG_LEN, 0x00, 100),
    /* Контроллер MDR использует разные номера конечных точек для IN и OUT. */
    TUD_CDC_DESCRIPTOR(0, 0, 0x81, 16, 0x02, 0x83, CFG_TUD_CDC_EP_BUFSIZE),
};

TU_VERIFY_STATIC(sizeof(configuration) == CONFIG_LEN, "Invalid CDC descriptor length");

uint8_t const *tud_descriptor_device_cb(void)
{
    return (const uint8_t *)&device;
}

uint8_t const *tud_descriptor_configuration_cb(uint8_t index)
{
    return index == 0 ? configuration : NULL;
}

uint16_t const *tud_descriptor_string_cb(uint8_t index, uint16_t langid)
{
    static uint16_t descriptor[1 + sizeof("MiniFI Debug Console") - 1];
    static const char *const strings[] = {NULL, "Milandr", "MiniFI Debug Console"};
    unsigned length = 0;

    if (index == 0) {
        descriptor[1] = 0x0409;
        length = 1;
    } else if (langid == 0x0409 && index < TU_ARRAY_SIZE(strings)) {
        const char *string = strings[index];
        while (*string) {
            descriptor[length + 1] = (uint8_t)*string++;
            ++length;
        }
    } else {
        return NULL;
    }
    descriptor[0] = (uint16_t)((TUSB_DESC_STRING << 8) | (2u + 2u * length));
    return descriptor;
}
