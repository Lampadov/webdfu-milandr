#include "K1986VE9xI.h"
#include "tusb.h"

#include "usb_console.h"

#define TX_CAPACITY 1024u
#define TX_MASK (TX_CAPACITY - 1u)

static uint8_t tx[TX_CAPACITY];
static volatile uint16_t head, tail;
static bool previous_cr;

void usb_console_init(void)
{
    const tusb_rhport_init_t usb = { .role = TUSB_ROLE_DEVICE, .speed = TUSB_SPEED_FULL };
    tud_rhport_init(0, &usb);
}

void usb_console_putc(char ch)
{
    const uint32_t primask = __get_PRIMASK();
    __disable_irq();

    const bool add_cr = ch == '\n' && !previous_cr;
    uint16_t write_at = head;
    const unsigned room = ((unsigned)tail - write_at - 1u) & TX_MASK;
    if (room >= (add_cr ? 2u : 1u)) {
        if (add_cr) {
            tx[write_at] = '\r';
            write_at = (write_at + 1u) & TX_MASK;
        }
        tx[write_at] = (uint8_t)ch;
        head = (write_at + 1u) & TX_MASK;
        previous_cr = ch == '\r';
    }

    __set_PRIMASK(primask);
}

void usb_console_poll(void)
{
    tud_task_ext(0, true);

    if (!tud_cdc_connected())
        return;

    const uint16_t read_at = tail;
    unsigned count = ((unsigned)head - read_at) & TX_MASK;
    const unsigned contiguous = TX_CAPACITY - read_at;
    if (count > contiguous)
        count = contiguous;
    if (count > CFG_TUD_CDC_EP_BUFSIZE)
        count = CFG_TUD_CDC_EP_BUFSIZE;

    if (count)
        tail = (read_at + tud_cdc_write(tx + read_at, count)) & TX_MASK;
    tud_cdc_write_flush();
}

/* COM-порт нужен для вывода printf. Входящие байты читаем и отбрасываем. */
void tud_cdc_rx_cb(uint8_t interface)
{
    tud_cdc_n_read_flush(interface);
}

/* Снимаем STALL с EP0 после подтверждённой отправки, как в WebDFU. */
#if defined(__ARMCC_VERSION)
#include <MDR32FxQI_usb.h>
extern void $Super$$USB_IRQHandler(void);
void $Sub$$USB_IRQHandler(void)
{
    const uint32_t irq_status = MDR_USB->SIS;
    const uint32_t ep0_ctrl = MDR_USB->USB_SEP[0].CTRL;
    const bool ep0_stall_sent =
        (irq_status & USB_SIS_SCTDONE_Set) &&
        (ep0_ctrl & USB_SEPx_CTRL_EPSSTALL_Reply) &&
        !(ep0_ctrl & USB_SEPx_CTRL_EPRDY_Ready) &&
        (MDR_USB->USB_SEP[0].STS & USB_SEPx_STS_SCSTALLSENT_Set);

    $Super$$USB_IRQHandler();

    if (ep0_stall_sent &&
        (MDR_USB->USB_SEP[0].CTRL & USB_SEPx_CTRL_EPSSTALL_Reply)) {
        MDR_USB->USB_SEP[0].CTRL &=
            ~(uint32_t)USB_SEPx_CTRL_EPSSTALL_Reply;
    }
}
#endif
