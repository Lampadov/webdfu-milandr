/* Clock register accessors derived from Milandr SPL 2.3.0i.
 * Original notice/provenance: drivers/README.md. Preserve volatile access order
 * and bit-band writes. Only used by the application's explicit inline adapter. */
#ifndef BOOT_CLOCK_IO_H
#define BOOT_CLOCK_IO_H
#include <MDR32FxQI_rst_clk.h>
#if defined(__CC_ARM)
#define BOOT_CLOCK_INLINE static __forceinline
#else
#define BOOT_CLOCK_INLINE static inline __attribute__((always_inline))
#endif
#define BOOT_CPU_C1_SELclr (~(uint32_t)3u)
#define BOOT_CPU_C3_SELclr (~(uint32_t)0xF0u)
#define BOOT_CPU_HCLK_SELclr (~(uint32_t)(3u << 8))
#define BOOT_PLLCPUmulclr (~(uint32_t)(15u << 8))
#define BOOT_PLLCPUMUL_OFFSET 8
#define BOOT_CLK_BB(SFR,BIT) (PERIPH_BB_BASE + ((uint32_t)&MDR_RST_CLK->SFR - PERIPH_BASE)*32u + (BIT)*4u)
#define BOOT_PLLCPUON_BB BOOT_CLK_BB(PLL_CONTROL,2)
#define BOOT_PLLCPURLD_BB BOOT_CLK_BB(PLL_CONTROL,3)
#define BOOT_CPU_C2_SEL_BB BOOT_CLK_BB(CPU_CLOCK,2)

BOOT_CLOCK_INLINE void boot_RST_CLK_HSEconfig(RST_CLK_HSE_Mode RST_CLK_HSE)
{
    /* Check the parameters */
    assert_param(IS_RST_CLK_HSE(RST_CLK_HSE));

    /* Reset HSEON and HSEBYP bits before configuring the HSE */
    MDR_RST_CLK->HS_CONTROL &= ~((uint32_t)(RST_CLK_HSE_ON | RST_CLK_HSE_Bypass));

    /* Configure HSE (RCC_HSE_OFF is already covered by the code section above) */
    switch (RST_CLK_HSE)
    {
        case RST_CLK_HSE_ON:
            /* Set HSEON bit */
            MDR_RST_CLK->HS_CONTROL |= RST_CLK_HSE_ON;
            break;

        case RST_CLK_HSE_Bypass:
            /* Set HSEBYP and HSEON bits */
            MDR_RST_CLK->HS_CONTROL |= RST_CLK_HSE_ON | RST_CLK_HSE_Bypass;
            break;

        case RST_CLK_HSE_OFF:
        default:
            break;
    }
}

BOOT_CLOCK_INLINE void boot_RST_CLK_CPUclkSelectionC1(RST_CLK_CPU_C1_Source CPU_CLK)
{
    uint32_t temp;

    /* Check the parameters */
    assert_param(IS_RST_CLK_CPU_C1_SOURCE(CPU_CLK));

    temp = MDR_RST_CLK->CPU_CLOCK;
    /* Clear CPU_C3_SEL bits */
    temp &= BOOT_CPU_C1_SELclr;
    /* Set the CPU_C3_SEL bits */
    temp |= (uint32_t)CPU_CLK;

    /* Store the new value */
    MDR_RST_CLK->CPU_CLOCK = temp;
}

BOOT_CLOCK_INLINE void boot_RST_CLK_CPU_PLLconfig(RST_CLK_CPU_PLL_Source RST_CLK_CPU_PLLsource, uint32_t RST_CLK_CPU_PLLmul)
{
    uint32_t temp;

    /* Check the parameters */
    assert_param(IS_RST_CLK_CPU_PLL_SOURCE(RST_CLK_CPU_PLLsource));
    assert_param(IS_RST_CLK_CPU_PLL_MUL(RST_CLK_CPU_PLLmul));

    /* Select CPUPLL source */
    temp = MDR_RST_CLK->CPU_CLOCK;
    /* Clear CPU_C1_SEL bits */
    temp &= BOOT_CPU_C1_SELclr;
    /* Set the CPU_C1_SEL bits */
    temp |= RST_CLK_CPU_PLLsource;
    /* Store the new value */MDR_RST_CLK->CPU_CLOCK = temp;

    /* Set CPUPLL multiplier */
    temp = MDR_RST_CLK->PLL_CONTROL;
    /* Clear PLLMUL[3:0] bits */
    temp &= BOOT_PLLCPUmulclr;
    /* Set the PLLMUL[3:0] bits */
    temp |= (RST_CLK_CPU_PLLmul << BOOT_PLLCPUMUL_OFFSET);
    /* Store the new value */
    MDR_RST_CLK->PLL_CONTROL = temp;

#if defined (USE_K1986VE9xI) || defined (USE_MDR32FG16S1QI)
    if (*(__IO uint32_t *) BOOT_PLLCPUON_BB)
    {
        *(__IO uint32_t *) BOOT_PLLCPURLD_BB = (uint32_t)0x01;
        *(__IO uint32_t *) BOOT_PLLCPURLD_BB = (uint32_t)0x00;
    }
#elif defined (USE_K1986VE1xI)
    if( (MDR_RST_CLK->PLL_CONTROL & RST_CLK_PLL_CONTROL_PLL_CPU_ON) == RST_CLK_PLL_CONTROL_PLL_CPU_ON )
    {
        temp = MDR_RST_CLK->PLL_CONTROL;
        temp |= RST_CLK_PLL_CONTROL_PLL_CPU_RLD;
        MDR_RST_CLK->PLL_CONTROL = temp;
        temp &= ~RST_CLK_PLL_CONTROL_PLL_CPU_RLD;
        MDR_RST_CLK->PLL_CONTROL = temp;
    }
#endif
}

