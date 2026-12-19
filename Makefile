# make            build/fruitslice.elf (needs FruitBasket running on the console)
# make release    build/install-fruitslice.elf, the installer
# make send PS5=<console ip>
# make test       the PC tests (a pretend Domino's on 127.0.0.1: no network, no console, no order)
# make live       PC check of the real hosts' certificates and the read-only calls (store lookup for a landmark address)
# make ta         rewrite net/trust_anchors.h from the build image's root certificates
# On Windows: build.ps1 runs these in Docker.
APP := fruitslice
NET_SRCS := net/conn.c net/http.c net/rng.c
DOM_SRCS := dom/json.c dom/menu.c dom/api.c
APP_SRCS := $(NET_SRCS) $(DOM_SRCS)
# network calls run on the SDK's worker thread: TLS wants more than the console's 64 KB default stack
APP_CFLAGS := -Inet -Idom -Ivendor/bearssl/inc -DPHONE_JOB_STACK_BYTES=1048576
APP_LIBS := build/libbearssl.a -lSceNet -lSceRandom
# FruitBasket's source (its SDK builds the app): a clone next to this folder, or FRUITBASKET=/path/to/FruitBasket
FRUITBASKET ?= ../FruitBasket
ifeq ($(wildcard $(FRUITBASKET)/sdk/app.mk),)
$(error FruitBasket not found at $(FRUITBASKET): git clone --branch v0.3.3 https://github.com/hadobedo/FruitBasket next to this folder, or set FRUITBASKET=)
endif
export FRUITBASKET
# the PC tests (the SDK's own "make test" is for a single test.c: APP_TEST hands the target to the rules below)
TESTS := test_menu test_api test_app test_window
APP_TEST := run-tests
include $(FRUITBASKET)/sdk/app.mk

HDRS := net/net.h net/trust_anchors.h $(wildcard dom/*.h)
$(B)/$(APP).elf: $(B)/libbearssl.a $(HDRS)

# ---- BearSSL (vendor/bearssl, MIT): one static library for the console, one for the PC tests
BR_SRCS := $(wildcard vendor/bearssl/src/*.c vendor/bearssl/src/*/*.c)
BR_FLAGS := -O2 -w -Ivendor/bearssl/inc -Ivendor/bearssl/src
vpath %.c $(sort $(dir $(BR_SRCS)))
BR_OBJS := $(patsubst %.c,$(B)/br/%.o,$(notdir $(BR_SRCS)))
$(B)/br/%.o: %.c
	@mkdir -p $(B)/br
	@$(CC) -target x86_64-sie-ps5 $(BR_FLAGS) -c -o $@ $<
$(B)/libbearssl.a: $(BR_OBJS)
	@rm -f $@
	@llvm-ar rcs $@ $(BR_OBJS)

# ---- PC builds
HB := $(B)/host
HOSTCC ?= cc
HOST_CFLAGS := -std=gnu11 -O1 -g -Wall -Wno-unused-function -D_GNU_SOURCE -Inet -Idom -Itests -Ivendor/bearssl/inc -DPHONE_JOB_STACK_BYTES=1048576
HBR_OBJS := $(patsubst %.c,$(HB)/br/%.o,$(notdir $(BR_SRCS)))
$(HB)/br/%.o: %.c
	@mkdir -p $(HB)/br
	@$(HOSTCC) $(BR_FLAGS) -c -o $@ $<
$(HB)/libbearssl.a: $(HBR_OBJS)
	@rm -f $@
	@ar rcs $@ $(HBR_OBJS)

SAN ?= -fsanitize=address,undefined -fno-omit-frame-pointer
T_HDRS := $(HDRS) $(wildcard tests/*.h)
DESKTOP_DIR := $(FRUITBASKET)/sdk/desktop
$(HB)/test_menu: tests/test_menu.c dom/json.c dom/menu.c
$(HB)/test_api: tests/test_api.c tests/fake_dominos.c $(DOM_SRCS) $(NET_SRCS) $(HB)/libbearssl.a
$(HB)/test_app: tests/test_app.c tests/fake_dominos.c app.c $(DESKTOP_DIR)/phone.c $(DOM_SRCS) $(NET_SRCS) $(HB)/libbearssl.a $(B)/app_gen.h
# the same app with a 12-row list, so a pizza's toppings need paging
$(HB)/test_window: tests/test_window.c tests/fake_dominos.c app.c $(DESKTOP_DIR)/phone.c $(DOM_SRCS) $(NET_SRCS) $(HB)/libbearssl.a $(B)/app_gen.h
$(HB)/test_window: HOST_CFLAGS += -DL_ROWS=12
$(HB)/test_%: $(T_HDRS)
	@mkdir -p $(HB)
	$(HOSTCC) $(HOST_CFLAGS) $(SAN) -I$(RT) -I$(B) -I$(DESKTOP_DIR) -o $@ $(filter %.c,$^) $(filter %.a,$^) -lpthread -lm
run-tests: $(addprefix $(HB)/,$(TESTS))
	@for t in $(TESTS); do echo "== $$t"; $(HB)/$$t || exit 1; done; echo "all tests passed"

$(HB)/live: tests/live.c $(DOM_SRCS) $(NET_SRCS) $(HDRS) $(HB)/libbearssl.a
	@mkdir -p $(HB)
	$(HOSTCC) $(HOST_CFLAGS) -o $@ tests/live.c $(DOM_SRCS) $(NET_SRCS) $(HB)/libbearssl.a -lm
live: $(HB)/live
	$(HB)/live

ta:
	sh tools/mkta.sh

.PHONY: run-tests live ta
