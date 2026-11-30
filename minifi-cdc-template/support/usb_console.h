#ifndef MINIFI_CDC_USB_CONSOLE_H
#define MINIFI_CDC_USB_CONSOLE_H

void usb_console_init(void);
void usb_console_poll(void);
void usb_console_putc(char ch);

#endif
