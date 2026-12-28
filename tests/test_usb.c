/* Host tests for the board's USB serial port: the descriptors (walked the way a host
 * walks them) and the arbitration between the Flipper and a laptop. */
#include <stdio.h>
#include <string.h>

#include "../fw/ch32v307/hostlink.h"
#include "../fw/ch32v307/usb_desc.h"

static int checks, fails;
#define CHECK(c)                                                          \
    do {                                                                  \
        checks++;                                                         \
        if(!(c)) {                                                        \
            fails++;                                                      \
            printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c);           \
        }                                                                 \
    } while(0)

static void test_device(void) {
    const uint8_t* d = usb_dev_desc;
    CHECK(d[0] == 18 && d[1] == 1);
    CHECK(d[2] == 0x00 && d[3] == 0x02); /* USB 2.0 */
    CHECK(d[4] == 0x02); /* communications device class */
    CHECK(d[7] == 64);
    CHECK((d[8] | d[9] << 8) == USB_VID && (d[10] | d[11] << 8) == USB_PID);
    CHECK(d[14] == 1 && d[15] == 2 && d[16] == 3 && d[17] == 1);
    const uint8_t* q = usb_qual_desc;
    CHECK(q[0] == 10 && q[1] == 6 && q[4] == d[4] && q[7] == d[7] && q[8] == 1 && q[9] == 0);
}

static void test_config(bool hs, uint8_t type) {
    uint16_t len;
    const uint8_t* c = usb_config_desc(hs, type, &len);
    CHECK(c[0] == 9 && c[1] == type);
    CHECK((c[2] | c[3] << 8) == len && len == USB_CONFIG_LEN);
    CHECK(c[4] == 2 && c[5] == 1); /* two interfaces, configuration 1 */
    /* walk every descriptor: lengths must add up exactly */
    int interfaces = 0, endpoints = 0, cs = 0;
    uint16_t bulk = hs ? 512 : 64;
    bool notify = false, in = false, out = false, union_ok = false, cm_ok = false;
    uint16_t pos = 0;
    while(pos < len) {
        const uint8_t* p = c + pos;
        CHECK(p[0] >= 2 && pos + p[0] <= len);
        if(p[0] < 2) break;
        switch(p[1]) {
        case 4:
            interfaces++;
            if(p[2] == 0) CHECK(p[5] == 0x02 && p[6] == 0x02 && p[7] == 0x00 && p[4] == 1);
            if(p[2] == 1) CHECK(p[5] == 0x0A && p[4] == 2);
            break;
        case 5: {
            endpoints++;
            uint16_t mps = (uint16_t)(p[4] | p[5] << 8);
            if(p[2] == USB_EP_NOTIFY) notify = p[3] == 3 && mps == 8 && (hs ? p[6] == 8 : p[6] == 16);
            if(p[2] == USB_EP_IN) in = p[3] == 2 && mps == bulk;
            if(p[2] == USB_EP_OUT) out = p[3] == 2 && mps == bulk;
            break;
        }
        case 0x24:
            cs++;
            if(p[2] == 0x06) union_ok = p[3] == 0 && p[4] == 1;
            if(p[2] == 0x01) cm_ok = p[4] == 1;
            break;
        }
        pos = (uint16_t)(pos + p[0]);
    }
    CHECK(pos == len);
    CHECK(interfaces == 2 && endpoints == 3 && cs == 4);
    CHECK(notify && in && out && union_ok && cm_ok);
}

static void test_strings(void) {
    uint16_t len;
    const uint8_t* s = usb_string_desc(0, "", &len);
    CHECK(len == 4 && s[0] == 4 && s[1] == 3 && s[2] == 0x09 && s[3] == 0x04);
    s = usb_string_desc(2, "", &len);
    CHECK(len == 2 + 2 * strlen(USB_PRODUCT) && s[0] == len && s[1] == 3 && s[2] == 'N' && s[3] == 0);
    s = usb_string_desc(3, "0123456789ABCDEF01234567", &len);
    CHECK(len == 2 + 2 * 24 && s[2 + 2 * 23] == '7');
    CHECK(usb_string_desc(4, "", &len) == NULL);
}

static void test_hostlink(void) {
    uint32_t t = 1000;
    CHECK(!hostlink_alive(HOST_UART, t) && !hostlink_alive(HOST_USB, t));
    hostlink_heard(HOST_UART, t);
    CHECK(hostlink_alive(HOST_UART, t) && !hostlink_alive(HOST_USB, t));
    hostlink_heard(HOST_USB, t + 1000); /* both at once: neither shuts out the other */
    CHECK(hostlink_alive(HOST_UART, t + 1000) && hostlink_alive(HOST_USB, t + 1000));
    CHECK(hostlink_alive(HOST_UART, t + HOSTLINK_HOLD_MS));
    CHECK(!hostlink_alive(HOST_UART, t + HOSTLINK_HOLD_MS + 1) && hostlink_alive(HOST_USB, t + HOSTLINK_HOLD_MS + 1));
    hostlink_heard(HOST_NONE, t);
    CHECK(!hostlink_alive(HOST_NONE, t));
    /* the millisecond counter wraps after 49 days: still a 5 s hold */
    t = 0xFFFFFF00u;
    hostlink_heard(HOST_USB, t);
    CHECK(hostlink_alive(HOST_USB, t + 0x200u));
    CHECK(!hostlink_alive(HOST_USB, t + HOSTLINK_HOLD_MS + 1));
}

int main(void) {
    test_device();
    test_config(true, 2);
    test_config(false, 2);
    test_config(true, 7);
    test_strings();
    test_hostlink();
    printf("test_usb: %d checks, %d failed\n", checks, fails);
    return fails ? 1 : 0;
}
