CC ?= cc
CFLAGS = -O2 -g -Wall -Wextra -Werror
ROOT = ../../..
SOURCES = test_cleanup.c ../secure_memory.c $(ROOT)/main/utils/session_cleanup.c

# Selected target's generated tests root (artifacts/tests).
KERN_NEXUS_TMP ?= /tmp/kern-nexus
KERN_NEXUS_TESTS ?= $(KERN_NEXUS_TMP)/artifacts/tests
TEST_OUT ?= $(KERN_NEXUS_TESTS)/secure_memory
TARGETS = $(TEST_OUT)/test_cleanup $(TEST_OUT)/test_secret_alloc

.PHONY: run clean
run: $(TARGETS)
	$(TEST_OUT)/test_cleanup
	$(TEST_OUT)/test_secret_alloc

$(TEST_OUT)/test_secret_alloc: test_secret_alloc.c ../secret_alloc.c ../include/secure_memory.h esp_heap_caps.h
	@mkdir -p $(TEST_OUT)
	$(CC) $(CFLAGS) -DSECRET_ALLOC_TEST -I. -I../include test_secret_alloc.c ../secret_alloc.c -o $@

$(TEST_OUT)/test_cleanup: $(SOURCES) ../include/secure_memory.h multi_heap.h $(ROOT)/main/utils/session_cleanup.h
	@mkdir -p $(TEST_OUT)
	$(CC) $(CFLAGS) -DSECURE_HEAP_TEST -I. -I../include -I$(ROOT)/main/utils $(SOURCES) -o $@

clean:
	rm -f test_cleanup test_secret_alloc $(TARGETS)
