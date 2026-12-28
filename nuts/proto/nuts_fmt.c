#include "nuts_fmt.h"
#include "nuts_proto.h"

#include <stdio.h>
#include <string.h>

void nuts_fmt_ip(char* buf, size_t size, const uint8_t ip[4]) {
    snprintf(buf, size, "%u.%u.%u.%u", ip[0], ip[1], ip[2], ip[3]);
}

void nuts_fmt_ber(char* buf, size_t size, uint64_t errors, uint64_t bits) {
    if(bits == 0) {
        snprintf(buf, size, "n/a");
        return;
    }
    /* Integer-only scientific notation: value = num / bits. */
    uint64_t num = errors ? errors : 3; /* rule of three for the zero-error bound */
    int exp = 0;
    /* scale num up until num / bits has two significant digits (10..99) */
    while(num / bits < 10 && exp > -30) {
        if(num > UINT64_MAX / 10) {
            bits /= 10;
            if(bits == 0) bits = 1;
        } else {
            num *= 10;
        }
        exp--;
    }
    uint64_t q = num / bits;
    while(q >= 100) {
        q /= 10;
        exp++;
    }
    /* q is 10..99 meaning q/10 * 10^(exp+1) */
    snprintf(
        buf, size, "%s%u.%ue%d", errors ? "" : "<", (unsigned)(q / 10), (unsigned)(q % 10), exp + 1);
}

const char* nuts_fmt_count(char* buf, size_t size, uint32_t n) {
    char t[14]; /* "4,294,967,295", from the end */
    size_t k = sizeof(t);
    t[--k] = 0;
    for(unsigned digit = 0; digit == 0 || n; digit++, n /= 10u) {
        if(digit && digit % 3u == 0) t[--k] = ',';
        t[--k] = (char)('0' + n % 10u);
    }
    snprintf(buf, size, "%s", t + k);
    return buf;
}

void nuts_fmt_bytes(char* buf, size_t size, uint32_t bytes) {
    if(bytes < 1000) {
        snprintf(buf, size, "%uB", (unsigned)bytes);
    } else if(bytes < 1024u * 1000u) {
        unsigned t = (unsigned)((uint64_t)bytes * 10 / 1024);
        snprintf(buf, size, "%u.%uK", t / 10, t % 10);
    } else {
        unsigned t = (unsigned)((uint64_t)bytes * 10 / 1048576);
        snprintf(buf, size, "%u.%uM", t / 10, t % 10);
    }
}

void nuts_fmt_rtt(char* buf, size_t size, uint32_t us) {
    if(us < 10000) {
        snprintf(buf, size, "%u.%02ums", (unsigned)(us / 1000), (unsigned)((us % 1000) / 10));
    } else if(us < 100000) {
        snprintf(buf, size, "%u.%ums", (unsigned)(us / 1000), (unsigned)((us % 1000) / 100));
    } else {
        snprintf(buf, size, "%ums", (unsigned)(us / 1000));
    }
}

uint8_t nuts_mask_to_prefix(const uint8_t mask[4]) {
    uint8_t n = 0;
    for(int i = 0; i < 4; i++) {
        for(int b = 7; b >= 0; b--) {
            if(mask[i] & (1u << b))
                n++;
            else
                return n;
        }
    }
    return n;
}

const char* np_speed_name(uint16_t mbps) {
    switch(mbps) {
    case 10:
        return "10M";
    case 100:
        return "100M";
    case 1000:
        return "1G";
    case 2500:
        return "2.5G";
    case 5000:
        return "5G";
    case 10000:
        return "10G";
    default:
        return "?";
    }
}

void np_speeds_text(char* buf, size_t size, uint32_t mask) {
    static const struct {
        uint32_t bits;
        const char* name;
    } names[] = {
        {NP_SPD_10H | NP_SPD_10F, "10"},
        {NP_SPD_100H | NP_SPD_100F, "100"},
        {NP_SPD_1000H | NP_SPD_1000F, "1G"},
        {NP_SPD_2500, "2.5G"},
        {NP_SPD_5000, "5G"},
        {NP_SPD_10000, "10G"},
    };
    buf[0] = 0;
    for(size_t i = 0; i < sizeof(names) / sizeof(names[0]); i++) {
        if(!(mask & names[i].bits)) continue;
        size_t len = strlen(buf);
        snprintf(buf + len, size - len, "%s%s", len ? " " : "", names[i].name);
    }
    if(buf[0] == 0) snprintf(buf, size, "-");
}
