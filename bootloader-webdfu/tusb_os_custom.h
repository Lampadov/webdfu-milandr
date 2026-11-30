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
 * This file is part of the TinyUSB stack.
 */

/* Очередь TinyUSB для загрузчика без ОС. Храним события целиком.
 * В main.c вызов tud_task_ext() защищён от USB-прерываний. */
#ifndef BOOT_TUSB_OS_CUSTOM_H
#define BOOT_TUSB_OS_CUSTOM_H
#include <string.h>
#if CFG_TUSB_OS_HAS_SCHEDULER
#error "Bootloader OSAL requires IRQ-serialized main/USB execution, without a scheduler"
#endif

typedef void *osal_task_handle_t;
static inline osal_task_handle_t osal_task_get_current_handle(void) { return (void *)1; }
static inline uint32_t osal_time_millis(void) { return 0; } /* Как в порте MDR. */
static inline void osal_task_delay(uint32_t ms) { (void)ms; }

/* Пустые блокировки работают, пока к очереди обращаются только main()
 * и USB IRQ по очереди. Для RTOS или ещё одного источника событий нужна защита. */
typedef uint8_t osal_spinlock_t;
#define OSAL_SPINLOCK_DEF(name,fn) osal_spinlock_t name
static inline void osal_spin_init(osal_spinlock_t *lock) { (void)lock; }
static inline void osal_spin_deinit(osal_spinlock_t *lock) { (void)lock; }
static inline void osal_spin_lock(osal_spinlock_t *lock, bool in_isr) { (void)lock; (void)in_isr; }
static inline void osal_spin_unlock(osal_spinlock_t *lock, bool in_isr) { (void)lock; (void)in_isr; }

/* Функции семафоров нужны интерфейсу OSAL. Загрузчик их не использует. */
typedef struct { volatile uint16_t count; } osal_semaphore_def_t;
typedef osal_semaphore_def_t *osal_semaphore_t;
static inline osal_semaphore_t osal_semaphore_create(osal_semaphore_def_t *s) { s->count=0;return s; }
static inline bool osal_semaphore_delete(osal_semaphore_t s) { (void)s;return true; }
static inline bool osal_semaphore_post(osal_semaphore_t s, bool isr) { (void)isr;s->count++;return true; }
static inline bool osal_semaphore_wait(osal_semaphore_t s,uint32_t ms)
{
    (void)ms;
    while (!s->count) { }
    s->count--;return true;
}
static inline void osal_semaphore_reset(osal_semaphore_t s) { s->count=0; }

/* Доступ к конечным точкам уже защищён в вызывающем коде. */
typedef uint8_t osal_mutex_def_t;
typedef osal_mutex_def_t *osal_mutex_t;
static inline osal_mutex_t osal_mutex_create(osal_mutex_def_t *m) { return m; }
static inline bool osal_mutex_delete(osal_mutex_t m) { (void)m;return true; }
static inline bool osal_mutex_lock(osal_mutex_t m,uint32_t ms) { (void)m;(void)ms;return true; }
static inline bool osal_mutex_unlock(osal_mutex_t m) { (void)m;return true; }

typedef struct {
    uint8_t *buffer;
    uint8_t item_size;
    volatile uint8_t read, write, count;
} osal_queue_def_t;
typedef osal_queue_def_t *osal_queue_t;
#define OSAL_QUEUE_DEF(fn,name,depth,type) \
    typedef char name##_depth_check[(depth)==16 ? 1 : -1]; \
    typedef char name##_item_size_check[(sizeof(void *)!=4 || sizeof(type)==12) ? 1 : -1]; \
    uint32_t name##_buf[(depth)*((sizeof(type)+3)/4)]; \
    osal_queue_def_t name={(uint8_t *)name##_buf,sizeof(type),0,0,0}
static inline osal_queue_t osal_queue_create(osal_queue_def_t *q)
{
    q->read=q->write=q->count=0;return q;
}
static inline bool osal_queue_delete(osal_queue_t q) { (void)q;return true; }
static inline bool osal_queue_empty(osal_queue_t q) { return q->count==0; }
/* С очередью работают USB IRQ и tud_task_ext() из main(), где IRQ выключены.
 * Поэтому при чтении очереди прерывания повторно не переключаем. */
void boot_usb_event_dequeued(const void *event);
/* Общая реализация в usb_queue.c экономит Flash, когда компилятор
 * встраивает обработчики событий в нескольких местах. */
bool osal_queue_receive(osal_queue_t q, void *item, uint32_t ms);
void boot_usb_queue_overflow(void);
bool osal_queue_send(osal_queue_t q, const void *item, bool in_isr);
#endif
