#include "wch_isp.h"

#include <stdio.h>
#include <string.h>

static uint16_t rd_le16(const uint8_t* p) {
    return (uint16_t)p[0] | ((uint16_t)p[1] << 8);
}

static void wr_le16(uint8_t* p, uint16_t v) {
    p[0] = (uint8_t)(v & 0xFFu);
    p[1] = (uint8_t)((v >> 8) & 0xFFu);
}

static void wr_le32(uint8_t* p, uint32_t v) {
    p[0] = (uint8_t)(v & 0xFFu);
    p[1] = (uint8_t)((v >> 8) & 0xFFu);
    p[2] = (uint8_t)((v >> 16) & 0xFFu);
    p[3] = (uint8_t)((v >> 24) & 0xFFu);
}

size_t wch_isp_encode_frame(
    uint8_t* out,
    size_t cap,
    uint8_t cmd,
    const uint8_t* payload,
    uint16_t len) {
    size_t total = (size_t)len + 6u; /* 0x57 0xAB cmd len_lo len_hi payload... sum */
    if(!out || cap < total) return 0;

    out[0] = WCH_ISP_REQ_H0;
    out[1] = WCH_ISP_REQ_H1;
    out[2] = cmd;
    wr_le16(&out[3], len);
    if(len > 0 && payload) memcpy(&out[5], payload, len);

    uint8_t sum = 0;
    for(size_t i = 2; i < 5u + len; i++) sum = (uint8_t)(sum + out[i]);
    out[5u + len] = sum;
    return total;
}

uint8_t wch_isp_calc_xor_key(const uint8_t uid[8], uint8_t chip_id, uint8_t key_out[8]) {
    uint8_t s = 0;
    for(int i = 0; i < 8; i++) s = (uint8_t)(s + uid[i]);
    for(int i = 0; i < 7; i++) key_out[i] = s;
    key_out[7] = (uint8_t)(s + chip_id);

    uint8_t cksum = 0;
    for(int i = 0; i < 8; i++) cksum = (uint8_t)(cksum + key_out[i]);
    return cksum;
}

bool wch_isp_verify_uid(const uint8_t uid[8]) {
    uint16_t sum = (uint16_t)(rd_le16(&uid[0]) + rd_le16(&uid[2]) + rd_le16(&uid[4]));
    return sum == rd_le16(&uid[6]);
}

const char* wch_isp_chip_name(uint8_t chip_id, uint8_t device_type) {
    if(device_type != WCH_DEV_TYPE_CH32V30X) return "Unknown MCU";
    switch(chip_id) {
    case 0x73u: return "CH32V307WCU6";
    case 0x70u: return "CH32V307VCT6";
    case 0x71u: return "CH32V307RCT6";
    case 0x50u: return "CH32V305RBT6";
    case 0x30u: return "CH32V303VCT6";
    case 0x31u: return "CH32V303RCT6";
    case 0x32u: return "CH32V303RBT6";
    case 0x33u: return "CH32V303CBT6";
    default: return "CH32V30x";
    }
}

uint32_t wch_isp_flash_limit(uint8_t user_byte) {
    /* CH32V30x USER[7:6] = SRAM_CODE_MODE:
     *   0b00: 192 KB Flash / 128 KB RAM
     *   0b01: 224 KB Flash /  96 KB RAM
     *   0b10: 256 KB Flash /  64 KB RAM
     *   0b11: 288 KB Flash /  32 KB RAM
     * (chips on our Rev C boards came set to 0b10) */
    static const uint32_t kb[4] = {192u, 224u, 256u, 288u};
    return kb[(user_byte >> 6) & 3u] * 1024u;
}

