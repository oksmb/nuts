/**
 * Nuts board, revisions A to C: pin assignment of the CH32V307WCU6 co-processor
 * (QFN-68). Keep in sync with docs/HARDWARE.md 4.2.
 *
 * Fixed by the MCU (gigabit MAC in RGMII mode; WCH datasheet V3.9 alternate
 * function table, QFN-68 pin numbers in brackets):
 *   out: PA2 GTXC [16]  PA3 TXEN [19]  PA7 TXD0 [23]  PC4 TXD1 [24]
 *        PC5 TXD2 [25]  PB0 TXD3 [26]
 *   in:  PC0 RXC [8]    PC1 RXCTL [9]  PC2 RXD0 [10]  PC3 RXD1 [11]
 *        PA0 RXD2 [14]  PA1 RXD3 [15]  (PB1 [27], the 125 MHz reference
 *        input: Rev A only; open on Rev C, the MAC runs from PLL3)
 *   PB12 MDC [35], PB13 MDIO [36]: the MAC's RGMII management pins
 *
 * Single pins are given as "port, pin" so they expand straight into the
 * GPIO library calls: GPIO_SetBits(BOARD_LED_LINK).
 */
#pragma once

/* Clock: 25 MHz crystal on OSC_IN/OUT [5/6], core at 96 MHz (system_nuts.c) */

/* host UART (USART1) */
#define BOARD_UART_TX_PORT GPIOA /* PA9  -> Flipper pin 14 (RX) */
#define BOARD_UART_TX_PIN  GPIO_Pin_9
#define BOARD_UART_RX_PORT GPIOA /* PA10 <- Flipper pin 13 (TX) */
#define BOARD_UART_RX_PIN  GPIO_Pin_10

/* SFP cage management, bit-banged I2C with external 4.7k pull-ups.
 * PB10/PB11 [29/30] are also the hardware I2C2 pins. (PB6/PB7 are avoided:
 * they are the high-speed USB pins.) */
#define BOARD_SCL_PORT GPIOB
#define BOARD_SCL_PIN  GPIO_Pin_10
#define BOARD_SDA_PORT GPIOB
#define BOARD_SDA_PIN  GPIO_Pin_11

/* bridge PHY management, bit-banged MDIO on the MAC's own MDC/MDIO pins */
#define BOARD_MDC_PORT  GPIOB
#define BOARD_MDC_PIN   GPIO_Pin_12
#define BOARD_MDIO_PORT GPIOB
#define BOARD_MDIO_PIN  GPIO_Pin_13

/* module control, [37..43] in the cage's low-speed pin order */
#define BOARD_SFP_TX_FAULT GPIOB, GPIO_Pin_14 /* in [37] */
#define BOARD_SFP_TX_DIS   GPIOB, GPIO_Pin_15 /* out [38]: TX_DISABLE */
#define BOARD_SFP_MOD_ABS  GPIOC, GPIO_Pin_6  /* in [39]: low = module present */
#define BOARD_SFP_RS0      GPIOC, GPIO_Pin_7  /* out [40]: rate select, low (1.25 GBd) */
#define BOARD_SFP_RX_LOS   GPIOC, GPIO_Pin_8  /* in [41]: high = loss of signal */
#define BOARD_SFP_RS1      GPIOC, GPIO_Pin_9  /* out [42]: rate select, low (1.25 GBd) */
#define BOARD_SFP_PWR_EN   GPIOA, GPIO_Pin_8  /* out [43]: load switch enable, high = on */
#define BOARD_SFP_FAULT    GPIOA, GPIO_Pin_15 /* in  [53]: U4 TPS2553 FAULT (active low on OC) */

#define BOARD_PHY_NRST   GPIOD, GPIO_Pin_8  /* out [33]: bridge PHY reset, low = reset */
/* Rev C: five addressable RGB LEDs (Wurth 1312020030000 WL-ICLED, on 3.3 V) chained from PB8 [64].
 * Rev A/B had two single-colour LEDs on PE0 [66] and PB9 [65], now unconnected. */
#define BOARD_RGB_PORT   GPIOB
#define BOARD_RGB_PIN    GPIO_Pin_8

/* USB-C: VBUS present (10k/20k divider), CC1/CC2 through 1k to ADC6/ADC4,
 * USB HS data on PB6/PB7 [61/62] */
#define BOARD_VBUS     GPIOB, GPIO_Pin_5 /* in [60] */
#define BOARD_CC1      GPIOA, GPIO_Pin_6 /* analog [22] */
#define BOARD_CC2      GPIOA, GPIO_Pin_4 /* analog [20] */
#define BOARD_CC1_ADC  ADC_Channel_6
#define BOARD_CC2_ADC  ADC_Channel_4
