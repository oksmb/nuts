/**
 * nuts_hal.h for the Nuts board (CH32V307WCU6 + YT8531SH bridge + SFP+ cage).
 *
 * Polled, no interrupts:
 *  - time from the free running 64 bit SysTick counter
 *  - host UART receive through a circular DMA buffer; USB serial (usb_cdc.c) polled from
 *    the host read path and every delay; hostlink.c decides which host is answered
 *  - I2C and MDIO bit-banged (both are slow management buses)
 *  - Ethernet MAC through its descriptor rings
 *
 * Built against WCH's peripheral library (github.com/openwch/ch32v307, EVT/EXAM/SRC).
 * The MAC bring-up sequence follows WCH's eth_driver_RGMII.c example.
 */
#include "../../instrument/nuts_hal.h"
#include "board.h"

#include <string.h>
#include "ch32v30x.h"
#include "hostlink.h"
#include "../../nuts/proto/nuts_proto.h"
#include "usb_cdc.h"

/* ---- time --------------------------------------------------------------- */

static uint32_t cycles_per_ms;

static uint64_t systick_now(void) {
    /* 64 bit counter read on a 32 bit bus: retry if the high half moved */
    uint64_t a, b;
    do {
        a = SysTick->CNT;
        b = SysTick->CNT;
    } while((a >> 32) != (b >> 32));
    return b;
}

uint32_t hal_ms(void) {
    return (uint32_t)(systick_now() / cycles_per_ms);
}

uint32_t hal_cycles(void) {
    return (uint32_t)systick_now();
}

uint32_t hal_cycles_per_us(void) {
    return cycles_per_ms / 1000u;
}

static void delay_us(uint32_t us) {
    uint64_t end = systick_now() + (uint64_t)us * (cycles_per_ms / 1000u);
    while(systick_now() < end) {
    }
}

void hal_delay_ms(uint32_t ms) {
    uint64_t end = systick_now() + (uint64_t)ms * cycles_per_ms;
    while(systick_now() < end) {
        usb_cdc_poll(); /* USB keeps being served through every wait */
    }
}

uint32_t hal_random(void) {
    for(int i = 0; i < 1000; i++)
        if(RNG_GetFlagStatus(RNG_FLAG_DRDY) == SET) return RNG_GetRandomNumber();
    return (uint32_t)systick_now() ^ 0x6E757473u;
}

void hal_uid(uint8_t out[3]) {
    /* 96 bit unique ID in the electronic signature area */
    const uint8_t* uid = (const uint8_t*)0x1FFFF7E8;
    uint8_t x[3] = {0, 0, 0};
    for(int i = 0; i < 12; i++) x[i % 3] ^= uid[i];
    memcpy(out, x, 3);
}

/* ---- GPIO helpers ------------------------------------------------------- */

static void pin_mode(GPIO_TypeDef* port, uint16_t pin, GPIOMode_TypeDef mode) {
    GPIO_InitTypeDef init = {0};
    init.GPIO_Pin = pin;
    init.GPIO_Mode = mode;
    init.GPIO_Speed = GPIO_Speed_50MHz;
    GPIO_Init(port, &init);
}

static void pin_write(GPIO_TypeDef* port, uint16_t pin, bool high) {
    GPIO_WriteBit(port, pin, high ? Bit_SET : Bit_RESET);
}

static bool pin_read(GPIO_TypeDef* port, uint16_t pin) {
    return GPIO_ReadInputDataBit(port, pin) == Bit_SET;
}

/* ---- RGB LEDs (Wurth 1312020030000 WL-ICLED 2020, data on PB8) ------------
 * 800 kHz single-wire NRZ code, bit-banged against the SysTick counter (HCLK):
 * Wurth 1312020030000 datasheet timing:
 *   T0H 0.15-0.45 us (typ 0.30), T0L 0.75-1.05 us (typ 0.90)
 *   T1H 0.75-1.05 us (typ 0.90), T1L 0.15-0.45 us (typ 0.30)
 *   Bit period T 0.9-1.5 us (typ 1.20), reset low > 200 us (we wait 300 us).
 * Green, red, blue, most significant bit first, D1 first. Five LEDs take ~144 us
 * total in a single batched frame. Nothing here runs on interrupts. */
static uint8_t rgb_cap = HAL_RGB_DEFAULT_CAP;
static uint8_t rgb_now[HAL_RGB_N][3];
static bool rgb_sent;
static uint64_t rgb_last;

static uint8_t rgb_scale(uint8_t c) {
    return (uint8_t)(((uint16_t)c * rgb_cap + 127u) / 255u);
}

static void rgb_show(void) {
    volatile uint32_t* cnt = (volatile uint32_t*)&SysTick->CNT; /* the low half */
    uint32_t us = cycles_per_ms / 1000u;
    /* Small subtraction (~2-4 cycles) absorbs the BSHR/BCR loop overhead at 96 MHz,
     * while staying inside Wurth's window even at 8 MHz HSI fallback. */
    uint32_t t0h = (us * 28u + 50u) / 100u;
    uint32_t t0l = (us * 88u + 50u) / 100u;
    uint32_t t1h = (us * 82u + 50u) / 100u;
    uint32_t t1l = (us * 30u + 50u) / 100u;
    uint8_t buf[HAL_RGB_N * 3];
    for(int i = 0; i < HAL_RGB_N; i++) {
        buf[3 * i] = rgb_scale(rgb_now[i][1]);
        buf[3 * i + 1] = rgb_scale(rgb_now[i][0]);
        buf[3 * i + 2] = rgb_scale(rgb_now[i][2]);
    }
    while(systick_now() - rgb_last < 300u * us) { /* previous frame latch (>200 us) */
    }
    for(size_t k = 0; k < sizeof(buf); k++) {
        uint8_t byte = buf[k];
        for(uint8_t m = 0x80; m; m >>= 1) {
            uint32_t th, tl, t;
            if(byte & m) {
                th = t1h;
                tl = t1l;
            } else {
                th = t0h;
                tl = t0l;
            }
            BOARD_RGB_PORT->BSHR = BOARD_RGB_PIN;
            t = *cnt;
            while(*cnt - t < th) {
            }
            BOARD_RGB_PORT->BCR = BOARD_RGB_PIN;
            t = *cnt;
            while(*cnt - t < tl) {
            }
        }
    }
    rgb_last = systick_now();
    rgb_sent = true;
}