static bool isp_recv(const WchIspIo* io, WchIspResp* resp, uint32_t timeout_ms) {
    memset(resp, 0, sizeof(*resp));

    /* Sync on [0x55, 0xAA], tolerating up to 16 stray glitch bytes after reset */
    bool saw_h0 = false;
    bool synced = false;
    for(unsigned tries = 0; tries < 20u; tries++) {
        uint8_t b = 0;
        if(!io->rx_byte(io->ctx, &b, tries == 0 ? timeout_ms : 150u)) return false;
        if(saw_h0 && b == WCH_ISP_RSP_H1) {
            synced = true;
            break;
        }
        saw_h0 = (b == WCH_ISP_RSP_H0);
    }
    if(!synced) return false;

    uint8_t hdr[4];
    for(int i = 0; i < 4; i++) {
        if(!io->rx_byte(io->ctx, &hdr[i], 250u)) return false;
    }

    uint16_t len = rd_le16(&hdr[2]);
    if(len == 0 || len > sizeof(resp->payload)) return false;

    uint8_t sum = (uint8_t)(hdr[0] + hdr[1] + hdr[2] + hdr[3]);
    for(uint16_t i = 0; i < len; i++) {
        if(!io->rx_byte(io->ctx, &resp->payload[i], 250u)) return false;
        sum = (uint8_t)(sum + resp->payload[i]);
    }

    uint8_t rx_sum = 0;
    if(!io->rx_byte(io->ctx, &rx_sum, 250u)) return false;
    if(rx_sum != sum) return false;

    resp->cmd = hdr[0];
    resp->status = hdr[1];
    resp->len = len;
    return true;
}

static bool isp_xfer(
    const WchIspIo* io,
    uint8_t cmd,
    const uint8_t* payload,
    uint16_t len,
    WchIspResp* resp,
    uint32_t timeout_ms) {
    uint8_t frame[80];
    size_t n = wch_isp_encode_frame(frame, sizeof(frame), cmd, payload, len);
    if(n == 0) return false;

    io->tx(io->ctx, frame, n);
    if(!isp_recv(io, resp, timeout_ms)) return false;
    if(resp->cmd != cmd) return false;
    return (resp->status == 0x00u || resp->status == 0x82u);
}

static void isp_fail(WchIspResult* res, const char* msg) {
    res->ok = false;
    snprintf(res->error, sizeof(res->error), "%s", msg);
}

static bool isp_send_key(const WchIspIo* io, uint8_t expected_cksum) {
    uint8_t seed[WCH_ISP_KEY_SEED_LEN];
    memset(seed, 0, sizeof(seed));
    WchIspResp resp;
    if(!isp_xfer(io, WCH_CMD_ISP_KEY, seed, sizeof(seed), &resp, 1000u)) return false;
    return resp.len >= 1u && resp.payload[0] == expected_cksum;
}

static bool isp_chunk_op(
    const WchIspIo* io,
    uint8_t cmd,
    uint32_t addr,
    const uint8_t* plain,
    size_t len,
    const uint8_t key[8],
    uint32_t timeout_ms) {
    if(len > WCH_ISP_CHUNK_SIZE) return false;
    uint8_t body[5u + WCH_ISP_CHUNK_SIZE];
    wr_le32(&body[0], addr);
    body[4] = (uint8_t)((addr >> 3) ^ 0x5Au); /* padding byte */
    for(size_t i = 0; i < len; i++) body[5u + i] = (uint8_t)(plain[i] ^ key[i % 8u]);

    WchIspResp resp;
    if(!isp_xfer(io, cmd, body, (uint16_t)(5u + len), &resp, timeout_ms)) return false;
    return resp.len >= 1u && resp.payload[0] == 0x00u;
}

static bool isp_read_padded(
    const WchIspIo* io,
    uint32_t offset,
    uint32_t fw_size,
    uint8_t* buf,
    size_t len) {
    if(offset >= fw_size) {
        memset(buf, 0, len);
        return true;
    }
    uint32_t avail = fw_size - offset;
    size_t take = avail < (uint32_t)len ? (size_t)avail : len;
    if(!io->read_fw(io->ctx, offset, buf, take)) return false;
    if(take < len) memset(buf + take, 0, len - take);
    return true;
}

