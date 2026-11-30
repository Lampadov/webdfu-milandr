/* USB register accessors derived from Milandr SPL 2.3.0i.
 * Copyright Milandr; original disclaimer and provenance: drivers/README.md.
 * Used only by the local MDR DCD. Core TinyUSB and RTE drivers are unchanged.
 * Inlining removes out-of-line MMIO calls even without inter-module optimization.
 * The SPL set/clear encoding (bits 0..15 set, 16..31 clear) is preserved.
 */
#ifndef BOOT_USB_IO_H
#define BOOT_USB_IO_H
#include <MDR32FxQI_usb.h>
#include "clock_io.h"

#if defined(__ARMCC_VERSION) && (__ARMCC_VERSION < 6000000)
#define BOOT_USB_INLINE static __forceinline
#else
#define BOOT_USB_INLINE static inline __attribute__((always_inline))
#endif

#define BOOT_USB_SFR_SET(SFR, VAL) do { \
    uint32_t tmpreg = (SFR); \
    tmpreg |= ((VAL) & 0xFFFFUL); \
    tmpreg &= (~((VAL) >> 16)); \
    (SFR) = tmpreg; \
} while (0)

BOOT_USB_INLINE uint32_t boot_USB_GetSEPxCTRL(USB_EP_TypeDef EndPointNumber)
{
    return MDR_USB->USB_SEP[EndPointNumber].CTRL;
}

BOOT_USB_INLINE void boot_USB_SetSEPxCTRL(USB_EP_TypeDef EndPointNumber, uint32_t RegValue)
{
    BOOT_USB_SFR_SET(MDR_USB->USB_SEP[EndPointNumber].CTRL, RegValue);
}

BOOT_USB_INLINE uint32_t boot_USB_GetSEPxSTS(USB_EP_TypeDef EndPointNumber)
{
    return MDR_USB->USB_SEP[EndPointNumber].STS;
}

BOOT_USB_INLINE uint32_t boot_USB_GetSEPxTS(USB_EP_TypeDef EndPointNumber)
{
    return MDR_USB->USB_SEP[EndPointNumber].TS;
}

BOOT_USB_INLINE uint32_t boot_USB_GetSEPxRXFD(USB_EP_TypeDef EndPointNumber)
{
    return MDR_USB->USB_SEP_FIFO[EndPointNumber].RXFD;
}

BOOT_USB_INLINE uint32_t boot_USB_GetSEPxRXFDC(USB_EP_TypeDef EndPointNumber)
{
    return MDR_USB->USB_SEP_FIFO[EndPointNumber].RXFDC_H;
}

BOOT_USB_INLINE void boot_USB_SetSEPxRXFC(USB_EP_TypeDef EndPointNumber, uint32_t RegValue)
{
    MDR_USB->USB_SEP_FIFO[EndPointNumber].RXFC = RegValue;
}

BOOT_USB_INLINE void boot_USB_SetSEPxTXFD(USB_EP_TypeDef EndPointNumber, uint32_t RegValue)
{
    MDR_USB->USB_SEP_FIFO[EndPointNumber].TXFD = RegValue;
}

BOOT_USB_INLINE void boot_USB_SetSEPxTXFDC(USB_EP_TypeDef EndPointNumber, uint32_t RegValue)
{
    MDR_USB->USB_SEP_FIFO[EndPointNumber].TXFDC = RegValue;
}

BOOT_USB_INLINE void boot_USB_SEPxToggleEPDATASEQ(USB_EP_TypeDef EndPointNumber)
{
    uint32_t tmpreg;

    tmpreg = MDR_USB->USB_SEP[EndPointNumber].CTRL;
    tmpreg = tmpreg ^ USB_SEPx_CTRL_EPDATASEQ_Data1;
    MDR_USB->USB_SEP[EndPointNumber].CTRL = tmpreg;
}

BOOT_USB_INLINE uint32_t boot_USB_GetSIS(void)
{
    return MDR_USB->SIS;
}