void hal_rgb(uint8_t i, uint8_t r, uint8_t g, uint8_t b) {
    if(i >= HAL_RGB_N) return;
    if(rgb_sent && rgb_now[i][0] == r && rgb_now[i][1] == g && rgb_now[i][2] == b) return;
    rgb_now[i][0] = r;
    rgb_now[i][1] = g;
    rgb_now[i][2] = b;
    rgb_show();
}

void hal_rgb_frame(const uint8_t rgb[HAL_RGB_N][3]) {
    if(rgb_sent && memcmp(rgb_now, rgb, sizeof(rgb_now)) == 0) return;
    memcpy(rgb_now, rgb, sizeof(rgb_now));
    rgb_show();
}

void hal_rgb_brightness(uint8_t cap) {
    if(rgb_cap == cap && rgb_sent) return;
    rgb_cap = cap;
    rgb_show();
}

uint8_t hal_rgb_get_brightness(void) {
    return rgb_cap;
}

/* ---- non-volatile board settings (the last 4 KB page of the 256 KB) ----- */

#define NV_FLASH_ADDR 0x0803F000u /* nuts.ld keeps the program below it */
#define NV_MAGIC      0x4E550000u /* "NU", then the length */

bool hal_nv_load(void* data, size_t len) {
    const uint32_t* p = (const uint32_t*)NV_FLASH_ADDR;
    if(p[0] != (NV_MAGIC | len) || p[1] != np_crc16((const uint8_t*)(p + 2), len)) return false;
    memcpy(data, p + 2, len);
    return true;
}

void hal_nv_save(const void* data, size_t len) {
    const uint32_t* p = (const uint32_t*)NV_FLASH_ADDR;
    if(p[0] == (NV_MAGIC | len) && memcmp(p + 2, data, len) == 0) return; /* spare the flash */
    FLASH_Unlock();
    FLASH_ClearFlag(FLASH_FLAG_BSY | FLASH_FLAG_EOP | FLASH_FLAG_WRPRTERR);
    if(FLASH_ErasePage(NV_FLASH_ADDR) == FLASH_COMPLETE) {
        FLASH_ProgramWord(NV_FLASH_ADDR + 4u, np_crc16(data, len));
        for(size_t i = 0; i < len; i += 4u) {
            uint32_t w = 0xFFFFFFFFu;
            memcpy(&w, (const uint8_t*)data + i, len - i < 4u ? len - i : 4u);
            FLASH_ProgramWord(NV_FLASH_ADDR + 8u + i, w);
        }
        FLASH_ProgramWord(NV_FLASH_ADDR, NV_MAGIC | len); /* last: marks it complete */
    }
    FLASH_Lock();
}

/* Legacy 2-LED hooks kept as no-ops on Rev C (instrument/leds.c drives all five RGB LEDs). */
void hal_led_status(bool on) {
    (void)on;
}

void hal_led_link(bool on) {
    (void)on;
}

/* ---- host UART ---------------------------------------------------------- */

#define UART_RX_SIZE 512
static uint8_t uart_rx[UART_RX_SIZE];
static uint16_t uart_rx_pos;

static void uart_init(void) {
    RCC_APB2PeriphClockCmd(RCC_APB2Periph_USART1, ENABLE);
    RCC_AHBPeriphClockCmd(RCC_AHBPeriph_DMA1, ENABLE);
    pin_mode(BOARD_UART_TX_PORT, BOARD_UART_TX_PIN, GPIO_Mode_AF_PP);
    pin_mode(BOARD_UART_RX_PORT, BOARD_UART_RX_PIN, GPIO_Mode_IPU);

    USART_InitTypeDef u = {0};
    u.USART_BaudRate = 230400; /* NP_BAUD */
    u.USART_WordLength = USART_WordLength_8b;
    u.USART_StopBits = USART_StopBits_1;
    u.USART_Parity = USART_Parity_No;
    u.USART_HardwareFlowControl = USART_HardwareFlowControl_None;
    u.USART_Mode = USART_Mode_Rx | USART_Mode_Tx;
    USART_Init(USART1, &u);

    /* receive into a ring with DMA so that no byte is lost while the main
     * loop is busy elsewhere (DMA1 channel 5 serves USART1 RX) */
    DMA_InitTypeDef d = {0};
    DMA_DeInit(DMA1_Channel5);
    d.DMA_PeripheralBaseAddr = (uint32_t)&USART1->DATAR;
    d.DMA_MemoryBaseAddr = (uint32_t)uart_rx;
    d.DMA_DIR = DMA_DIR_PeripheralSRC;
    d.DMA_BufferSize = UART_RX_SIZE;
    d.DMA_PeripheralInc = DMA_PeripheralInc_Disable;
    d.DMA_MemoryInc = DMA_MemoryInc_Enable;
    d.DMA_PeripheralDataSize = DMA_PeripheralDataSize_Byte;
    d.DMA_MemoryDataSize = DMA_MemoryDataSize_Byte;
    d.DMA_Mode = DMA_Mode_Circular;
    d.DMA_Priority = DMA_Priority_High;
    d.DMA_M2M = DMA_M2M_Disable;
    DMA_Init(DMA1_Channel5, &d);
    DMA_Cmd(DMA1_Channel5, ENABLE);
    USART_DMACmd(USART1, USART_DMAReq_Rx, ENABLE);
    USART_Cmd(USART1, ENABLE);
}

