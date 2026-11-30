/* В очереди лежат копии dcd_event_t. На ARM каждое событие занимает
 * 12 байт. Порядок доступа к очереди описан в main.c. */
#include "tusb.h"

/* В тестах на ПК указатели могут быть 64-битными, поэтому структура больше. */
#if UINTPTR_MAX == UINT32_MAX
#define EVENT_SIZE(q) 12u
#else
#define EVENT_SIZE(q) ((q)->item_size)
#endif

/* После 16-го события маска 15 возвращает индекс к началу очереди. */
enum { USB_QUEUE_CAPACITY = 16u, USB_QUEUE_MASK = USB_QUEUE_CAPACITY - 1u };

__attribute__((noinline)) bool osal_queue_send(osal_queue_t q, const void *item, bool in_isr)
{
    (void)in_isr; /* Доступ к очереди уже защищён, см. main.c. */
    if (q->count >= USB_QUEUE_CAPACITY) {
        boot_usb_queue_overflow();
        return false;
    }
    memcpy(q->buffer + q->write * EVENT_SIZE(q), item, EVENT_SIZE(q));
    q->write = (q->write + 1u) & USB_QUEUE_MASK;
    q->count++;
    return true;
}

bool osal_queue_receive(osal_queue_t q, void *item, uint32_t ms)
{
    (void)ms;
    if (q->count == 0) return false;
    memcpy(item, q->buffer + q->read * q->item_size, q->item_size);
    q->read = (q->read + 1u) & USB_QUEUE_MASK;
    q->count--;
    boot_usb_event_dequeued(item);
    return true;
}
