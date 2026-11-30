/* Проверяем запросы хоста на входе в TinyUSB. В Keil вызов перенаправляет
 * линкер через $Sub$$ и $Super$$. В сборке GNU порт вызывает фильтр по имени. */
#include "tusb.h"
#include "device/dcd.h"
#include "flash_writer.h"
#include "usb_requests.h"

/* После отправки STALL контроллер оставляет EPSSTALL включённым.
 * В WebDFU флаг SCTDONE может относиться и к MSC, поэтому до штатного IRQ
 * проверяем также EPRDY у EP0. Снимаем EPSSTALL, только если EP0
 * отправила STALL. */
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

#if defined(__ARMCC_VERSION)
extern void $Super$$dcd_event_handler(const dcd_event_t *, bool);
#define FILTER_EVENT $Sub$$dcd_event_handler
#define PASS_EVENT $Super$$dcd_event_handler
#else
#define FILTER_EVENT boot_usb_event_filter
#define PASS_EVENT dcd_event_handler
#endif

/* WebDFU: MSC=0, DFU=1. DFU-only: DFU=0. */
#define DFU_ITF ((uint16_t)CFG_TUD_MSC)

/* Ключ = bmRequestType (младший байт) + bRequest (старший байт). */
#define REQUEST_KEY(type, request) ((uint16_t)((type) | ((request) << 8)))

/*
 * Контроль управляющей передачи EP0 OUT:
 *   IDLE (0)     - нет ожидаемых OUT-данных;
 *   ADDRESS (1)  - особая status-стадия SET_ADDRESS;
 *   STATUS (2)   - ожидаем пустую status-стадию;
 *   STATUS + N   - осталось принять N байт данных OUT.
 */
enum { EP0_OUT_IDLE, EP0_OUT_ADDRESS, EP0_OUT_STATUS };
static uint16_t s_ep0_out_state;

/* Таблица разрешённых SETUP-запросов. Сверяем тип, направление, адресат,
 * длину, wValue и wIndex, прежде чем передать запрос в TinyUSB. */