static size_t uart_read(uint8_t* buf, size_t max) {
    uint16_t head = (uint16_t)(UART_RX_SIZE - DMA_GetCurrDataCounter(DMA1_Channel5));
    size_t n = 0;
    while(uart_rx_pos != head && n < max) {
        buf[n++] = uart_rx[uart_rx_pos];
        uart_rx_pos = (uint16_t)((uart_rx_pos + 1) % UART_RX_SIZE);
    }
    return n;
}

static void uart_write(const uint8_t* data, size_t len) {
    for(size_t i = 0; i < len; i++) {
        while(USART_GetFlagStatus(USART1, USART_FLAG_TXE) == RESET) {
        }
        USART_SendData(USART1, data[i]);
    }
}

/* ---- host link: Flipper (UART) or laptop (USB) --------------------------- */

size_t hal_host_read(HalHost from, uint8_t* buf, size_t max) {
    size_t n = from == HalHostFlipper ? uart_read(buf, max) : usb_cdc_read(buf, max);
    if(n) hostlink_heard(from == HalHostFlipper ? HOST_UART : HOST_USB, hal_ms());
    return n;
}

bool hal_host_write(HalHost to, const uint8_t* data, size_t len) {
    if(to != HalHostFlipper) return usb_cdc_write(data, len); /* needs a program with the port open */
    uart_write(data, len);
    return true;
}

bool hal_host_attached(void) {
    return usb_cdc_open();
}

HalHost hal_host_kind(void) {
    uint32_t now = hal_ms();
    if(hostlink_alive(HOST_UART, now)) return HalHostFlipper;
    return usb_cdc_open() || hostlink_alive(HOST_USB, now) ? HalHostUsb : HalHostNone;
}

/* ---- board health ------------------------------------------------------- */

bool hal_crystal_ok(void) {
    return (RCC->CTLR & RCC_HSERDY) && SystemCoreClock == 96000000u;
}

void hal_mem_split(uint16_t* flash_kb, uint16_t* ram_kb) {
    /* USER[7:6], SRAM_CODE_MODE, as the reset loaded it from the option bytes */
    static const uint16_t flash[4] = {192, 224, 256, 288}, ram[4] = {128, 96, 64, 32};
    uint32_t mode = (FLASH->OBR >> 8) & 3u; /* OBR[9:2] is the USER byte */
    *flash_kb = flash[mode];
    *ram_kb = ram[mode];
}

#define ROM_BOOT_ADDR 0x1FFF8000u /* start of system memory (reference manual, memory map) */

/* The firmware runs in user mode (startup_ch32v30x_D8C.S leaves MPP = 0) and the boot
 * loader sets machine-mode registers, so it has to be entered through a trap. */
__attribute__((naked)) void Ecall_U_Mode_Handler(void) {
    __asm volatile("li t0, 0x1800\n" /* MPP = machine, interrupts off */
                   "csrw mstatus, t0\n"
                   "li t0, %0\n"
                   "csrw mepc, t0\n"
                   "mret\n"
                   :
                   : "i"(ROM_BOOT_ADDR));
}

void hal_enter_bootloader(void) {
    hal_sfp_power(false);
    usb_cdc_stop();
    hal_delay_ms(50); /* long enough for the host to see the device go */
    for(int i = 0; i < 4; i++) { /* nothing the firmware used may interrupt the loader */
        NVIC->IRER[i] = 0xFFFFFFFFu;
        NVIC->IPRR[i] = 0xFFFFFFFFu;
    }
    SysTick->CTLR = 0;
    RCC_APB2PeriphResetCmd(0xFFFFFFFFu, ENABLE);
    RCC_APB2PeriphResetCmd(0xFFFFFFFFu, DISABLE);
    RCC_APB1PeriphResetCmd(0xFFFFFFFFu, ENABLE);
    RCC_APB1PeriphResetCmd(0xFFFFFFFFu, DISABLE);
    RCC_DeInit(); /* back to the internal oscillator, as after a reset */
    __asm volatile("ecall");
    for(;;) {
    }
}

uint16_t hal_usb_data(void) {
    return usb_cdc_link();
}

/* ---- power -------------------------------------------------------------- */

static uint16_t adc_mv(uint8_t channel) {
    ADC_RegularChannelConfig(ADC1, channel, 1, ADC_SampleTime_239Cycles5);
    ADC_ClearFlag(ADC1, ADC_FLAG_EOC);
    ADC_SoftwareStartConvCmd(ADC1, ENABLE);
    uint32_t t0 = hal_ms();
    while(ADC_GetFlagStatus(ADC1, ADC_FLAG_EOC) == RESET)
        if(hal_ms() - t0 > 2) return 0;
    return (uint16_t)((ADC_GetConversionValue(ADC1) * 3300u) / 4095u); /* VREF+ = VDDA = 3.3 V */
}

bool hal_usb_power(void) {
    if(!pin_read(BOARD_VBUS)) return false;
    /* U6 (SRV05-4) upper ESD steering diode can back-feed an unplugged VBUS rail from
     * the MCU's 3.3 V USB D+ pull-up (~1.75 V on PB5, above VIH). Confirm a real USB-C
     * source via CC1/CC2 pull-up voltage (vRd >= 0.25 V) or active USB enumeration. */
    if(usb_cdc_link() > 0) return true;
    uint16_t a = adc_mv(BOARD_CC1_ADC), b = adc_mv(BOARD_CC2_ADC);
    return a >= 150u || b >= 150u;
}

