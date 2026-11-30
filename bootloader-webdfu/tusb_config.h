#ifndef _TUSB_CONFIG_H_
#define _TUSB_CONFIG_H_

// Загрузчик WebDFU: флешка со страницей (MSC) + интерфейс DFU (режим DFU, всё через EP0)
#define CFG_TUSB_DEBUG          0
#define CFG_TUSB_OS             OPT_OS_CUSTOM
#define CFG_TUSB_OS_HAS_SCHEDULER 0
#define CFG_TUSB_MEM_ALIGN      __attribute__ ((aligned(4)))

// Укажите модель явно. Ключ -DCFG_TUSB_MCU без значения выбирает LPC11Uxx.
#if CFG_TUSB_MCU != OPT_MCU_NONE
#error "MDR32Fx port requires CFG_TUSB_MCU=OPT_MCU_NONE"
#endif

// У контроллера четыре конечные точки, от EP0 до EP3.
#define TUP_DCD_ENDPOINT_MAX    4
#define TUP_DCD_EDPT_CLOSE_API
#define CFG_TUD_ENDPPOINT_MAX   4
#define CFG_TUD_INTERFACE_MAX   2

#define CFG_TUSB_MDR_EP_COUNT 4
#define CFG_TUSB_MDR_INLINE_IO 1

#define CFG_TUD_ENABLED         1
#define CFG_TUSB_RHPORT0_MODE   OPT_MODE_DEVICE
#define CFG_TUD_ENDPOINT0_SIZE  64
#define CFG_TUSB_SPEED          OPT_MODE_FULL_SPEED

#define CFG_TUD_CDC             0
#define CFG_TUD_HID             0
#define CFG_TUD_MIDI            0
#define CFG_TUD_MSC             1
#define CFG_TUD_MSC_EP_BUFSIZE  64
#define CFG_TUD_MSC_READONLY    1
#define CFG_TUD_VENDOR          0
#define CFG_TUD_DFU             1

// За один блок DFU пишем одну страницу Flash размером 4 КиБ.
#define CFG_TUD_DFU_XFER_BUFSIZE  4096

#endif
