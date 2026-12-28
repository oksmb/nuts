/**
 * WCH-ISP v2.x UART bootloader protocol for CH32V30x (CH32V307WCU6).
 *
 * Pure C11 with zero Flipper/OS dependencies so it compiles both inside the
 * Flipper Zero app and inside the host unit-test suite (tests/test_main.c).
 */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* WCH-ISP UART framing constants */
#define WCH_ISP_REQ_H0 0x57u
#define WCH_ISP_REQ_H1 0xABu
#define WCH_ISP_RSP_H0 0x55u
#define WCH_ISP_RSP_H1 0xAAu

/* WCH-ISP command IDs */
#define WCH_CMD_IDENTIFY     0xA1u
#define WCH_CMD_ISP_END      0xA2u
#define WCH_CMD_ISP_KEY      0xA3u
#define WCH_CMD_ERASE        0xA4u
#define WCH_CMD_PROGRAM      0xA5u
#define WCH_CMD_VERIFY       0xA6u
#define WCH_CMD_READ_CONFIG  0xA7u
#define WCH_CMD_WRITE_CONFIG 0xA8u

/* Config bit masks */
#define WCH_CFG_MASK_OPTS 0x07u /* RDPR/USER + DATA + WRP (12 bytes) */
#define WCH_CFG_MASK_ALL  0x1Fu /* OPTS + BTVER + UID (24 bytes) */

/* CH32V30x family device type & protocol sizing */
#define WCH_DEV_TYPE_CH32V30X 0x17u
#define WCH_ISP_CHUNK_SIZE    56u
#define WCH_ISP_SECTOR_SIZE   1024u
#define WCH_ISP_MIN_SECTORS   8u
#define WCH_ISP_KEY_SEED_LEN  30u
#define WCH_ISP_BAUD          115200u

typedef enum {
    WchIspStageProbe = 0,
    WchIspStageUnprotect,
    WchIspStageErase,
    WchIspStageProgram,
    WchIspStageVerify,
    WchIspStageReset,
} WchIspStage;

typedef struct {
    uint8_t cmd;
    uint8_t status;
    uint16_t len;
    uint8_t payload[64];
} WchIspResp;

typedef struct {
    void* ctx;
    /** Transmit len bytes over UART (115200 8N1) and flush. */
    void (*tx)(void* ctx, const uint8_t* data, size_t len);
    /** Read 1 byte within timeout_ms; return false on timeout. */
    bool (*rx_byte)(void* ctx, uint8_t* out, uint32_t timeout_ms);
    /** Discard any buffered RX bytes. */
    void (*flush_rx)(void* ctx);
    /** Sleep for ms milliseconds. */
    void (*delay_ms)(void* ctx, uint32_t ms);
    /** Read len firmware bytes starting at offset (zero-padded past fw_size). */
    bool (*read_fw)(void* ctx, uint32_t offset, uint8_t* buf, size_t len);
    /** Optional progress callback (done/total bytes or 0/0 for indeterminate). */
    void (*progress)(void* ctx, WchIspStage stage, uint32_t done, uint32_t total);
    /** Optional cancellation check (polled before destructive steps). */
    bool (*cancelled)(void* ctx);
} WchIspIo;

typedef struct {
    bool ok;
    uint8_t chip_id;
    uint8_t device_type;
    uint8_t btver[4];
    uint8_t uid[8];
    uint32_t bytes_written;
    char chip_name[20];
    char error[64];
} WchIspResult;

/** Encode one WCH-ISP UART request frame into out[0..cap-1]. Returns frame length or 0. */
size_t wch_isp_encode_frame(
    uint8_t* out,
    size_t cap,
    uint8_t cmd,
    const uint8_t* payload,
    uint16_t len);

/** Compute the 8-byte WCH-ISP XOR key (for all-zero key seed) and return its 1-byte checksum. */
uint8_t wch_isp_calc_xor_key(const uint8_t uid[8], uint8_t chip_id, uint8_t key_out[8]);

/** Verify CH32V30x 8-byte chip UID integrity (le16[0]+le16[1]+le16[2] == le16[3]). */
bool wch_isp_verify_uid(const uint8_t uid[8]);

/** Human-readable chip name for a CH32V30x (chip_id, device_type) pair. */
const char* wch_isp_chip_name(uint8_t chip_id, uint8_t device_type);

/** Available code flash size in bytes decoded from CH32V30x USER option byte SRAM_CODE_MODE. */
uint32_t wch_isp_flash_limit(uint8_t user_byte);

/**
 * Run the full CH32V30x WCH-ISP UART flash sequence:
 *   IDENTIFY -> READ_CONFIG -> (UNPROTECT if needed) -> ERASE -> PROGRAM -> VERIFY -> ISP_END.
 * Caller must have already booted the MCU with BOOT0=HIGH, NRST pulsed, UART at 115200 8N1.
 */
bool wch_isp_flash(const WchIspIo* io, uint32_t fw_size, WchIspResult* res);
