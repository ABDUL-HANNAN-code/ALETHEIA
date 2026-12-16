CC ?= cc
CFLAGS ?= -O2 -g
CFLAGS += -std=c11 -Wall -Wextra -Wpedantic -Wno-format-truncation -D_GNU_SOURCE -Isrc
LDFLAGS ?=
SQLITE_LIB ?= -l:libsqlite3.so.0
LDLIBS := $(SQLITE_LIB) -lpthread

BIN := build
COMMON := $(BIN)/common.o $(BIN)/sha256.o $(BIN)/blake2b.o
DBOBJ := $(BIN)/db.o
PROGRAMS := $(BIN)/aletheia $(BIN)/acq_worker $(BIN)/verify_worker \
            $(BIN)/custodyd $(BIN)/chain_check $(BIN)/protect_ctl

.PHONY: all clean test test-unit

all: $(PROGRAMS)

$(BIN):
	mkdir -p $(BIN)

$(BIN)/%.o: src/%.c | $(BIN)
	$(CC) $(CFLAGS) -c $< -o $@

$(BIN)/aletheia: $(BIN)/aletheia.o $(COMMON) $(DBOBJ)
	$(CC) $^ -o $@ $(LDFLAGS) $(LDLIBS)

$(BIN)/acq_worker: $(BIN)/acq_worker.o $(COMMON)
	$(CC) $^ -o $@ $(LDFLAGS) -lpthread

$(BIN)/verify_worker: $(BIN)/verify_worker.o $(COMMON)
	$(CC) $^ -o $@ $(LDFLAGS) -lpthread

$(BIN)/custodyd: $(BIN)/custodyd.o $(COMMON) $(DBOBJ)
	$(CC) $^ -o $@ $(LDFLAGS) $(LDLIBS)

$(BIN)/chain_check: $(BIN)/chain_check.o $(COMMON) $(DBOBJ)
	$(CC) $^ -o $@ $(LDFLAGS) $(LDLIBS)

$(BIN)/protect_ctl: $(BIN)/protect_ctl.o $(COMMON)
	$(CC) $^ -o $@ $(LDFLAGS)

$(BIN)/hash_test: tests/hash_test.c $(COMMON) | $(BIN)
	$(CC) $(CFLAGS) $^ -o $@ $(LDFLAGS)

test-unit: $(BIN)/hash_test
	$(BIN)/hash_test

test: all test-unit
	python3 -m unittest discover -s tests -p 'test_*.py'
	bash tests/run_tests.sh
	bash tests/test_source_identity.sh

clean:
	rm -rf $(BIN)