bool wch_isp_flash(const WchIspIo* io, uint32_t fw_size, WchIspResult* res) {
    if(!io || !res || !io->tx || !io->rx_byte || !io->flush_rx || !io->delay_ms || !io->read_fw)
        return false;

    memset(res, 0, sizeof(*res));
    if(fw_size == 0) {
        isp_fail(res, "Firmware file is empty");
        return false;
    }

    uint32_t padded = (fw_size + (WCH_ISP_SECTOR_SIZE - 1u)) & ~(WCH_ISP_SECTOR_SIZE - 1u);

    /* 1. IDENTIFY (retry up to 6 times while ROM bootloader wakes up) */
    if(io->progress) io->progress(io->ctx, WchIspStageProbe, 0, 0);
    static const uint8_t ident_req[18] = {
        0x00u, 0x00u, 'M', 'C', 'U', ' ', 'I', 'S', 'P', ' ', '&', ' ', 'W', 'C', 'H', '.', 'C', 'N',
    };
    WchIspResp resp;
    bool found = false;
    for(int attempt = 0; attempt < 6; attempt++) {
        if(io->cancelled && io->cancelled(io->ctx)) {
            isp_fail(res, "Cancelled");
            return false;
        }
        io->flush_rx(io->ctx);
        if(isp_xfer(io, WCH_CMD_IDENTIFY, ident_req, sizeof(ident_req), &resp, 400u) &&
           resp.len >= 2u) {
            found = true;
            break;
        }
        io->delay_ms(io->ctx, 120u);
    }
    if(!found) {
        isp_fail(res, "No ISP answer (check GPIO/5V)");
        return false;
    }

    res->chip_id = resp.payload[0];
    res->device_type = resp.payload[1];
    snprintf(
        res->chip_name,
        sizeof(res->chip_name),
        "%s",
        wch_isp_chip_name(res->chip_id, res->device_type));

    if(res->device_type != WCH_DEV_TYPE_CH32V30X) {
        snprintf(
            res->error,
            sizeof(res->error),
            "Wrong MCU type 0x%02X (id 0x%02X)",
            res->device_type,
            res->chip_id);
        return false;
    }

    /* 2. READ_CONFIG (0x1F): option bytes, BTVER, 8-byte UID */
    uint8_t rc_all[2] = {WCH_CFG_MASK_ALL, 0x00u};
    if(!isp_xfer(io, WCH_CMD_READ_CONFIG, rc_all, sizeof(rc_all), &resp, 1000u) ||
       resp.len < 26u) {
        isp_fail(res, "READ_CONFIG failed");
        return false;
    }

    uint8_t rdpr = resp.payload[2];
    uint8_t user = resp.payload[4];
    bool wrp_locked = (resp.payload[10] != 0xFFu || resp.payload[11] != 0xFFu ||
                       resp.payload[12] != 0xFFu || resp.payload[13] != 0xFFu);
    memcpy(res->btver, &resp.payload[14], 4u);
    memcpy(res->uid, &resp.payload[18], 8u);

    if(!wch_isp_verify_uid(res->uid)) {
        isp_fail(res, "Chip UID checksum invalid");
        return false;
    }

    uint32_t max_flash = wch_isp_flash_limit(user);
    if(padded > max_flash) {
        snprintf(
            res->error,
            sizeof(res->error),
            "Image %lu KB > flash %lu KB",
            (unsigned long)(padded / 1024u),
            (unsigned long)(max_flash / 1024u));
        return false;
    }

    /* the firmware is linked for 64 KB of RAM (fw/ch32v307/nuts.ld): the one setting with
     * less would hang at boot */
    if((user >> 6) == 3u) {
        isp_fail(res, "Chip set to 32 KB RAM");
        return false;
    }

    /* 3. Unprotect code flash if RDPR or WRP is locked (preserves USER/SRAM_CODE_MODE) */
    if(rdpr != 0xA5u || wrp_locked) {
        if(io->progress) io->progress(io->ctx, WchIspStageUnprotect, 0, 0);
        uint8_t wc[14];
        wc[0] = WCH_CFG_MASK_OPTS;
        wc[1] = 0x00u;
        memcpy(&wc[2], &resp.payload[2], 12u);
        wc[2] = 0xA5u;
        wc[3] = 0x5Au;
        wc[10] = 0xFFu;
        wc[11] = 0xFFu;
        wc[12] = 0xFFu;
        wc[13] = 0xFFu;
        if(!isp_xfer(io, WCH_CMD_WRITE_CONFIG, wc, sizeof(wc), &resp, 2000u)) {
            isp_fail(res, "Flash unprotect failed");
            return false;
        }
        io->delay_ms(io->ctx, 200u);
    }

    if(io->cancelled && io->cancelled(io->ctx)) {
        isp_fail(res, "Cancelled");
        return false;
    }

    /* 4. ERASE code flash sectors (1 KB each; min 8 sectors) */
    uint32_t sectors = padded / WCH_ISP_SECTOR_SIZE + 1u;
    uint32_t max_sectors = max_flash / WCH_ISP_SECTOR_SIZE;
    if(sectors < WCH_ISP_MIN_SECTORS) sectors = WCH_ISP_MIN_SECTORS;
    if(sectors > max_sectors) sectors = max_sectors;

    if(io->progress) io->progress(io->ctx, WchIspStageErase, 0, sectors * WCH_ISP_SECTOR_SIZE);
    uint8_t erase_req[4];
    wr_le32(erase_req, sectors);
    if(!isp_xfer(io, WCH_CMD_ERASE, erase_req, sizeof(erase_req), &resp, 5000u)) {
        isp_fail(res, "Flash erase failed");
        return false;
    }
    io->delay_ms(io->ctx, 600u);

    /* 5. PROGRAM code flash (56-byte XOR-encrypted chunks + empty commit packet) */
    uint8_t key[8];
    uint8_t key_cksum = wch_isp_calc_xor_key(res->uid, res->chip_id, key);
    if(!isp_send_key(io, key_cksum)) {
        isp_fail(res, "ISP_KEY handshake failed");
        return false;
    }

    uint8_t chunk[WCH_ISP_CHUNK_SIZE];
    uint32_t addr = 0;
    while(addr < padded) {
        size_t n = (padded - addr) < WCH_ISP_CHUNK_SIZE ? (size_t)(padded - addr) : WCH_ISP_CHUNK_SIZE;
        if(!isp_read_padded(io, addr, fw_size, chunk, n)) {
            isp_fail(res, "SD card read failed");
            return false;
        }
        if(!isp_chunk_op(io, WCH_CMD_PROGRAM, addr, chunk, n, key, 1000u)) {
            snprintf(res->error, sizeof(res->error), "Write failed @ 0x%05lX", (unsigned long)addr);
            return false;
        }
        addr += (uint32_t)n;
        if(io->progress) io->progress(io->ctx, WchIspStageProgram, addr, padded);
    }

    /* Mandatory trailing empty PROGRAM command to commit final flash buffer */
    if(!isp_chunk_op(io, WCH_CMD_PROGRAM, addr, chunk, 0u, key, 1000u)) {
        isp_fail(res, "Final flash commit failed");
        return false;
    }
    io->delay_ms(io->ctx, 300u);

    /* 6. VERIFY every programmed chunk */
    if(!isp_send_key(io, key_cksum)) {
        isp_fail(res, "Verify ISP_KEY failed");
        return false;
    }
    addr = 0;
    while(addr < padded) {
        size_t n = (padded - addr) < WCH_ISP_CHUNK_SIZE ? (size_t)(padded - addr) : WCH_ISP_CHUNK_SIZE;
        if(!isp_read_padded(io, addr, fw_size, chunk, n)) {
            isp_fail(res, "SD read failed (verify)");
            return false;
        }
        if(!isp_chunk_op(io, WCH_CMD_VERIFY, addr, chunk, n, key, 1000u)) {
            snprintf(res->error, sizeof(res->error), "Verify mismatch @ 0x%05lX", (unsigned long)addr);
            return false;
        }
        addr += (uint32_t)n;
        if(io->progress) io->progress(io->ctx, WchIspStageVerify, addr, padded);
    }

    /* 7. ISP_END (best-effort; caller will also pull BOOT0 low and pulse NRST) */
    if(io->progress) io->progress(io->ctx, WchIspStageReset, padded, padded);
    uint8_t end_req[1] = {0x01u};
    (void)isp_xfer(io, WCH_CMD_ISP_END, end_req, sizeof(end_req), &resp, 250u);

    res->bytes_written = fw_size;
    res->ok = true;
    return true;
}
