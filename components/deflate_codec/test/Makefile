CC ?= cc
CFLAGS = -Wall -Wextra -g -I../src
LDFLAGS = -lz

SRCS_DEFLATE = test_deflate_codec.c ../src/deflate_codec.c

# Selected target's generated tests root (artifacts/tests).
KERN_NEXUS_TMP ?= /tmp/kern-nexus
KERN_NEXUS_TESTS ?= $(KERN_NEXUS_TMP)/artifacts/tests
TEST_OUT ?= $(KERN_NEXUS_TESTS)/deflate_codec
TARGET_DEFLATE = $(TEST_OUT)/test_deflate_codec

all: $(TARGET_DEFLATE)

$(TARGET_DEFLATE): $(SRCS_DEFLATE)
	@mkdir -p $(TEST_OUT)
	$(CC) $(CFLAGS) -o $@ $^ $(LDFLAGS)

run: $(TARGET_DEFLATE)
	$(TARGET_DEFLATE)

clean:
	rm -f test_deflate_codec $(TARGET_DEFLATE)

.PHONY: all run clean