uint16_t hal_usb_current_ma(void) {
    if(!hal_usb_power()) return 0;
    /* The source's pull-up on the CC line it uses, against our 5.1k: USB
     * Type-C spec vRd ranges 0.25-0.61 V default, 0.70-1.16 V 1.5 A,
     * 1.31-2.04 V 3 A. The other CC line reads about 0 V. */
    uint16_t a = adc_mv(BOARD_CC1_ADC), b = adc_mv(BOARD_CC2_ADC);
    uint16_t v = a > b ? a : b;
    if(v >= 1235) return 3000;
    if(v >= 655) return 1500;
    return 500; /* default USB power, or a cable that does not say */
}

/* ---- SFP cage ----------------------------------------------------------- */

static bool sfp_on, sfp_rs0, sfp_rs1; /* rate selects low: the serial link is 1.25 GBd */

void hal_sfp_power(bool on) {
    /* Nothing may drive a module pin while the module is unpowered: it would
     * feed the module's rail through its ESD diodes. Rate selects follow the
     * supply (the rail takes about 4 ms to rise, CT = 2.2 nF). */
    if(!on) {
        GPIO_ResetBits(BOARD_SFP_RS0);
        GPIO_ResetBits(BOARD_SFP_RS1);
        GPIO_ResetBits(BOARD_SFP_TX_DIS);
        GPIO_SetBits(BOARD_SCL_PORT, BOARD_SCL_PIN);
        GPIO_SetBits(BOARD_SDA_PORT, BOARD_SDA_PIN);
    }
    sfp_on = on;
    pin_write(BOARD_SFP_PWR_EN, on);
    if(on) {
        hal_delay_ms(6);
        pin_write(BOARD_SFP_RS0, sfp_rs0);
        pin_write(BOARD_SFP_RS1, sfp_rs1);
    }
}

bool hal_sfp_powered(void) {
    return sfp_on;
}

bool hal_sfp_fault(void) {
    /* TPS2553 FAULT is open-drain active low (R20 pulls up to 3V3). */
    return !pin_read(BOARD_SFP_FAULT);
}

void hal_sfp_rate_select(bool rs0, bool rs1) {
    sfp_rs0 = rs0;
    sfp_rs1 = rs1;
    if(!sfp_on) return;
    pin_write(BOARD_SFP_RS0, rs0);
    pin_write(BOARD_SFP_RS1, rs1);
}

void hal_sfp_rate_get(bool* rs0, bool* rs1) {
    *rs0 = sfp_rs0;
    *rs1 = sfp_rs1;
}

bool hal_sfp_present(void) {
    return !pin_read(BOARD_SFP_MOD_ABS);
}

void hal_sfp_tx_disable(bool disable) {
    pin_write(BOARD_SFP_TX_DIS, disable);
}

bool hal_sfp_los(void) {
    return pin_read(BOARD_SFP_RX_LOS);
}

/* ---- bit-banged I2C (about 80 kHz, honours clock stretching) ------------ */

#define I2C_HALF_US 6

static void scl(bool high) {
    GPIO_WriteBit(BOARD_SCL_PORT, BOARD_SCL_PIN, high ? Bit_SET : Bit_RESET);
}
static void sda(bool high) {
    GPIO_WriteBit(BOARD_SDA_PORT, BOARD_SDA_PIN, high ? Bit_SET : Bit_RESET);
}
static bool sda_read(void) {
    return GPIO_ReadInputDataBit(BOARD_SDA_PORT, BOARD_SDA_PIN) == Bit_SET;
}

/* release SCL and wait for a slave that stretches the clock (servicing USB if stalled) */
static bool scl_release(void) {
    scl(true);
    for(int i = 0; i < 2000; i++) {
        if(GPIO_ReadInputDataBit(BOARD_SCL_PORT, BOARD_SCL_PIN) == Bit_SET) return true;
        delay_us(5);
        if((i & 0x3F) == 0x3F) usb_cdc_poll();
    }
    return false; /* held low for 10 ms: bus stuck or module unpowered */
}

static bool i2c_start(void) {
    sda(true);
    if(!scl_release()) return false;
    delay_us(I2C_HALF_US);
    sda(false);
    delay_us(I2C_HALF_US);
    scl(false);
    return true;
}

static void i2c_stop(void) {
    sda(false);
    delay_us(I2C_HALF_US);
    scl_release();
    delay_us(I2C_HALF_US);
    sda(true);
    delay_us(I2C_HALF_US);
}

static bool i2c_write_byte(uint8_t byte) {
    for(int i = 0; i < 8; i++) {
        sda((byte & 0x80) != 0);
        byte <<= 1;
        delay_us(I2C_HALF_US);
        if(!scl_release()) return false;
        delay_us(I2C_HALF_US);
        scl(false);
    }
    sda(true); /* release for the acknowledge */
    delay_us(I2C_HALF_US);
    if(!scl_release()) return false;
    delay_us(I2C_HALF_US);
    bool ack = !sda_read();
    scl(false);
    return ack;
}

static bool i2c_read_byte(bool ack, uint8_t* out) {
    uint8_t byte = 0;
    sda(true);
    for(int i = 0; i < 8; i++) {
        delay_us(I2C_HALF_US);
        if(!scl_release()) return false;
        delay_us(I2C_HALF_US);
        byte = (uint8_t)((byte << 1) | (sda_read() ? 1 : 0));
        scl(false);
    }
    sda(!ack);
    delay_us(I2C_HALF_US);
    if(!scl_release()) return false;
    delay_us(I2C_HALF_US);
    scl(false);
    sda(true);
    *out = byte;
    return true;
}

