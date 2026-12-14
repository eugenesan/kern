CC ?= cc
CFLAGS = -Wall -Wextra -g -I../src -I../../deflate_codec/src
LDFLAGS = -lz

SRCS_BBQR = test_bbqr.c ../src/base32.c ../../deflate_codec/src/deflate_codec.c ../src/bbqr.c
SRCS_BASE32 = test_base32.c ../src/base32.c

# Selected target's generated tests root (artifacts/tests).
KERN_NEXUS_TMP ?= /tmp/kern-nexus
KERN_NEXUS_TESTS ?= $(KERN_NEXUS_TMP)/artifacts/tests
TEST_OUT ?= $(KERN_NEXUS_TESTS)/bbqr
TARGET_BBQR = $(TEST_OUT)/test_bbqr
TARGET_BASE32 = $(TEST_OUT)/test_base32

all: $(TARGET_BBQR) $(TARGET_BASE32)

$(TARGET_BBQR): $(SRCS_BBQR)
	@mkdir -p $(TEST_OUT)
	$(CC) $(CFLAGS) -o $@ $^ $(LDFLAGS)

$(TARGET_BASE32): $(SRCS_BASE32)
	@mkdir -p $(TEST_OUT)
	$(CC) $(CFLAGS) -o $@ $^ $(LDFLAGS)

run: $(TARGET_BBQR) $(TARGET_BASE32)
	$(TARGET_BASE32)
	$(TARGET_BBQR)

run-bbqr: $(TARGET_BBQR)
	$(TARGET_BBQR)

run-base32: $(TARGET_BASE32)
	$(TARGET_BASE32)

clean:
	rm -f test_bbqr test_base32 $(TARGET_BBQR) $(TARGET_BASE32)

.PHONY: all run run-bbqr run-base32 clean
