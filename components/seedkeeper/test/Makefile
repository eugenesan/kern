# Host tests for the SeedKeeper applet layer.  No card needed.
CC ?= cc
# Host mbedTLS install (outer scripts/build-mbedtls-host.sh); override
# with MBEDTLS_HOST_ROOT=/path.  (Was: sha256.c compiled from the
# removed kern/third_party/mbedtls submodule.)
MBEDTLS_HOST_ROOT ?= /tmp/kern-nexus/artifacts/deps/mbedtls-host
CFLAGS ?= -std=c11 -Wall -Wextra -Werror -O2 -DSEEDKEEPER_SECURE_CHANNEL=0 -I..           -I$(MBEDTLS_HOST_ROOT)/include
COMMON = ../seedkeeper.c
HDR = ../seedkeeper.h ../seedkeeper_transport.h

all: test_seedkeeper test_seedkeeper_flow

test_seedkeeper: test_seedkeeper.c $(COMMON) $(HDR)
	$(CC) $(CFLAGS) -o $@ test_seedkeeper.c $(COMMON) -L$(MBEDTLS_HOST_ROOT)/lib -lmbedcrypto

test_seedkeeper_flow: test_seedkeeper_flow.c $(COMMON) $(HDR)
	$(CC) $(CFLAGS) -o $@ test_seedkeeper_flow.c $(COMMON) -L$(MBEDTLS_HOST_ROOT)/lib -lmbedcrypto

test: all
	./test_seedkeeper
	./test_seedkeeper_flow

clean:
	rm -f test_seedkeeper test_seedkeeper_flow

.PHONY: all test clean