bool hal_i2c_probe(uint8_t addr) {
    bool ok = i2c_start() && i2c_write_byte((uint8_t)(addr << 1));
    i2c_stop();
    return ok;
}

bool hal_i2c_write(uint8_t addr, const uint8_t* data, size_t len) {
    bool ok = i2c_start() && i2c_write_byte((uint8_t)(addr << 1));
    for(size_t i = 0; ok && i < len; i++) ok = i2c_write_byte(data[i]);
    i2c_stop();
    return ok;
}

bool hal_i2c_read(uint8_t addr, const uint8_t* wr, size_t wr_len, uint8_t* rd, size_t rd_len) {
    bool ok = true;
    if(wr_len) {
        ok = i2c_start() && i2c_write_byte((uint8_t)(addr << 1));
        for(size_t i = 0; ok && i < wr_len; i++) ok = i2c_write_byte(wr[i]);
    }
    if(ok && rd_len) {
        ok = i2c_start() && i2c_write_byte((uint8_t)((addr << 1) | 1)); /* repeated start */
        for(size_t i = 0; ok && i < rd_len; i++) ok = i2c_read_byte(i + 1 < rd_len, &rd[i]);
    }
    i2c_stop();
    return ok;
}

/* ---- bit-banged MDIO (clause 22) to the bridge PHY ---------------------- */

static uint8_t mdio_addr = 0xFF; /* found by probing */

static void mdc_pulse(void) {
    delay_us(1);
    GPIO_WriteBit(BOARD_MDC_PORT, BOARD_MDC_PIN, Bit_SET);
    delay_us(1);
    GPIO_WriteBit(BOARD_MDC_PORT, BOARD_MDC_PIN, Bit_RESET);
}

static void mdio_out_bits(uint32_t value, int bits) {
    pin_mode(BOARD_MDIO_PORT, BOARD_MDIO_PIN, GPIO_Mode_Out_PP);
    for(int i = bits - 1; i >= 0; i--) {
        GPIO_WriteBit(BOARD_MDIO_PORT, BOARD_MDIO_PIN, ((value >> i) & 1) ? Bit_SET : Bit_RESET);
        mdc_pulse();
    }
}

static uint16_t mdio_raw_read(uint8_t phy, uint8_t reg) {
    uint16_t v = 0;
    mdio_out_bits(0xFFFFFFFFu, 32); /* preamble */
    /* start 01, read 10, phy(5), reg(5) */
    mdio_out_bits((0x6u << 10) | ((uint32_t)(phy & 31) << 5) | (reg & 31), 14);
    pin_mode(BOARD_MDIO_PORT, BOARD_MDIO_PIN, GPIO_Mode_IPU); /* turnaround */
    mdc_pulse();
    for(int i = 0; i < 16; i++) {
        /* the PHY drives the bit after the rising edge of the previous clock */
        delay_us(1);
        GPIO_WriteBit(BOARD_MDC_PORT, BOARD_MDC_PIN, Bit_SET);
        delay_us(1);
        GPIO_WriteBit(BOARD_MDC_PORT, BOARD_MDC_PIN, Bit_RESET);
        v = (uint16_t)((v << 1) |
                       (GPIO_ReadInputDataBit(BOARD_MDIO_PORT, BOARD_MDIO_PIN) == Bit_SET ? 1 : 0));
    }
    mdc_pulse();
    return v;
}

static void mdio_raw_write(uint8_t phy, uint8_t reg, uint16_t value) {
    mdio_out_bits(0xFFFFFFFFu, 32);
    /* start 01, write 01, phy(5), reg(5), turnaround 10, data(16) */
    mdio_out_bits(
        (0x5u << 28) | ((uint32_t)(phy & 31) << 23) | ((uint32_t)(reg & 31) << 18) | (0x2u << 16) |
            value,
        32);
    pin_mode(BOARD_MDIO_PORT, BOARD_MDIO_PIN, GPIO_Mode_IPU);
    mdc_pulse();
}

void hal_bridge_reset(void) {
    pin_write(BOARD_PHY_NRST, false);
    hal_delay_ms(15);
    pin_write(BOARD_PHY_NRST, true);
    hal_delay_ms(60);
    /* The PHY's address is set by a strap resistor; find it rather than
     * depending on the strap. */
    mdio_addr = 0xFF;
    for(uint8_t a = 0; a < 32; a++) {
        uint16_t id = mdio_raw_read(a, 2);
        if(id != 0xFFFF && id != 0x0000) {
            mdio_addr = a;
            break;
        }
    }
}

bool hal_mdio_read(uint8_t reg, uint16_t* value) {
    if(mdio_addr == 0xFF) return false;
    *value = mdio_raw_read(mdio_addr, reg);
    return true;
}

bool hal_mdio_write(uint8_t reg, uint16_t value) {
    if(mdio_addr == 0xFF) return false;
    mdio_raw_write(mdio_addr, reg, value);
    return true;
}

/* ---- Ethernet MAC ------------------------------------------------------- */

#define MAC_BUF_SIZE 1536
#define MAC_TX_BUFS  1
#define MAC_RX_BUFS  6

static ETH_DMADESCTypeDef mac_tx_desc[MAC_TX_BUFS] __attribute__((aligned(4)));
static ETH_DMADESCTypeDef mac_rx_desc[MAC_RX_BUFS] __attribute__((aligned(4)));
static uint8_t mac_tx_buf[MAC_TX_BUFS * MAC_BUF_SIZE] __attribute__((aligned(4)));
static uint8_t mac_rx_buf[MAC_RX_BUFS * MAC_BUF_SIZE] __attribute__((aligned(4)));
static ETH_DMADESCTypeDef* mac_rx_cur;
static bool mac_up;
/* 125 MHz from PLL3 (the default), or from PB1: Rev A fed the old bridge's CLK125 there
 * through R23; Rev C leaves PB1 open (the console's "rgmii clk pin" still selects it) */
