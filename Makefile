ifeq ($(origin CC),default)
CC := gcc
endif
CFLAGS   := -std=c99 -Wall -Wextra -Wpedantic -Werror -ffp-contract=off -O2 -Iinclude -Isrc
SANFLAGS := -std=c99 -Wall -Wextra -Wpedantic -Werror -ffp-contract=off -O1 -g -fsanitize=address,undefined -fno-omit-frame-pointer -Iinclude -Isrc
COVFLAGS := -std=c99 -Wall -Wextra -Wpedantic -Werror -ffp-contract=off -O0 -g --coverage -Iinclude -Isrc
LDFLAGS  := -lm

SRC := $(sort $(wildcard src/*.c))
TESTS := $(sort $(wildcard tests/test_*.c))
LONG_TESTS := $(sort $(wildcard tests/long_*.c))

BUILD_DIR := build
TEST_BINS := $(patsubst tests/%.c,$(BUILD_DIR)/%,$(TESTS))
LONG_BINS := $(patsubst tests/%.c,$(BUILD_DIR)/%,$(LONG_TESTS))
SAN_BINS  := $(patsubst tests/%.c,$(BUILD_DIR)/%_san,$(TESTS))
SAN_LONG_BINS := $(patsubst tests/%.c,$(BUILD_DIR)/%_san,$(LONG_TESTS))
COV_BINS  := $(patsubst tests/%.c,$(BUILD_DIR)/cov/%,$(TESTS))

.PHONY: all test test-long test-params interop bench dudect fuzz fuzz-fast diff-verify san san-long cov-run cov-run-fast audit audit-fast clean

all: $(TEST_BINS) $(LONG_BINS)

$(BUILD_DIR):
	@mkdir -p $(BUILD_DIR)

$(BUILD_DIR)/cov:
	@mkdir -p $(BUILD_DIR)/cov

$(BUILD_DIR)/%: tests/%.c $(SRC) include/falcon.h src/falcon_internal.h | $(BUILD_DIR)
	$(CC) $(CFLAGS) $< $(SRC) $(LDFLAGS) -o $@

$(BUILD_DIR)/%_san: tests/%.c $(SRC) include/falcon.h src/falcon_internal.h | $(BUILD_DIR)
	$(CC) $(SANFLAGS) $< $(SRC) $(LDFLAGS) -o $@

test: $(TEST_BINS)
	@for bin in $(TEST_BINS); do \
		echo "--- Running $$bin ---"; \
		./$$bin || exit 1; \
	done

test-long: $(LONG_BINS)
	@for bin in $(LONG_BINS); do \
		echo "--- Running $$bin (long) ---"; \
		./$$bin || exit 1; \
	done

test-params: tests/params_api_test.c $(SRC) include/falcon.h src/falcon_internal.h | $(BUILD_DIR)
	$(CC) $(CFLAGS) -DFALCON_TEST_PARAMS tests/params_api_test.c $(SRC) $(LDFLAGS) -o $(BUILD_DIR)/params_api_test
	$(CC) $(SANFLAGS) -DFALCON_TEST_PARAMS tests/params_api_test.c $(SRC) $(LDFLAGS) -o $(BUILD_DIR)/params_api_test_san
	./$(BUILD_DIR)/params_api_test
	./$(BUILD_DIR)/params_api_test_san

REF_DIR := refs/falcon-impl/Falcon-impl-20211101
REF_SRC := $(REF_DIR)/codec.c $(REF_DIR)/common.c $(REF_DIR)/falcon.c $(REF_DIR)/fft.c \
           $(REF_DIR)/fpr.c $(REF_DIR)/keygen.c $(REF_DIR)/rng.c $(REF_DIR)/shake.c \
           $(REF_DIR)/sign.c $(REF_DIR)/vrfy.c

interop: tools/ref_tool.c tools/kat_interop.c $(SRC) include/falcon.h src/falcon_internal.h | $(BUILD_DIR)
	$(CC) -O2 -I$(REF_DIR) tools/ref_tool.c $(REF_SRC) $(LDFLAGS) -o $(BUILD_DIR)/ref_tool
	$(CC) $(CFLAGS) tools/kat_interop.c $(SRC) $(LDFLAGS) -o $(BUILD_DIR)/kat_interop
	@chmod +x tools/run_interop.sh
	@./tools/run_interop.sh

bench: tests/bench.c tools/ref_bench.c $(SRC) include/falcon.h src/falcon_internal.h | $(BUILD_DIR)
	$(CC) $(CFLAGS) tests/bench.c $(SRC) $(LDFLAGS) -o $(BUILD_DIR)/bench
	$(CC) -O2 -ffp-contract=off -I$(REF_DIR) tools/ref_bench.c $(REF_SRC) $(LDFLAGS) -o $(BUILD_DIR)/ref_bench
	@echo "=== Our Implementation (gcc -O2 -ffp-contract=off) ==="
	@./$(BUILD_DIR)/bench
	@echo "=== Reference Implementation (refs/falcon-impl, gcc -O2 -ffp-contract=off) ==="
	@./$(BUILD_DIR)/ref_bench

dudect: tests/dudect.c $(SRC) include/falcon.h src/falcon_internal.h | $(BUILD_DIR)
	$(CC) $(CFLAGS) tests/dudect.c $(SRC) $(LDFLAGS) -o $(BUILD_DIR)/dudect
	taskset -c 0 ./$(BUILD_DIR)/dudect

fuzz-fast: tools/fuzz_falcon.c $(SRC) include/falcon.h src/falcon_internal.h | $(BUILD_DIR)
	$(CC) $(SANFLAGS) -O2 tools/fuzz_falcon.c $(SRC) $(LDFLAGS) -o $(BUILD_DIR)/fuzz_falcon_san
	./$(BUILD_DIR)/fuzz_falcon_san 100000 0xD1B54A32D192ED03

fuzz: tools/fuzz_falcon.c $(SRC) include/falcon.h src/falcon_internal.h | $(BUILD_DIR)
	$(CC) $(SANFLAGS) -O2 tools/fuzz_falcon.c $(SRC) $(LDFLAGS) -o $(BUILD_DIR)/fuzz_falcon_san
	@set -e; \
	pids=""; \
	for t in 0 1 2 3 4 5 6 7; do \
		./$(BUILD_DIR)/fuzz_falcon_san 10000000 0xD1B54A32D192ED03 $$t > $(BUILD_DIR)/fuzz_t$$t.log 2>&1 & \
		pids="$$pids $$!"; \
	done; \
	fail=0; \
	for p in $$pids; do \
		wait $$p || fail=1; \
	done; \
	for t in 0 1 2 3 4 5 6 7; do \
		cat $(BUILD_DIR)/fuzz_t$$t.log; \
	done; \
	test $$fail -eq 0

diff-verify: tools/diff_verify.c tools/ref_tool.c $(SRC) include/falcon.h src/falcon_internal.h | $(BUILD_DIR)
	$(CC) -O2 -I$(REF_DIR) tools/ref_tool.c $(REF_SRC) $(LDFLAGS) -o $(BUILD_DIR)/ref_tool
	$(CC) $(CFLAGS) tools/diff_verify.c $(SRC) $(LDFLAGS) -o $(BUILD_DIR)/diff_verify
	@mkdir -p $(BUILD_DIR)/diff_tmp
	./$(BUILD_DIR)/diff_verify gen 9 200000 $(BUILD_DIR)/diff_tmp/b9.bin $(BUILD_DIR)/diff_tmp/o9.bin
	./$(BUILD_DIR)/ref_tool diff-verify 9 $(BUILD_DIR)/diff_tmp/b9.bin $(BUILD_DIR)/diff_tmp/r9.bin
	./$(BUILD_DIR)/diff_verify compare $(BUILD_DIR)/diff_tmp/o9.bin $(BUILD_DIR)/diff_tmp/r9.bin 200000
	./$(BUILD_DIR)/diff_verify gen 10 200000 $(BUILD_DIR)/diff_tmp/b10.bin $(BUILD_DIR)/diff_tmp/o10.bin
	./$(BUILD_DIR)/ref_tool diff-verify 10 $(BUILD_DIR)/diff_tmp/b10.bin $(BUILD_DIR)/diff_tmp/r10.bin
	./$(BUILD_DIR)/diff_verify compare $(BUILD_DIR)/diff_tmp/o10.bin $(BUILD_DIR)/diff_tmp/r10.bin 200000
	@rm -rf $(BUILD_DIR)/diff_tmp

san: $(SAN_BINS)
	@for bin in $(SAN_BINS); do \
		echo "--- Running $$bin (ASan+UBSan) ---"; \
		./$$bin || exit 1; \
	done

san-long: $(SAN_LONG_BINS)
	@for bin in $(SAN_LONG_BINS); do \
		echo "--- Running $$bin (ASan+UBSan long) ---"; \
		./$$bin || exit 1; \
	done

cov-run: | $(BUILD_DIR)/cov
	@set -e; \
	objs=""; \
	for s in $(SRC); do \
		base=$$(basename $$s); \
		$(CC) $(COVFLAGS) -c $$s -o $(BUILD_DIR)/cov/$$base.o; \
		objs="$$objs $(BUILD_DIR)/cov/$$base.o"; \
	done; \
	for t in $(TESTS) $(LONG_TESTS); do \
		tbase=$$(basename $$t .c); \
		$(CC) $(COVFLAGS) $$t $$objs $(LDFLAGS) -o $(BUILD_DIR)/cov/$$tbase; \
		./$(BUILD_DIR)/cov/$$tbase; \
	done

cov-run-fast: | $(BUILD_DIR)/cov
	@set -e; \
	objs=""; \
	for s in $(SRC); do \
		base=$$(basename $$s); \
		$(CC) $(COVFLAGS) -c $$s -o $(BUILD_DIR)/cov/$$base.o; \
		objs="$$objs $(BUILD_DIR)/cov/$$base.o"; \
	done; \
	for t in $(TESTS); do \
		tbase=$$(basename $$t .c); \
		$(CC) $(COVFLAGS) $$t $$objs $(LDFLAGS) -o $(BUILD_DIR)/cov/$$tbase; \
		./$(BUILD_DIR)/cov/$$tbase; \
	done; \
	for t in $(LONG_TESTS); do \
		tbase=$$(basename $$t .c); \
		$(CC) $(COVFLAGS) -DFALCON_LONG_FAST $$t $$objs $(LDFLAGS) -o $(BUILD_DIR)/cov/$$tbase; \
		./$(BUILD_DIR)/cov/$$tbase; \
	done

audit:
	@chmod +x tools/audit.sh
	@./tools/audit.sh

audit-fast:
	@chmod +x tools/audit.sh
	@AUDIT_FAST=1 ./tools/audit.sh

clean:
	rm -rf $(BUILD_DIR) *.gcov