BOOT_USB_INLINE void boot_USB_SetSIS(uint32_t RegValue)
{
    /* USB_SIS bits may be only cleared by writing 1 */
    MDR_USB->SIS = RegValue;
}

BOOT_USB_INLINE void boot_USB_SetSA(uint32_t RegValue)
{
    MDR_USB->SA = RegValue;
}

BOOT_USB_INLINE void boot_USB_SetHSCR(uint32_t RegValue)
{
    BOOT_USB_SFR_SET(MDR_USB->HSCR, RegValue);
}

BOOT_USB_INLINE void boot_USB_SetSC(uint32_t RegValue)
{
    BOOT_USB_SFR_SET(MDR_USB->SC, RegValue);
}

BOOT_USB_INLINE void boot_USB_SetSIM(uint32_t RegValue)
{
    BOOT_USB_SFR_SET(MDR_USB->SIM, RegValue);
}

BOOT_USB_INLINE void boot_USB_BRGInit(const USB_Clock_TypeDef* USB_Clock_InitStruct)
{
    uint32_t tmpreg;

    /* Check the parameters */
    assert_param(IS_USBC1_CLOCK_BRG(USB_Clock_InitStruct->USB_USBC1_Source));
    assert_param(IS_PLLUSBMUL(USB_Clock_InitStruct->USB_PLLUSBMUL));
    assert_param(IS_USB_CLOCK(USB_Clock_InitStruct->USB_PLLUSBMUL, USB_Clock_InitStruct->USB_USBC1_Source));

    /* USB_CLOCK Configuration */
    tmpreg  = MDR_RST_CLK->USB_CLOCK;
    tmpreg |= RST_CLK_USB_CLOCK_USB_CLK_EN;
    tmpreg |= USB_Clock_InitStruct->USB_USBC1_Source;
    tmpreg |= USB_PLL;

    MDR_RST_CLK->USB_CLOCK = tmpreg;

    /* PLL_CONTROL Configuration */
    tmpreg  = MDR_RST_CLK->PLL_CONTROL;
    tmpreg |= RST_CLK_PLL_CONTROL_PLL_USB_ON;
    tmpreg |= ((uint32_t)USB_Clock_InitStruct->USB_PLLUSBMUL << RST_CLK_PLL_CONTROL_PLL_USB_MUL_Pos);

    MDR_RST_CLK->PLL_CONTROL = tmpreg;
    while ((MDR_RST_CLK->CLOCK_STATUS & RST_CLK_CLOCK_STATUS_PLL_USB_RDY) != SET);
}

/* Local aliases only when this adapter is explicitly included. */
#define USB_BRGInit boot_USB_BRGInit
#define USB_GetSEPxCTRL boot_USB_GetSEPxCTRL
#define USB_SetSEPxCTRL boot_USB_SetSEPxCTRL
#define USB_GetSEPxSTS boot_USB_GetSEPxSTS
#define USB_GetSEPxTS boot_USB_GetSEPxTS
#define USB_GetSEPxRXFD boot_USB_GetSEPxRXFD
#define USB_GetSEPxRXFDC boot_USB_GetSEPxRXFDC
#define USB_SetSEPxRXFC boot_USB_SetSEPxRXFC
#define USB_SetSEPxTXFD boot_USB_SetSEPxTXFD
#define USB_SetSEPxTXFDC boot_USB_SetSEPxTXFDC
#define USB_SEPxToggleEPDATASEQ boot_USB_SEPxToggleEPDATASEQ
#define USB_GetSIS boot_USB_GetSIS
#define USB_SetSIS boot_USB_SetSIS
#define USB_SetSA boot_USB_SetSA
#define USB_SetHSCR boot_USB_SetHSCR
#define USB_SetSC boot_USB_SetSC
#define USB_SetSIM boot_USB_SetSIM

#undef BOOT_USB_SFR_SET
#undef BOOT_USB_INLINE
#endif