static bool mac_clk_pll = true;
static uint8_t mac_addr[6];
static uint32_t rx_err, rx_kind[5], rx_missed;
static bool rx_keep_errors, dma_burst32, dma_rsf;

/* library globals (declared in ch32v30x_eth.c) */
extern ETH_DMADESCTypeDef* DMATxDescToSet;

/* PLL3 from the 25 MHz crystal: PREDIV2 (5 MHz, shared with PLL2, set at start-up) x 12.5
 * = 62.5 MHz; its VCO, twice that, is the 125 MHz option for the gigabit MAC. */
static bool pll3_125m(void) {
    if(RCC->CTLR & RCC_PLL3RDY) return true;
    RCC_PLL3Config(RCC_PLL3Mul_12_5);
    RCC_PLL3Cmd(ENABLE);
    uint32_t t0 = hal_ms();
    while(!(RCC->CTLR & RCC_PLL3RDY)) {
        if(hal_ms() - t0 > 10) return false;
    }
    return true;
}

bool hal_mac_init(const uint8_t mac[6]) {
    mac_up = false;
    memcpy(mac_addr, mac, 6);
    RCC_AHBPeriphClockCmd(
        RCC_AHBPeriph_ETH_MAC | RCC_AHBPeriph_ETH_MAC_Tx | RCC_AHBPeriph_ETH_MAC_Rx, ENABLE);

    /* Gigabit MAC in RGMII mode, 125 MHz reference from PLL3 (or the PHY on PB1) */
    EXTEN->EXTEN_CTR |= EXTEN_ETH_RGMII_SEL;
    if(mac_clk_pll && !pll3_125m()) return false;
    RCC_ETH1GCLKConfig(mac_clk_pll ? RCC_ETH1GCLKSource_PLL3_VCO : RCC_ETH1GCLKSource_PB1_IN);
    RCC_ETH1G_125Mcmd(ENABLE);

    /* transmit: PA2 GTXC, PA3 TXEN, PA7 TXD0, PC4 TXD1, PC5 TXD2, PB0 TXD3
     * receive:  PC0 RXC, PC1 RXCTL, PC2 RXD0, PC3 RXD1, PA0 RXD2, PA1 RXD3 */
    pin_mode(GPIOA, GPIO_Pin_2 | GPIO_Pin_3 | GPIO_Pin_7, GPIO_Mode_AF_PP);
    pin_mode(GPIOC, GPIO_Pin_4 | GPIO_Pin_5, GPIO_Mode_AF_PP);
    pin_mode(GPIOB, GPIO_Pin_0, GPIO_Mode_AF_PP);
    pin_mode(GPIOC, GPIO_Pin_0 | GPIO_Pin_1 | GPIO_Pin_2 | GPIO_Pin_3, GPIO_Mode_IN_FLOATING);
    pin_mode(GPIOA, GPIO_Pin_0 | GPIO_Pin_1, GPIO_Mode_IN_FLOATING);
    pin_mode(GPIOB, GPIO_Pin_1, mac_clk_pll ? GPIO_Mode_IPD : GPIO_Mode_IN_FLOATING); /* open on Rev B */

    ETH_DeInit();
    ETH_SoftwareReset();
    /* The reset only completes while the PHY supplies its clocks: a timeout
     * here means the 125 MHz or RX clock is missing. */
    uint32_t t0 = hal_ms();
    while(ETH->DMABMR & ETH_DMABMR_SR) {
        if(hal_ms() - t0 > 200) return false;
    }

    ETH->MACMIIAR = (uint32_t)ETH_MACMIIAR_CR_Div42;
    ETH->MACCR = (uint32_t)(ETH_Watchdog_Enable | ETH_Jabber_Enable | ETH_InterFrameGap_96Bit |
                            ETH_ChecksumOffload_Disable | ETH_AutomaticPadCRCStrip_Disable |
                            ETH_LoopbackMode_Disable | (1 << 9));
    /* a tester wants every frame on the wire */
    ETH->MACFFR = (uint32_t)(ETH_ReceiveAll_Enable | ETH_PromiscuousMode_Enable |
                             ETH_BroadcastFramesReception_Enable |
                             ETH_PassControlFrames_BlockAll);
    ETH->MACHTHR = 0;
    ETH->MACHTLR = 0;
    ETH->MACFCR = 0;
    ETH->MACVLANTR = 0;
    /* damaged frames too, so hal_mac_rx can count them by kind (and then drops them) */
    ETH->DMAOMR = (uint32_t)(ETH_TransmitStoreForward_Enable | ETH_ForwardUndersizedGoodFrames_Enable |
                             ETH_ForwardErrorFrames_Enable | (dma_rsf ? ETH_ReceiveStoreForward_Enable : 0));
    if(dma_burst32)
        ETH->DMABMR = (uint32_t)(ETH_AddressAlignedBeats_Enable | ETH_FixedBurst_Enable | ETH_DMABMR_USP |
                                 ETH_RxDMABurstLength_32Beat | ETH_TxDMABurstLength_32Beat);
    ETH->MACA0HR = (uint32_t)((mac[5] << 8) | mac[4]);
    ETH->MACA0LR = (uint32_t)(mac[0] | (mac[1] << 8) | (mac[2] << 16) | ((uint32_t)mac[3] << 24));
    /* counters must never raise interrupts: nothing would service them */
    ETH->MMCTIMR = 0xFFFFFFFFu;
    ETH->MMCRIMR = 0xFFFFFFFFu;
    ETH->DMAIER = 0;

    ETH_DMATxDescChainInit(mac_tx_desc, mac_tx_buf, MAC_TX_BUFS);
    ETH_DMARxDescChainInit(mac_rx_desc, mac_rx_buf, MAC_RX_BUFS);
    mac_rx_cur = mac_rx_desc;

    /* The bridge PHY inserts the RGMII clock delays in both directions
     * (see bridge_init), so the MAC adds none until the boot calibration
     * (rgmii_calibrate) has measured what it should. */
    RGMII_TXC_Delay(0, 0);
    ETH->MACCR |= ETH_Mode_FullDuplex | ETH_Speed_1000M;
    ETH_Start();
    mac_up = true;
    return true;
}

