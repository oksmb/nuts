/**
 * SFP / SFP+ module access over the cage's I2C bus.
 *
 * Management of the module in the cage: identification, optical
 * diagnostics, and access to the registers of the PHY inside a copper
 * module. (Traffic uses the module's serial data pins and the MAC.)
 *
 *  - 0x50 (A0h)  ID EEPROM: vendor, part number, type
 *  - 0x51 (A2h)  digital diagnostics (optical modules), RollBall MDIO bridge
 *  - 0x56        the PHY's MDIO registers on most copper modules
 */
#pragma once

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    uint8_t identifier; /* 0x03 = SFP/SFP+ */
    uint8_t connector;
    uint8_t compliance[8]; /* EEPROM bytes 3..10 */
    uint16_t bitrate_mbps;
    char vendor[17];
    char part[17];
    char rev[5];
    char serial[17];
    bool copper; /* 1000BASE-T or 10GBASE-T style module */
    bool has_dom;
    int16_t rx_fair_x10, rx_poor_x10; /* optical: received light (0.1 dBm) below which it is low, too low */
    bool hidden_dom; /* live SFF-8472 DOM found at 0x51 despite A0h[92] bit 6 == 0 */
} SfpInfo;

typedef struct {
    int16_t temp_c_x10;
    uint16_t vcc_mv;
    uint16_t tx_bias_ua;
    int16_t tx_dbm_x10; /* INT16_MIN if no light */
    int16_t rx_dbm_x10;
} SfpDom;

typedef enum {
    SfpMdioNone,
    SfpMdioC22, /* clause 22 registers at 0x56 (88E1111 style 1G modules) */
    SfpMdioC45, /* clause 45 at 0x56 (repeated-start read, bit 5 = 1) */
    SfpMdioC45Bit5, /* clause 45 at 0x56 (88X3310: bit 5 = 1 STOP-read, bit 5 = 0 write) */
    SfpMdioRollball, /* clause 45 through the RollBall bridge at 0x51 page 3 */
} SfpMdio;

bool sfp_present(void);
bool sfp_read_info(SfpInfo* info);
bool sfp_read_dom(SfpDom* dom);

/** Find out how the PHY inside the module can be reached. */
SfpMdio sfp_mdio_detect(void);

/** devad is ignored for clause 22. */
bool sfp_mdio_read(SfpMdio mode, uint8_t devad, uint16_t reg, uint16_t* value);
bool sfp_mdio_write(SfpMdio mode, uint8_t devad, uint16_t reg, uint16_t value);

/* for the console's debug commands: unlock RollBall access; the command byte last read
 * back (0x04 done, anything else: still busy or not a RollBall module) */
bool sfp_rollball_unlock(void);
uint8_t sfp_rollball_status(void);
/* Safety guard for Wiitek "V10" (Marvell OUI 0x002B over RollBall): blocks any RollBall
 * read/write whose low register byte is 0x64 (which triggers persistent IAP bootloader). */
void sfp_rollball_guard_xx64(bool enable);
bool sfp_rollball_guard_xx64_on(void);

/* what the last sfp_mdio_detect saw, for a report when it found nothing: " RB" and per
 * try U (unlock refused), P/D/C (page, data, command write refused), Txx (never done,
 * last status xx), R (result read refused), Ixxxx (implausible ID); " 56" and the clause 22
 * and clause 45 ID registers there */
const char* sfp_probe_trace(void);

#ifdef __cplusplus
}
#endif
