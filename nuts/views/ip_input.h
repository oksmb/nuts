/** IPv4 address editor: Left/Right pick an octet, Up/Down change it
 * (hold for steps of 10), OK saves. */
#pragma once

#include <gui/view.h>

typedef struct IpInput IpInput;
typedef void (*IpInputCallback)(void* context);

IpInput* ip_input_alloc(void);
void ip_input_free(IpInput* instance);
View* ip_input_get_view(IpInput* instance);
void ip_input_set_header(IpInput* instance, const char* header);
void ip_input_set_value(IpInput* instance, const uint8_t ip[4]);
void ip_input_get_value(IpInput* instance, uint8_t ip[4]);
void ip_input_set_callback(IpInput* instance, IpInputCallback callback, void* context);
