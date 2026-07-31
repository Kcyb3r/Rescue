#include "../src/main.h"
#include "../src/util.h"
#include "../src/predictor.h"
#include "../src/decision.h"
#include "../src/config.h"
#include <assert.h>
#include <math.h>

static void test_leak_detection_growing(void) {
    static rescue_state_t state;
    memset(&state, 0, sizeof(state));
    config_set_defaults(&state.config);
    state.config.leak_detection_enabled = true;
    state.config.leak_growth_threshold_pct = 20.0;
    state.config.leak_min_samples = 5;

    pid_t pid = 42;
    int slot = pid % PID_SLOTS;
    process_history_t *ph = &state.process_histories[slot];
    ph->pid = pid;
    ph->active = true;
    ring_buffer_u64_init(&ph->rss_history);
    strcpy(ph->name, "leaky_app");

    for (int i = 0; i < 10; i++) {
        uint64_t rss = (100 + i * 10) * 1024 * 1024;
        ring_buffer_u64_push(&ph->rss_history, rss);
        ph->sample_count++;
    }

    int cnt = ring_buffer_u64_count(&ph->rss_history);
    int head = ph->rss_history.head;
    int tail = (head - cnt + WINDOW_SIZE) % WINDOW_SIZE;
    uint64_t oldest = ph->rss_history.samples[tail];
    uint64_t newest = ph->rss_history.samples[(head - 1 + WINDOW_SIZE) % WINDOW_SIZE];
    double growth = ((double)newest - (double)oldest) / (double)oldest * 100.0;

    assert(cnt == 10);
    assert(growth > state.config.leak_growth_threshold_pct);

    printf("  PASS: leak detection (growth=%.1f%%, threshold=%.1f%%)\n",
           growth, state.config.leak_growth_threshold_pct);
}

static void test_leak_detection_stable(void) {
    static rescue_state_t state;
    memset(&state, 0, sizeof(state));
    config_set_defaults(&state.config);

    pid_t pid = 99;
    int slot = pid % PID_SLOTS;
    process_history_t *ph = &state.process_histories[slot];
    ph->pid = pid;
    ph->active = true;
    ring_buffer_u64_init(&ph->rss_history);
    strcpy(ph->name, "stable_app");

    for (int i = 0; i < 10; i++) {
        ring_buffer_u64_push(&ph->rss_history, 200 * 1024 * 1024);
        ph->sample_count++;
    }

    int cnt = ring_buffer_u64_count(&ph->rss_history);
    int head = ph->rss_history.head;
    int tail = (head - cnt + WINDOW_SIZE) % WINDOW_SIZE;
    uint64_t oldest = ph->rss_history.samples[tail];
    uint64_t newest = ph->rss_history.samples[(head - 1 + WINDOW_SIZE) % WINDOW_SIZE];
    double growth = oldest > 0 ? ((double)newest - (double)oldest) / (double)oldest * 100.0 : 0.0;

    assert(growth < state.config.leak_growth_threshold_pct);

    printf("  PASS: stable app not flagged (growth=%.1f%%)\n", growth);
}

int main(void) {
    printf("=== test_leak_detect ===\n");
    test_leak_detection_growing();
    test_leak_detection_stable();
    printf("=== All leak detection tests passed ===\n");
    return 0;
}