void hal_mac_set_speed(uint16_t mbps, bool full_duplex) {
    if(!mac_up) return;
    uint32_t cr = ETH->MACCR & ~(uint32_t)(ETH_Speed_100M | ETH_Speed_1000M | ETH_Mode_FullDuplex);
    if(mbps == 1000)
        cr |= ETH_Speed_1000M;
    else if(mbps == 100)
        cr |= ETH_Speed_100M;
    if(full_duplex) cr |= ETH_Mode_FullDuplex;
    ETH->MACCR = cr;
    hal_led_link(mbps != 0);
}

bool hal_mac_tx(const uint8_t* frame, size_t len) {
    if(!mac_up || len == 0 || len > MAC_BUF_SIZE - 4) return false;
    /* wait for the previous frame to leave (one descriptor, so at most one) */
    uint32_t t0 = hal_ms();
    while(DMATxDescToSet->Status & ETH_DMATxDesc_OWN) {
        if(hal_ms() - t0 > 20) return false;
    }
    memcpy((uint8_t*)DMATxDescToSet->Buffer1Addr, frame, len);
    DMATxDescToSet->ControlBufferSize = ((uint32_t)len & ETH_DMATxDesc_TBS1);
    DMATxDescToSet->Status |= ETH_DMATxDesc_LS | ETH_DMATxDesc_FS;
    DMATxDescToSet->Status |= ETH_DMATxDesc_OWN;
    /* wake the transmitter if it went to sleep on an empty ring */
    ETH->DMASR = ETH_DMASR_TBUS;
    ETH->DMATPDR = 0;
    DMATxDescToSet = (ETH_DMADESCTypeDef*)DMATxDescToSet->Buffer2NextDescAddr;
    return true;
}

void hal_mac_tx_timing(bool invert, uint8_t delay) {
    /* WCH's RGMII_TXC_Delay: MACCR bit 1 inverts TXC, bits 31:29 delay it. WCH's own
     * driver picks values by silicon revision; the boot calibration measures instead. */
    RGMII_TXC_Delay(invert ? 1 : 0, delay & 7);
}

uint32_t hal_chip_id(void) {
    return DBGMCU_GetCHIPID();
}

bool hal_mac_clock(bool internal) {
    mac_clk_pll = internal;
    return hal_mac_init(mac_addr);
}

bool hal_mac_clock_internal(void) {
    return mac_clk_pll;
}

void hal_mac_dma(bool burst32, bool rx_store_forward) {
    uint32_t timing = ETH->MACCR & ((7u << 29) | (1u << 1)); /* the calibrated TXC setting */
    dma_burst32 = burst32;
    dma_rsf = rx_store_forward;
    hal_mac_init(mac_addr); /* the DMA's bus mode is only set while it is stopped */
    ETH->MACCR = (ETH->MACCR & ~((7u << 29) | (1u << 1))) | timing;
}

bool hal_mac_rx_keep_errors(bool keep) {
    bool was = rx_keep_errors;
    rx_keep_errors = keep;
    return was;
}

void hal_mac_stats(HalMacStats* s) {
    /* MMC counters: good frames sent, good unicast frames received, CRC and alignment
     * errors. Unicast, because the bring-up loopback sends frames to the board itself. */
    s->tx_frames = ETH->MMCTGFCR;
    s->rx_frames = ETH->MMCRGUFCR;
    s->rx_bad = ETH->MMCRFCECR + ETH->MMCRFAECR;
    /* missed: bits 15:0 for want of a descriptor, 27:17 FIFO overflow; clears on read */
    uint32_t m = ETH->DMAMFBOCR;
    rx_missed += (m & 0xFFFFu) + ((m >> 17) & 0x7FFu);
    s->rx_err = rx_err;
    memcpy(s->rx_kind, rx_kind, sizeof(rx_kind));
    s->rx_missed = rx_missed;
}

static void rx_err_count(uint32_t st) {
    bool any = false;
    rx_err++;
    if(st & ETH_DMARxDesc_CE) rx_kind[HAL_RXE_CRC]++, any = true;
    if(st & ETH_DMARxDesc_RE) rx_kind[HAL_RXE_RXER]++, any = true;
    if(st & ETH_DMARxDesc_OE) rx_kind[HAL_RXE_OVERFLOW]++, any = true;
    if(st & (ETH_DMARxDesc_RWT | ETH_DMARxDesc_LC | ETH_DMARxDesc_DBE | ETH_DMARxDesc_DE))
        rx_kind[HAL_RXE_LENGTH]++, any = true;
    if(!any) rx_kind[HAL_RXE_OTHER]++;
}