static int setup_request_allowed(const tusb_control_request_t *r)
{
    /* ANY - произвольная длина (или wValue) для конкретного запроса. */
    enum { ANY = 255 };
    /* bmRequestType: 0x80 - device IN; 0x81 - interface IN;
     * 0x82 - endpoint IN; 0x21/0xA1 - DFU class OUT/IN. */
    static const struct {
        uint16_t key;       /* направление + тип + код запроса */
        uint8_t length;     /* допустимая длина, либо ANY */
        uint8_t max_value;  /* верхняя граница wValue, либо ANY */
    } rules[] = {
        {REQUEST_KEY(0x80, TUSB_REQ_GET_STATUS), 2, 0},
        {REQUEST_KEY(0x81, TUSB_REQ_GET_STATUS), 2, 0},
        {REQUEST_KEY(0x82, TUSB_REQ_GET_STATUS), 2, 0},
        {REQUEST_KEY(0x02, TUSB_REQ_CLEAR_FEATURE), 0, 0},
        {REQUEST_KEY(0x02, TUSB_REQ_SET_FEATURE), 0, 0},
        {REQUEST_KEY(0x00, TUSB_REQ_SET_ADDRESS), 0, 127},
        {REQUEST_KEY(0x80, TUSB_REQ_GET_DESCRIPTOR), ANY, ANY},
        {REQUEST_KEY(0x80, TUSB_REQ_GET_CONFIGURATION), 1, 0},
        {REQUEST_KEY(0x00, TUSB_REQ_SET_CONFIGURATION), 0, 1},
        {REQUEST_KEY(0x81, TUSB_REQ_GET_INTERFACE), 1, 0},
        {REQUEST_KEY(0x01, TUSB_REQ_SET_INTERFACE), 0, 0},
        {REQUEST_KEY(0x21, DFU_REQUEST_DETACH), 0, ANY},
        {REQUEST_KEY(0xA1, DFU_REQUEST_GETSTATUS), 6, 0},
        {REQUEST_KEY(0xA1, DFU_REQUEST_GETSTATE), 1, 0},
        {REQUEST_KEY(0x21, DFU_REQUEST_CLRSTATUS), 0, 0},
        {REQUEST_KEY(0x21, DFU_REQUEST_ABORT), 0, 0},
#if BOOT_HOST_CRC
        {REQUEST_KEY(0x41, BOOT_REQ_SET_EXPECTED), 8, BOOT_EXPECTED_STAY},
#endif
    };
    const uint16_t index = r->wIndex;
    const uint16_t key = tu_le16toh(tu_unaligned_read16(r));
    const uint8_t type = key, request = key >> 8;
    /* Microsoft OS 1.0: WinUSB запрашивает Compat ID и Properties. */
    if (type == 0xc0 || type == 0xc1)
        return request == 3 && (index == 4 || index == 5);
#if !CFG_TUD_MSC
    /* Только один DFU-интерфейс (номер 0) и управляющая точка EP0. */
    if (index && !(type == 0x80 && request == TUSB_REQ_GET_DESCRIPTOR) &&
        !(index == 0x80 && (type & 0x7fu) == 2)) return false;
#else
    /* В составном устройстве разрешены DFU=1, MSC=0 и точки EP0/EP1/EP2. */
    if ((type & 0x7fu) == 2) {
        if (index != 0 && index != 0x80 && index != 0x01 && index != 0x82)
            return false;
    } else if ((type & 0x1fu) == 1) {
        if (index == 0 && (type & 0x60u) == 0x20u)
            return !r->wValue && ((type == 0xa1 && request == MSC_REQ_GET_MAX_LUN && r->wLength == 1) ||
                                 (type == 0x21 && request == MSC_REQ_RESET && r->wLength == 0));
        if (index > DFU_ITF || ((type & 0x60u) && index != DFU_ITF)) return false;
    } else if (index && !(type == 0x80 && request == TUSB_REQ_GET_DESCRIPTOR)) {
        return false;
    }
#endif
    const uint16_t n = r->wLength, value = r->wValue;
    if (key == REQUEST_KEY(0xa1, DFU_REQUEST_UPLOAD))
        return n == BOOT_DFU_XFER_SIZE;
    /* DNLOAD принимает до одной страницы Flash. Номер блока сверяем с ожидаемым. */
    if (type == 0x21 && request == DFU_REQUEST_DNLOAD)
        return n <= BOOT_DFU_XFER_SIZE &&
               (n ? value < BOOT_APP_SIZE / BOOT_PAGE_SIZE : value == fw_next_block());
    for (unsigned i = 0; i < sizeof rules / sizeof rules[0]; i++) {
        if (rules[i].key != key) continue;
        return (rules[i].length == ANY || rules[i].length == n) &&
               (rules[i].max_value == ANY || value <= rules[i].max_value);
    }
    return 0;
}
/* Эти SETUP-запросы отменяют текущую DFU-сессию. */
static bool request_resets_flash_writer(const tusb_control_request_t *r)
{
    if (r->wIndex != DFU_ITF) return false;
    switch (REQUEST_KEY(r->bmRequestType, r->bRequest)) {
        case REQUEST_KEY(1, TUSB_REQ_SET_INTERFACE):
        case REQUEST_KEY(0x21, DFU_REQUEST_ABORT):
        case REQUEST_KEY(0x21, DFU_REQUEST_CLRSTATUS):
            return true;
        default:
            return false;
    }
}
/* После ошибки останавливаем запись и отправляем STALL в обе стороны EP0. */
static void reject_usb_request(uint8_t rhport)
{
    boot_usb_queue_overflow();
    s_ep0_out_state = EP0_OUT_IDLE;
    dcd_edpt_stall(rhport, 0); dcd_edpt_stall(rhport, 0x80);
}
void FILTER_EVENT(const dcd_event_t *event, bool in_isr);


