#include "nuts_proto.h"

#define SLIP_END     0xC0
#define SLIP_ESC     0xDB
#define SLIP_ESC_END 0xDC
#define SLIP_ESC_ESC 0xDD

uint16_t np_crc16(const uint8_t* data, size_t len) {
    /* CRC-16/CCITT-FALSE: poly 0x1021, init 0xFFFF */
    uint16_t crc = 0xFFFF;
    for(size_t i = 0; i < len; i++) {
        crc ^= (uint16_t)(data[i] << 8);
        for(int b = 0; b < 8; b++) crc = (crc & 0x8000) ? (uint16_t)((crc << 1) ^ 0x1021) : (uint16_t)(crc << 1);
    }
    return crc;
}

static uint16_t crc_step(uint16_t crc, uint8_t byte) {
    crc ^= (uint16_t)(byte << 8);
    for(int b = 0; b < 8; b++) crc = (crc & 0x8000) ? (uint16_t)((crc << 1) ^ 0x1021) : (uint16_t)(crc << 1);
    return crc;
}

static bool put(uint8_t* out, size_t max, size_t* n, uint8_t byte) {
    if(byte == SLIP_END || byte == SLIP_ESC) {
        if(*n + 2 > max) return false;
        out[(*n)++] = SLIP_ESC;
        out[(*n)++] = byte == SLIP_END ? SLIP_ESC_END : SLIP_ESC_ESC;
    } else {
        if(*n + 1 > max) return false;
        out[(*n)++] = byte;
    }
    return true;
}

size_t np_encode(uint8_t* out, size_t max, uint8_t type, const void* payload, size_t len) {
    const uint8_t* p = payload;
    size_t n = 0;
    if(len > NP_MAX_PAYLOAD || max < 2) return 0;
    uint16_t crc = crc_step(0xFFFF, type);
    out[n++] = SLIP_END; /* leading END flushes line noise at the receiver */
    if(!put(out, max, &n, type)) return 0;
    for(size_t i = 0; i < len; i++) {
        crc = crc_step(crc, p[i]);
        if(!put(out, max, &n, p[i])) return 0;
    }
    if(!put(out, max, &n, (uint8_t)crc) || !put(out, max, &n, (uint8_t)(crc >> 8))) return 0;
    if(n + 1 > max) return 0;
    out[n++] = SLIP_END;
    return n;
}

void np_decoder_init(NpDecoder* d) {
    d->len = 0;
    d->esc = false;
    d->overflow = false;
}

bool np_decode(NpDecoder* d, uint8_t byte, uint8_t* type, const uint8_t** payload, size_t* len) {
    if(byte == SLIP_END) {
        bool ok = false;
        if(!d->overflow && !d->esc && d->len >= 3) {
            uint16_t want = (uint16_t)(d->buf[d->len - 2] | (d->buf[d->len - 1] << 8));
            if(np_crc16(d->buf, d->len - 2) == want) {
                *type = d->buf[0];
                *payload = d->buf + 1;
                *len = d->len - 3;
                ok = true;
            }
        }
        d->len = 0;
        d->esc = false;
        d->overflow = false;
        return ok;
    }
    if(d->esc) {
        d->esc = false;
        if(byte == SLIP_ESC_END)
            byte = SLIP_END;
        else if(byte == SLIP_ESC_ESC)
            byte = SLIP_ESC;
        else
            d->overflow = true; /* protocol violation: discard the frame */
    } else if(byte == SLIP_ESC) {
        d->esc = true;
        return false;
    }
    if(d->len < sizeof(d->buf))
        d->buf[d->len++] = byte;
    else
        d->overflow = true;
    return false;
}

const char* np_task_name(uint8_t task) {
    switch(task) {
    case NpTaskSelfTest: return "Self Test";
    case NpTaskSfp: return "SFP Info";
    case NpTaskLink: return "Link";
    case NpTaskTdr: return "TDR";
    case NpTaskBer: return "BER";
    case NpTaskBlink: return "Port Blinker";
    case NpTaskNeighbor: return "Switch Info";
    case NpTaskIp: return "IP Config";
    case NpTaskPing: return "Ping";
    case NpTaskExtIp: return "External IP";
    case NpTaskSniffer: return "Sniffer";
    case NpTaskRemote: return "Remote";
    case NpTaskBringup: return "Bring-up Test";
    case NpTaskLoss: return "Packet Loss";
    case NpTaskRunAll: return "Run All";
    case NpTaskBert10g: return "10G BERT";
    case NpTaskRfSweep: return "Crosstalk";
    case NpTaskNoisePsd: return "Noise";
    case NpTaskLlmDump: return "LLM Dump";
    case NpTaskDns: return "DNS";
    case NpTaskWatch: return "Watch";
    default: return "";
    }
}

const char* np_xtalk_pair(uint8_t i) {
    static const char* const n[6] = {"A-B", "A-C", "A-D", "B-C", "B-D", "C-D"};
    return i < 6u ? n[i] : "?";
}

void np_settings_default(NpSettings* s) {
    static const NpSettings d = {
        .cfg =
            {
                .ip = {192, 168, 1, 250},
                .mask = {255, 255, 255, 0},
                .gw = {192, 168, 1, 1},
                .dns = {1, 1, 1, 1},
                .nvp_pct = 66,
                .ber_speeds = NP_SPD_ALL,
                .ber_seconds = 10,
                .blink_ms = 3500,
                .run_all_mask = NP_TEST_DEFAULT_RUN_ALL,
                .speed_mask = NP_SPD_ALL,
            },
        .hold_min = 5,
        .boot_anim = NpBootScanner,
        .led_bright = 16,
    };
    *s = d;
}
