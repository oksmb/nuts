/** Small formatting helpers shared by the board and the Flipper app (pure C, unit-tested). */
#pragma once

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/** "192.168.1.1" */
void nuts_fmt_ip(char* buf, size_t size, const uint8_t ip[4]);

/** Bit error rate as "1.2e-7"; with zero errors the 95% confidence upper
 * bound "<3.0e-10" (rule of three); "n/a" if no bits were observed. */
void nuts_fmt_ber(char* buf, size_t size, uint64_t errors, uint64_t bits);

/** A count with its thousands apart: "8,369,473"; returns buf. */
const char* nuts_fmt_count(char* buf, size_t size, uint32_t n);

/** "999B", "15.0K", "3.5M" */
void nuts_fmt_bytes(char* buf, size_t size, uint32_t bytes);

/** Round trip time from microseconds: "0.42ms", "12.3ms", "250ms" */
void nuts_fmt_rtt(char* buf, size_t size, uint32_t us);

/** Number of leading one bits in a netmask. */
uint8_t nuts_mask_to_prefix(const uint8_t mask[4]);

/** "10M" .. "10G", "?" */
const char* np_speed_name(uint16_t mbps);

/** The speeds of an NP_SPD_* mask: "10 100 1G", "-" for none. */
void np_speeds_text(char* buf, size_t size, uint32_t mask);

#ifdef __cplusplus
}
#endif
