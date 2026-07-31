CC      = gcc
CFLAGS  = -std=c11 -Wall -Wextra -Wpedantic -D_GNU_SOURCE -O2 -Isrc -Ivendor/tomlc99
LDFLAGS = -lm -lpthread

SRC_DIR   = src
VENDOR    = vendor/tomlc99
TEST_DIR  = tests
BUILD_DIR = build

SRCS = $(SRC_DIR)/main.c \
       $(SRC_DIR)/util.c \
       $(SRC_DIR)/monitor.c \
       $(SRC_DIR)/predictor.c \
       $(SRC_DIR)/decision.c \
       $(SRC_DIR)/action.c \
       $(SRC_DIR)/config.c \
       $(SRC_DIR)/process.c \
       $(SRC_DIR)/log.c \
       $(SRC_DIR)/socket_server.c \
       $(VENDOR)/toml.c

OBJS = $(patsubst %.c,$(BUILD_DIR)/%.o,$(SRCS))

MAIN_BIN = rescue

TEST_SRCS = $(wildcard $(TEST_DIR)/test_*.c)
TEST_BINS = $(patsubst $(TEST_DIR)/%.c,$(BUILD_DIR)/%,$(TEST_SRCS))

# Common objects for tests (everything except main.o)
COMMON_OBJS = $(BUILD_DIR)/$(SRC_DIR)/util.o \
              $(BUILD_DIR)/$(SRC_DIR)/decision.o \
              $(BUILD_DIR)/$(SRC_DIR)/predictor.o \
              $(BUILD_DIR)/$(SRC_DIR)/action.o \
              $(BUILD_DIR)/$(SRC_DIR)/config.o \
              $(BUILD_DIR)/$(SRC_DIR)/process.o \
              $(BUILD_DIR)/$(SRC_DIR)/monitor.o \
              $(BUILD_DIR)/$(SRC_DIR)/log.o \
              $(BUILD_DIR)/$(VENDOR)/toml.o

all: $(MAIN_BIN)

$(BUILD_DIR):
	mkdir -p $(BUILD_DIR)/$(SRC_DIR) $(BUILD_DIR)/$(VENDOR) $(BUILD_DIR)/$(TEST_DIR)

$(BUILD_DIR)/%.o: %.c | $(BUILD_DIR)
	$(CC) $(CFLAGS) -c $< -o $@

$(MAIN_BIN): $(OBJS)
	$(CC) $(OBJS) -o $@ $(LDFLAGS)
	@echo "==> Built $(MAIN_BIN) v$(shell grep 'RESCUE_VERSION' src/main.h | cut -d'"' -f2)"

# Tests - each links its own test file with the relevant modules
$(BUILD_DIR)/test_predictor: $(TEST_DIR)/test_predictor.c $(BUILD_DIR)/$(SRC_DIR)/predictor.o $(BUILD_DIR)/$(SRC_DIR)/util.o $(BUILD_DIR)/$(SRC_DIR)/decision.o $(BUILD_DIR)/$(SRC_DIR)/config.o $(BUILD_DIR)/$(SRC_DIR)/action.o $(BUILD_DIR)/$(SRC_DIR)/process.o $(BUILD_DIR)/$(SRC_DIR)/monitor.o $(BUILD_DIR)/$(SRC_DIR)/log.o $(BUILD_DIR)/$(VENDOR)/toml.o | $(BUILD_DIR)
	$(CC) $(CFLAGS) $< $(BUILD_DIR)/$(SRC_DIR)/predictor.o $(BUILD_DIR)/$(SRC_DIR)/util.o $(BUILD_DIR)/$(SRC_DIR)/decision.o $(BUILD_DIR)/$(SRC_DIR)/config.o $(BUILD_DIR)/$(SRC_DIR)/action.o $(BUILD_DIR)/$(SRC_DIR)/process.o $(BUILD_DIR)/$(SRC_DIR)/monitor.o $(BUILD_DIR)/$(SRC_DIR)/log.o $(BUILD_DIR)/$(VENDOR)/toml.o -o $@ $(LDFLAGS)

$(BUILD_DIR)/test_decision: $(TEST_DIR)/test_decision.c $(BUILD_DIR)/$(SRC_DIR)/decision.o $(BUILD_DIR)/$(SRC_DIR)/util.o $(BUILD_DIR)/$(SRC_DIR)/config.o $(BUILD_DIR)/$(SRC_DIR)/action.o $(BUILD_DIR)/$(SRC_DIR)/process.o $(BUILD_DIR)/$(SRC_DIR)/monitor.o $(BUILD_DIR)/$(SRC_DIR)/predictor.o $(BUILD_DIR)/$(SRC_DIR)/log.o $(BUILD_DIR)/$(VENDOR)/toml.o | $(BUILD_DIR)
	$(CC) $(CFLAGS) $< $(BUILD_DIR)/$(SRC_DIR)/decision.o $(BUILD_DIR)/$(SRC_DIR)/util.o $(BUILD_DIR)/$(SRC_DIR)/config.o $(BUILD_DIR)/$(SRC_DIR)/action.o $(BUILD_DIR)/$(SRC_DIR)/process.o $(BUILD_DIR)/$(SRC_DIR)/monitor.o $(BUILD_DIR)/$(SRC_DIR)/predictor.o $(BUILD_DIR)/$(SRC_DIR)/log.o $(BUILD_DIR)/$(VENDOR)/toml.o -o $@ $(LDFLAGS)