void FILTER_EVENT(const dcd_event_t *event, bool in_isr)
{
    switch (event->event_id) {
        case DCD_EVENT_BUS_RESET:
        case DCD_EVENT_UNPLUGGED:
            s_ep0_out_state = EP0_OUT_IDLE;
            /* Состояние записи сбросим при чтении события из очереди. */
            break;
        case DCD_EVENT_SETUP_RECEIVED: {
            const tusb_control_request_t *r = &event->setup_received;
            /* Новый SETUP отменяет предыдущую незавершённую передачу. */
            if (s_ep0_out_state != EP0_OUT_IDLE) boot_usb_queue_overflow();
            if (!setup_request_allowed(r)) { reject_usb_request(event->rhport); return; }
            if (request_resets_flash_writer(r) ||
                (r->bmRequestType == 0x21 && r->bRequest == DFU_REQUEST_DNLOAD))
                boot_cancel_leave();
            if (r->bmRequestType & 0x80u) s_ep0_out_state = EP0_OUT_IDLE;
            else if (r->bmRequestType == 0 && r->bRequest == TUSB_REQ_SET_ADDRESS)
                s_ep0_out_state = EP0_OUT_ADDRESS;
            else s_ep0_out_state = r->wLength + EP0_OUT_STATUS;
            break;
        }
        case DCD_EVENT_XFER_COMPLETE: {
            const uint8_t ep = event->xfer_complete.ep_addr;
            if (ep & 0x0fu) break;
            if (event->xfer_complete.result != XFER_RESULT_SUCCESS) {
                reject_usb_request(event->rhport);
                return;
            }
            if (s_ep0_out_state == EP0_OUT_IDLE) break;
            const uint32_t n = event->xfer_complete.len;
            if (ep == 0) {
                /* Короткий пакет OUT допустим только в конце передачи. */
                if (s_ep0_out_state <= EP0_OUT_STATUS || n > (uint32_t)(s_ep0_out_state - EP0_OUT_STATUS) ||
                    (n < CFG_TUD_ENDPOINT0_SIZE && n != (uint32_t)(s_ep0_out_state - EP0_OUT_STATUS))) {
                    reject_usb_request(event->rhport);
                    return;
                }
                s_ep0_out_state -= (uint16_t)n;
                break;
            }
            if (s_ep0_out_state == EP0_OUT_ADDRESS) {
                /* У SET_ADDRESS порт может вернуть старую длину. Стадия статуса пустая. */
                dcd_event_t status = *event;
                status.xfer_complete.len = 0;
                s_ep0_out_state = EP0_OUT_IDLE;
                PASS_EVENT(&status, in_isr);
                return;
            }
            if (s_ep0_out_state != EP0_OUT_STATUS || n) { reject_usb_request(event->rhport); return; }
            s_ep0_out_state = EP0_OUT_IDLE;
            break;
        }
        default:
            break;
    }
    PASS_EVENT(event, in_isr);
}

/* При потере события прерываем запись и отменяем запуск приложения. */
void boot_usb_queue_overflow(void)
{
    fw_fail(FW_ERR_USB);
    boot_cancel_leave();
}

/* Обрабатываем сброс USB в порядке очереди. Перед ним ещё может стоять
 * подтверждение GETSTATUS, которое завершает DNLOAD. */
void boot_usb_event_dequeued(const void *item)
{
    const dcd_event_t *event = item;
    if (event->event_id == DCD_EVENT_BUS_RESET || event->event_id == DCD_EVENT_UNPLUGGED) {
        fw_begin(); /* Запланированный запуск уже подтверждённого образа сохраняем. */
    } else if (event->event_id == DCD_EVENT_SETUP_RECEIVED) {
        const tusb_control_request_t *r = &event->setup_received;
        if (request_resets_flash_writer(r)) tud_dfu_abort_cb(0);
        else if (r->bmRequestType == 0 && r->bRequest == TUSB_REQ_SET_CONFIGURATION) fw_begin();
    }
}
