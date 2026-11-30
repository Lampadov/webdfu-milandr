#include <stdio.h>

#include "usb_console.h"

#if defined(__ARMCC_VERSION)
/* MicroLIB отправляет printf в USB и при работе без отладчика. */
__asm(".global __use_no_semihosting");

/* В Arm Compiler 6 тип FILE уже определён в stdio.h. */
FILE __stdout;

int fputc(int ch, FILE *stream)
{
    (void)stream;
    usb_console_putc((char)ch);
    return (unsigned char)ch;
}

void _ttywrch(int ch)
{
    usb_console_putc((char)ch);
}

void _sys_exit(int status)
{
    (void)status;
    for (;;) {}
}
#else
/* Перенаправление printf в сборке GNU с newlib, включая тестовую сборку. */
int _isatty(int handle)
{
    return handle == 1 || handle == 2;
}

int _write(int handle, const char *data, int length)
{
    (void)handle;
    for (int i = 0; i < length; ++i)
        usb_console_putc(data[i]);
    return length;
}
#endif
