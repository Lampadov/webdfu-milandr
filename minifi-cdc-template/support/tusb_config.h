#ifndef MINIFI_CDC_TUSB_CONFIG_H
#define MINIFI_CDC_TUSB_CONFIG_H

#if CFG_TUSB_MCU != OPT_MCU_NONE
#error "Select OPT_MCU_NONE for the MDR32Fx USB port"
#endif

#define TUP_DCD_ENDPOINT_MAX        4
#define TUP_DCD_EDPT_CLOSE_API

#define CFG_TUSB_OS                OPT_OS_NONE
#define CFG_TUSB_DEBUG             0
#define CFG_TUSB_RHPORT0_MODE      (OPT_MODE_DEVICE | OPT_MODE_FULL_SPEED)
#define CFG_TUD_ENABLED            1
#define CFG_TUD_ENDPOINT0_SIZE     64
#define CFG_TUD_INTERFACE_MAX      2
#define CFG_TUD_ENDPPOINT_MAX       4
#define CFG_TUD_CDC                1
#define CFG_TUD_CDC_RX_BUFSIZE      64
#define CFG_TUD_CDC_TX_BUFSIZE      64
#define CFG_TUD_CDC_EP_BUFSIZE      64
#define CFG_TUD_CDC_TX_OVERWRITABLE_IF_NOT_CONNECTED 0

#endif