$(BUILD_DIR)/test_event_bus: $(TEST_DIR)/test_event_bus.c $(BUILD_DIR)/$(SRC_DIR)/util.o | $(BUILD_DIR)
	$(CC) $(CFLAGS) $< $(BUILD_DIR)/$(SRC_DIR)/util.o -o $@ $(LDFLAGS)

$(BUILD_DIR)/test_leak_detect: $(TEST_DIR)/test_leak_detect.c $(BUILD_DIR)/$(SRC_DIR)/util.o $(BUILD_DIR)/$(SRC_DIR)/predictor.o $(BUILD_DIR)/$(SRC_DIR)/decision.o $(BUILD_DIR)/$(SRC_DIR)/config.o $(BUILD_DIR)/$(SRC_DIR)/action.o $(BUILD_DIR)/$(SRC_DIR)/process.o $(BUILD_DIR)/$(SRC_DIR)/monitor.o $(BUILD_DIR)/$(SRC_DIR)/log.o $(BUILD_DIR)/$(VENDOR)/toml.o | $(BUILD_DIR)
	$(CC) $(CFLAGS) $< $(BUILD_DIR)/$(SRC_DIR)/util.o $(BUILD_DIR)/$(SRC_DIR)/predictor.o $(BUILD_DIR)/$(SRC_DIR)/decision.o $(BUILD_DIR)/$(SRC_DIR)/config.o $(BUILD_DIR)/$(SRC_DIR)/action.o $(BUILD_DIR)/$(SRC_DIR)/process.o $(BUILD_DIR)/$(SRC_DIR)/monitor.o $(BUILD_DIR)/$(SRC_DIR)/log.o $(BUILD_DIR)/$(VENDOR)/toml.o -o $@ $(LDFLAGS)

$(BUILD_DIR)/test_integration: $(TEST_DIR)/test_integration.c $(BUILD_DIR)/$(SRC_DIR)/util.o $(BUILD_DIR)/$(SRC_DIR)/decision.o $(BUILD_DIR)/$(SRC_DIR)/config.o $(BUILD_DIR)/$(SRC_DIR)/predictor.o $(BUILD_DIR)/$(SRC_DIR)/action.o $(BUILD_DIR)/$(SRC_DIR)/process.o $(BUILD_DIR)/$(SRC_DIR)/monitor.o $(BUILD_DIR)/$(SRC_DIR)/log.o $(BUILD_DIR)/$(VENDOR)/toml.o | $(BUILD_DIR)
	$(CC) $(CFLAGS) $< $(BUILD_DIR)/$(SRC_DIR)/util.o $(BUILD_DIR)/$(SRC_DIR)/decision.o $(BUILD_DIR)/$(SRC_DIR)/config.o $(BUILD_DIR)/$(SRC_DIR)/predictor.o $(BUILD_DIR)/$(SRC_DIR)/action.o $(BUILD_DIR)/$(SRC_DIR)/process.o $(BUILD_DIR)/$(SRC_DIR)/monitor.o $(BUILD_DIR)/$(SRC_DIR)/log.o $(BUILD_DIR)/$(VENDOR)/toml.o -o $@ $(LDFLAGS)

$(BUILD_DIR)/test_leak_stress: $(TEST_DIR)/test_leak_stress.c $(BUILD_DIR)/$(SRC_DIR)/util.o $(BUILD_DIR)/$(SRC_DIR)/config.o $(BUILD_DIR)/$(SRC_DIR)/decision.o $(BUILD_DIR)/$(SRC_DIR)/predictor.o $(BUILD_DIR)/$(SRC_DIR)/action.o $(BUILD_DIR)/$(SRC_DIR)/process.o $(BUILD_DIR)/$(SRC_DIR)/monitor.o $(BUILD_DIR)/$(SRC_DIR)/log.o $(BUILD_DIR)/$(VENDOR)/toml.o | $(BUILD_DIR)
	$(CC) $(CFLAGS) $< $(BUILD_DIR)/$(SRC_DIR)/util.o $(BUILD_DIR)/$(SRC_DIR)/config.o $(BUILD_DIR)/$(SRC_DIR)/decision.o $(BUILD_DIR)/$(SRC_DIR)/predictor.o $(BUILD_DIR)/$(SRC_DIR)/action.o $(BUILD_DIR)/$(SRC_DIR)/process.o $(BUILD_DIR)/$(SRC_DIR)/monitor.o $(BUILD_DIR)/$(SRC_DIR)/log.o $(BUILD_DIR)/$(VENDOR)/toml.o -o $@ $(LDFLAGS)

test: $(TEST_BINS)
	@echo "==> Running tests..."
	@failed=0; \
	for t in $(TEST_BINS); do \
		echo "--- $$t ---"; \
		if ./$$t; then echo "PASS: $$t"; else echo "FAIL: $$t"; failed=1; fi; \
	done; \
	if [ -f $(TEST_DIR)/test_socket_fuzz.sh ]; then \
		echo "--- test_socket_fuzz.sh ---"; \
		if bash $(TEST_DIR)/test_socket_fuzz.sh; then echo "PASS: test_socket_fuzz.sh"; else echo "FAIL: test_socket_fuzz.sh"; failed=1; fi; \
	fi; \
	if [ $$failed -eq 0 ]; then echo "==> All tests passed"; else echo "==> Some tests FAILED"; exit 1; fi

run: $(MAIN_BIN)
	./$(MAIN_BIN)

clean:
	rm -rf $(BUILD_DIR) $(MAIN_BIN)

.PHONY: all test run clean
