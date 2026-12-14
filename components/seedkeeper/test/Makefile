# Host tests for the SeedKeeper applet layer.  No card needed.
CC ?= cc
# Host mbedTLS install (outer scripts/build-mbedtls-host.sh); override
# with MBEDTLS_HOST_ROOT=/path.  (Was: sha256.c compiled from the
# removed kern/third_party/mbedtls submodule.)  Paths follow the
# selected target: artifacts/tests for outputs, artifacts/deps for
# the host mbedTLS install.
KERN_NEXUS_TMP ?= /tmp/kern-nexus
KERN_NEXUS_DEPS ?= $(KERN_NEXUS_TMP)/artifacts/deps
KERN_NEXUS_TESTS ?= $(KERN_NEXUS_TMP)/artifacts/tests
TEST_OUT ?= $(KERN_NEXUS_TESTS)/seedkeeper
MBEDTLS_HOST_ROOT ?= $(KERN_NEXUS_DEPS)/mbedtls-host
CFLAGS ?= -std=c11 -Wall -Wextra -Werror -O2 -DSEEDKEEPER_SECURE_CHANNEL=0 -I..           -I$(MBEDTLS_HOST_ROOT)/include
COMMON = ../seedkeeper.c
HDR = ../seedkeeper.h ../seedkeeper_transport.h

TARGETS = $(TEST_OUT)/test_seedkeeper $(TEST_OUT)/test_seedkeeper_flow

all: $(TARGETS)

$(TEST_OUT)/test_seedkeeper: test_seedkeeper.c $(COMMON) $(HDR)
	@mkdir -p $(TEST_OUT)
	$(CC) $(CFLAGS) -o $@ test_seedkeeper.c $(COMMON) -L$(MBEDTLS_HOST_ROOT)/lib -lmbedcrypto

$(TEST_OUT)/test_seedkeeper_flow: test_seedkeeper_flow.c $(COMMON) $(HDR)
	@mkdir -p $(TEST_OUT)
	$(CC) $(CFLAGS) -o $@ test_seedkeeper_flow.c $(COMMON) -L$(MBEDTLS_HOST_ROOT)/lib -lmbedcrypto

test: $(TARGETS)
	$(TEST_OUT)/test_seedkeeper
	$(TEST_OUT)/test_seedkeeper_flow

clean:
	rm -f test_seedkeeper test_seedkeeper_flow $(TARGETS)

.PHONY: all test clean
