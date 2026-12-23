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

.PHONY: all help check-refs check-refs-impl test test-long test-params interop bench dudect fuzz fuzz-fast diff-verify example docs docs-check san san-long cov-run cov-run-fast audit audit-fast clean

help:
	@echo "Falcon C99 targets:"
	@echo "  make test         Run 9 fast unit test suites (2,743 assertions)"
	@echo "  make test-long    Run extended Falcon-512/1024 keygen statistics"
	@echo "  make san          Run fast suite under ASan + UBSan"
	@echo "  make san-long     Run extended keygen suite under ASan + UBSan"
	@echo "  make test-params  Test reduced degrees logn=3..8 (FALCON_TEST_PARAMS)"
	@echo "  make interop      Round-3 KATs (200/200 byte-exact) + ref interop"
	@echo "  make example      Build and run examples/falcon_example.c"
	@echo "  make audit        Full audit (tokens, symbols, strict callers, gcov, trace)"
	@echo "  make audit-fast   Fast CI audit (scaled long tests under coverage)"
	@echo "  make bench        Same-machine benchmarks vs refs/falcon-impl"
	@echo "  make dudect       Welch t-test timing checks (x86-64, pinned core 0)"
	@echo "  make diff-verify  400,000 mutated sigs vs refs/falcon-impl"
	@echo "  make fuzz-fast    800,000 ASan+UBSan fuzz execs (CI)"
	@echo "  make fuzz         80,000,000 ASan+UBSan fuzz execs (parallel)"
	@echo "  make docs         Regenerate docs/data/results.json and docs/images/"
	@echo "  make docs-check   Offline validation of links, numbers, tokens, fences"

all: $(TEST_BINS) $(LONG_BINS)

$(BUILD_DIR):
	@mkdir -p $(BUILD_DIR)

$(BUILD_DIR)/cov:
	@mkdir -p $(BUILD_DIR)/cov

$(BUILD_DIR)/%: tests/%.c $(SRC) include/falcon.h src/falcon_internal.h | $(BUILD_DIR)
	$(CC) $(CFLAGS) $< $(SRC) $(LDFLAGS) -o $@

$(BUILD_DIR)/%_san: tests/%.c $(SRC) include/falcon.h src/falcon_internal.h | $(BUILD_DIR)
	$(CC) $(SANFLAGS) $< $(SRC) $(LDFLAGS) -o $@

check-refs:
	@test -d refs/falcon-round3 || { echo "refs/ missing - run ./tools/fetch_refs.sh" >&2; exit 1; }

check-refs-impl:
	@test -d $(REF_DIR) || { echo "refs/ missing - run ./tools/fetch_refs.sh" >&2; exit 1; }

test: check-refs $(TEST_BINS)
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

interop: check-refs check-refs-impl tools/ref_tool.c tools/kat_interop.c $(SRC) include/falcon.h src/falcon_internal.h | $(BUILD_DIR)
	$(CC) -O2 -I$(REF_DIR) tools/ref_tool.c $(REF_SRC) $(LDFLAGS) -o $(BUILD_DIR)/ref_tool
	$(CC) $(CFLAGS) tools/kat_interop.c $(SRC) $(LDFLAGS) -o $(BUILD_DIR)/kat_interop
	@chmod +x tools/run_interop.sh
	@./tools/run_interop.sh

bench: check-refs-impl tests/bench.c tools/ref_bench.c $(SRC) include/falcon.h src/falcon_internal.h | $(BUILD_DIR)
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

example: examples/falcon_example.c $(SRC) include/falcon.h | $(BUILD_DIR)
	$(CC) $(CFLAGS) -Iinclude examples/falcon_example.c $(SRC) $(LDFLAGS) -o $(BUILD_DIR)/falcon_example
	./$(BUILD_DIR)/falcon_example

docs: tools/collect_results.py tools/test_collect_results.py tools/make_figures.py
	python3 tools/test_collect_results.py
	python3 tools/collect_results.py
	python3 tools/make_figures.py

docs-check: tools/check_docs.py docs/data/results.json
	python3 tools/check_docs.py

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

diff-verify: check-refs-impl tools/diff_verify.c tools/ref_tool.c $(SRC) include/falcon.h src/falcon_internal.h | $(BUILD_DIR)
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

san: check-refs $(SAN_BINS)
	@for bin in $(SAN_BINS); do \
		echo "--- Running $$bin (ASan+UBSan) ---"; \
		./$$bin || exit 1; \
	done

san-long: $(SAN_LONG_BINS)
	@for bin in $(SAN_LONG_BINS); do \
		echo "--- Running $$bin (ASan+UBSan long) ---"; \
		./$$bin || exit 1; \
	done

cov-run: check-refs | $(BUILD_DIR)/cov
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

cov-run-fast: check-refs | $(BUILD_DIR)/cov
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

audit: check-refs
	@chmod +x tools/audit.sh
	@./tools/audit.sh

audit-fast: check-refs
	@chmod +x tools/audit.sh
	@AUDIT_FAST=1 ./tools/audit.sh

clean:
	rm -rf $(BUILD_DIR) *.gcov
