# Host tests: protocol parsers and IP stack, the wire protocol, and the whole
# instrument core running against a simulated board and LAN.
#   make -C tests -j8        build and run everything (the suites run side by side)
CC ?= cc
CFLAGS ?= -std=c11 -Wall -Wextra -Werror -O1 -g -fsanitize=address,undefined
CORE = $(filter-out ../instrument/net/%,$(wildcard ../instrument/*.c)) $(wildcard ../instrument/net/*.c) \
       $(wildcard ../nuts/proto/*.c) ../nuts/wch_isp.c
OBJ = $(addprefix build/,$(notdir $(CORE:.c=.o)))
vpath %.c ../instrument ../instrument/net ../nuts/proto ../nuts ../fw/ch32v307 .

PARTS = 1 2 3 4 5 6
test: run-main run-usb run-cli

run-main: $(PARTS:%=run-main-%)
$(PARTS:%=run-main-%): run-main-%: build/test_main # named one by one: make skips pattern rules for .PHONY targets
	./build/test_main $*/$(words $(PARTS))
run-usb: build/test_usb
	./build/test_usb
run-cli: build/sim_board
	python3 test_cli.py

build/%.o: %.c | build
	$(CC) $(CFLAGS) -MMD -MP -c -o $@ $<

build/test_main: build/test_main.o $(OBJ)
	$(CC) $(CFLAGS) -o $@ $^

# the same simulated board, speaking the wire protocol on stdin/stdout
build/sim_main.o: test_main.c | build
	$(CC) $(CFLAGS) -Wno-unused-function -D_DEFAULT_SOURCE -DSIM_STDIO -MMD -MP -c -o $@ $<
build/sim_board: build/sim_main.o $(OBJ)
	$(CC) $(CFLAGS) -o $@ $^

# the board's USB serial port: descriptors and host-link arbitration (fw/ch32v307)
build/test_usb: build/test_usb.o build/usb_desc.o build/hostlink.o
	$(CC) $(CFLAGS) -o $@ $^

build:
	@mkdir -p build

clean:
	rm -rf build

-include $(wildcard build/*.d)
.PHONY: test run-main $(PARTS:%=run-main-%) run-usb run-cli clean