BOOT_CLOCK_INLINE void boot_RST_CLK_CPU_PLLcmd(FunctionalState NewState)
{
#if defined (USE_K1986VE1xI)
    uint32_t temp;
#endif /* #if defined (USE_K1986VE1xI) */
    /* Check the parameters */
    assert_param(IS_FUNCTIONAL_STATE(NewState));

#if defined (USE_K1986VE9xI) || defined (USE_MDR32FG16S1QI)
    *(__IO uint32_t *) BOOT_PLLCPUON_BB = (uint32_t) NewState;
#endif /* #if defined (USE_K1986VE9xI) || defined (USE_MDR32FG16S1QI) */

#if defined (USE_K1986VE1xI)
    temp = MDR_RST_CLK->PLL_CONTROL;

    if(NewState != DISABLE)
    {
        temp |= RST_CLK_PLL_CONTROL_PLL_CPU_ON;
    }
    else
    {
        temp &= ~RST_CLK_PLL_CONTROL_PLL_CPU_ON;
    }
    MDR_RST_CLK->PLL_CONTROL = temp;
#endif /* #if defined (USE_K1986VE1xI) */
}

BOOT_CLOCK_INLINE void boot_RST_CLK_CPU_PLLuse(FunctionalState UsePLL)
{
#if defined (USE_K1986VE1xI)
    uint32_t temp = 0;
#endif /* #if defined (USE_K1986VE1xI) */
    /* Check the parameters */
    assert_param(IS_FUNCTIONAL_STATE(UsePLL));

#if defined (USE_K1986VE9xI) || defined (USE_MDR32FG16S1QI)
    *(__IO uint32_t *) BOOT_CPU_C2_SEL_BB = (uint32_t) UsePLL;
#endif /* #if defined (USE_K1986VE9xI) || defined (USE_MDR32FG16S1QI) */

#if defined (USE_K1986VE1xI)
    temp = MDR_RST_CLK->CPU_CLOCK;

    /* Form new value */
    if (UsePLL != DISABLE)
    {
        /* Use the CPU PLL output as input for CPU_C3_SEL
        * by setting the CPU_C2_SEL bit in the CPU_CLOCK register */
        temp |= (1 << RST_CLK_CPU_CLOCK_CPU_C2_SEL_Pos);
    }
    else
    {
        /* Use the CPU_C1 output as input for CPU_C3_SEL
        * by resetting the CPU_C2_SEL bit in the CPU_CLOCK register */
        temp &= ~(1 << RST_CLK_CPU_CLOCK_CPU_C2_SEL_Pos);
    }
    /* Configure CPU_CLOCK register with new value */
    MDR_RST_CLK->CPU_CLOCK = temp;
#endif /* #if defined (USE_K1986VE1xI) */
}

BOOT_CLOCK_INLINE void boot_RST_CLK_CPUclkPrescaler(RST_CLK_CPU_C3_Divisor CPUclkDivValue)
{
    uint32_t temp;

    /* Check the parameters */
    assert_param(IS_RST_CLK_CPUclkDIV(CPUclkDivValue));

    temp = MDR_RST_CLK->CPU_CLOCK;
    /* Clear CPU_C3_SEL bits */
    temp &= BOOT_CPU_C3_SELclr;
    /* Set the CPU_C3_SEL bits */
    temp |= ((uint32_t)CPUclkDivValue << RST_CLK_CPU_CLOCK_CPU_C3_SEL_Pos);

    /* Store the new value */
    MDR_RST_CLK->CPU_CLOCK = temp;
}

BOOT_CLOCK_INLINE void boot_RST_CLK_CPUclkSelection(RST_CLK_HCLK_Source CPU_CLK)
{
    uint32_t temp;

    /* Check the parameters */
    assert_param(IS_RST_CPU_CLK(CPU_CLK));

    temp = MDR_RST_CLK->CPU_CLOCK;
    /* Clear CPU_C3_SEL bits */
    temp &= BOOT_CPU_HCLK_SELclr;
    /* Set the CPU_C3_SEL bits */
    temp |= (uint32_t)CPU_CLK;

    /* Store the new value */
    MDR_RST_CLK->CPU_CLOCK = temp;
}

#define RST_CLK_HSEconfig boot_RST_CLK_HSEconfig
#define RST_CLK_CPUclkSelectionC1 boot_RST_CLK_CPUclkSelectionC1
#define RST_CLK_CPU_PLLconfig boot_RST_CLK_CPU_PLLconfig
#define RST_CLK_CPU_PLLcmd boot_RST_CLK_CPU_PLLcmd
#define RST_CLK_CPU_PLLuse boot_RST_CLK_CPU_PLLuse
#define RST_CLK_CPUclkPrescaler boot_RST_CLK_CPUclkPrescaler
#define RST_CLK_CPUclkSelection boot_RST_CLK_CPUclkSelection
BOOT_CLOCK_INLINE void boot_RST_CLK_PCLKcmd(uint32_t RST_CLK_PCLK, FunctionalState NewState)
{
    /* Check the parameters */
    assert_param(IS_FUNCTIONAL_STATE(NewState));
    assert_param(IS_RST_CLK_PCLK(RST_CLK_PCLK));

    if (NewState != DISABLE)
    {
        MDR_RST_CLK->PER_CLOCK |= RST_CLK_PCLK;
    }
    else
    {
        MDR_RST_CLK->PER_CLOCK &= ~RST_CLK_PCLK;
    }
}
#define RST_CLK_PCLKcmd boot_RST_CLK_PCLKcmd
#undef BOOT_CLOCK_INLINE
#endif
