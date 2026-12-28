/**
 * Clock setup for the Nuts board (replaces WCH's system_ch32v30x.c, which
 * hard-codes an 8 MHz crystal).
 *
 * The board uses the same 25 MHz crystal type as the bridge PHY. The core
 * runs at 96 MHz, reached the way the clock tree allows for 25 MHz
 * (datasheet V3.9, tables 4-16/4-17):
 *
 *   HSE 25 MHz / PREDIV2 5 = 5 MHz  -> PLL2 x8 = 40 MHz   (PLL2 out 30..75 MHz)
 *   PLL2 40 MHz / PREDIV1 5 = 8 MHz -> PLL x12 = 96 MHz   (PLL out 18..144 MHz)
 *
 * 96 MHz keeps the USB clock derivable (PLL must be 48/96/144 MHz) should
 * USB ever be fitted. HCLK = PCLK2 = 96 MHz, PCLK1 = 48 MHz.
 *
 * Built with HSE_VALUE = 8 MHz (make XTAL_MHZ=8) the same code runs on WCH's
 * evaluation boards, which carry an 8 MHz crystal: PLL = HSE x12 directly.
 *
 * If the crystal does not start, the chip stays on its internal 8 MHz RC
 * oscillator; SystemCoreClock says so and the firmware keeps working, only
 * slower (the status LED then blinks fast).
 */
#include "ch32v30x.h"

#if HSE_VALUE != 25000000 && HSE_VALUE != 8000000
#error "Supported crystals: 25 MHz (Nuts board) or 8 MHz (WCH evaluation boards)"
#endif

uint32_t SystemCoreClock = HSI_VALUE;

static const uint8_t ahb_shift[16] = {0, 0, 0, 0, 0, 0, 0, 0, 1, 2, 3, 4, 6, 7, 8, 9};

void SystemCoreClockUpdate(void) {
    RCC_ClocksTypeDef clocks;
    RCC_GetClocksFreq(&clocks); /* understands the PLL2 path (ch32v30x_rcc.c) */
    SystemCoreClock = clocks.SYSCLK_Frequency >> ahb_shift[(RCC->CFGR0 >> 4) & 0x0F];
}

static void clock_reset(void) {
    /* back to the reset state: HSI on, everything else off (as WCH does) */
    RCC->CTLR |= (uint32_t)0x00000001;
    RCC->CFGR0 &= (uint32_t)0xF0FF0000;
    RCC->CTLR &= (uint32_t)0xFEF6FFFF;
    RCC->CTLR &= (uint32_t)0xFFFBFFFF;
    RCC->CFGR0 &= (uint32_t)0xFF00FFFF;
    RCC->CTLR &= (uint32_t)0xEBFFFFFF; /* PLL2, PLL3 off */
    RCC->INTR = 0x00FF0000;
    RCC->CFGR2 = 0x00000000;
}

static int wait_flag(volatile uint32_t* reg, uint32_t flag) {
    for(uint32_t i = 0; i < 0x20000; i++)
        if(*reg & flag) return 1;
    return 0;
}

void SystemInit(void) {
    clock_reset();

    RCC->CTLR |= RCC_HSEON;
    if(!wait_flag(&RCC->CTLR, RCC_HSERDY)) {
        RCC->CTLR &= ~RCC_HSEON;
        SystemCoreClock = HSI_VALUE;
        return;
    }

#if HSE_VALUE == 25000000
    /* PLL2 = HSE / 5 * 8 = 40 MHz */
    RCC->CFGR2 = RCC_PREDIV2_Div5 | RCC_PLL2Mul_8;
    RCC->CTLR |= RCC_PLL2ON;
    if(!wait_flag(&RCC->CTLR, RCC_PLL2RDY)) goto fail;

    /* PLL = PLL2 / 5 * 12 = 96 MHz */
    RCC->CFGR2 |= RCC_PREDIV1_Source_PLL2 | RCC_PREDIV1_Div5;
#else
    /* PLL = HSE * 12 = 96 MHz */
    RCC->CFGR2 = 0;
#endif
    RCC->CFGR0 |= RCC_HPRE_DIV1 | RCC_PPRE2_DIV1 | RCC_PPRE1_DIV2;
    RCC->CFGR0 &= ~(RCC_PLLSRC | RCC_PLLXTPRE | RCC_PLLMULL);
    RCC->CFGR0 |= RCC_PLLSRC_HSE | RCC_PLLXTPRE_HSE | RCC_PLLMULL12_EXTEN;
    RCC->CTLR |= RCC_PLLON;
    if(!wait_flag(&RCC->CTLR, RCC_PLLRDY)) goto fail;

    RCC->CFGR0 = (RCC->CFGR0 & ~RCC_SW) | RCC_SW_PLL;
    for(uint32_t i = 0; i < 0x20000; i++) {
        if((RCC->CFGR0 & RCC_SWS) == 0x08) {
            SystemCoreClock = 96000000;
            return;
        }
    }

fail:
    clock_reset();
    SystemCoreClock = HSI_VALUE;
}