size_t hal_mac_rx(uint8_t* buf, size_t max) {
    size_t got = 0;
    if(!mac_up) return 0;
    while(got == 0 && !(mac_rx_cur->Status & ETH_DMARxDesc_OWN)) {
        uint32_t st = mac_rx_cur->Status;
        if(st & ETH_DMARxDesc_ES) rx_err_count(st);
        if((!(st & ETH_DMARxDesc_ES) || rx_keep_errors) && (st & ETH_DMARxDesc_LS) && (st & ETH_DMARxDesc_FS)) {
            /* frame length includes the 4 byte FCS */
            size_t len = (st & ETH_DMARxDesc_FL) >> 16;
            if(len > 4) {
                len -= 4;
                if(len > max) len = max;
                memcpy(buf, (const uint8_t*)mac_rx_cur->Buffer1Addr, len);
                got = len;
            }
        }
        mac_rx_cur->Status = ETH_DMARxDesc_OWN;
        mac_rx_cur = (ETH_DMADESCTypeDef*)mac_rx_cur->Buffer2NextDescAddr;
    }
    /* receiver stopped because the ring was full: restart it */
    if(ETH->DMASR & ETH_DMASR_RBUS) {
        ETH->DMASR = ETH_DMASR_RBUS;
        ETH->DMARPDR = 0;
    }
    return got;
}

/* ---- board bring-up ----------------------------------------------------- */

void board_init(void) {
    RCC_APB2PeriphClockCmd(
        RCC_APB2Periph_AFIO | RCC_APB2Periph_GPIOA | RCC_APB2Periph_GPIOB | RCC_APB2Periph_GPIOC |
            RCC_APB2Periph_GPIOD | RCC_APB2Periph_GPIOE,
        ENABLE);

    /* free running system timer at the core clock */
    SystemCoreClockUpdate();
    cycles_per_ms = SystemCoreClock / 1000u;
    SysTick->CTLR = 0;
    SysTick->SR = 0;
    SysTick->CNT = 0;
    SysTick->CMP = 0xFFFFFFFFFFFFFFFFull;
    SysTick->CTLR = (1u << 0) | (1u << 2); /* enable, clock = HCLK, no interrupt */

    RCC_AHBPeriphClockCmd(RCC_AHBPeriph_RNG, ENABLE);
    RNG_Cmd(ENABLE);

    /* safe levels before the pins become outputs: module off, PHY in reset,
     * and every module pin low (a high level would back-power the module) */
    static const struct {
        GPIO_TypeDef* port;
        uint16_t pin;
    } outputs[] = {{BOARD_SFP_PWR_EN}, {BOARD_PHY_NRST}, {BOARD_RGB_PORT, BOARD_RGB_PIN},
                   {BOARD_SFP_TX_DIS}, {BOARD_SFP_RS0},  {BOARD_SFP_RS1}};
    for(size_t i = 0; i < sizeof(outputs) / sizeof(outputs[0]); i++) {
        GPIO_ResetBits(outputs[i].port, outputs[i].pin);
        pin_mode(outputs[i].port, outputs[i].pin, GPIO_Mode_Out_PP);
    }
    /* external pull-ups only: MOD_ABS to 3V3, RX_LOS/TX_FAULT to the module
     * supply (an internal pull-up would feed an unpowered module) */
    pin_mode(BOARD_SFP_MOD_ABS, GPIO_Mode_IN_FLOATING);
    pin_mode(BOARD_SFP_RX_LOS, GPIO_Mode_IN_FLOATING);
    pin_mode(BOARD_SFP_TX_FAULT, GPIO_Mode_IN_FLOATING);
    pin_mode(BOARD_SFP_FAULT, GPIO_Mode_IN_FLOATING);

    /* I2C: open drain, released (pulled up to the module supply on the board) */
    GPIO_SetBits(BOARD_SCL_PORT, BOARD_SCL_PIN);
    GPIO_SetBits(BOARD_SDA_PORT, BOARD_SDA_PIN);
    pin_mode(BOARD_SCL_PORT, BOARD_SCL_PIN, GPIO_Mode_Out_OD);
    pin_mode(BOARD_SDA_PORT, BOARD_SDA_PIN, GPIO_Mode_Out_OD);

    pin_mode(BOARD_VBUS, GPIO_Mode_IN_FLOATING); /* divider on the board */

    /* CC1/CC2 sense: ADC1, one conversion at a time, ADC clock 96 / 8 = 12 MHz */
    pin_mode(BOARD_CC1, GPIO_Mode_AIN);
    pin_mode(BOARD_CC2, GPIO_Mode_AIN);
    RCC_ADCCLKConfig(RCC_PCLK2_Div8);
    RCC_APB2PeriphClockCmd(RCC_APB2Periph_ADC1, ENABLE);
    ADC_InitTypeDef adc = {0};
    adc.ADC_Mode = ADC_Mode_Independent;
    adc.ADC_ScanConvMode = DISABLE;
    adc.ADC_ContinuousConvMode = DISABLE;
    adc.ADC_ExternalTrigConv = ADC_ExternalTrigConv_None;
    adc.ADC_DataAlign = ADC_DataAlign_Right;
    adc.ADC_NbrOfChannel = 1;
    ADC_Init(ADC1, &adc);
    ADC_Cmd(ADC1, ENABLE);
    ADC_ResetCalibration(ADC1);
    while(ADC_GetResetCalibrationStatus(ADC1)) {
    }
    ADC_StartCalibration(ADC1);
    while(ADC_GetCalibrationStatus(ADC1)) {
    }

    /* MDIO */
    GPIO_ResetBits(BOARD_MDC_PORT, BOARD_MDC_PIN);
    pin_mode(BOARD_MDC_PORT, BOARD_MDC_PIN, GPIO_Mode_Out_PP);
    pin_mode(BOARD_MDIO_PORT, BOARD_MDIO_PIN, GPIO_Mode_IPU);

    uart_init();
    usb_cdc_init(); /* stays off if the crystal failed (USB needs it) */
}
