/* Nuts board firmware entry point (CH32V307). All logic lives in the
 * portable instrument core; this file only starts it. */
#include "../../instrument/inst.h"

void board_init(void);

int main(void) {
    board_init();
    inst_init();
    for(;;) {
        inst_poll();
    }
}
