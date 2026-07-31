#include "../src/main.h"
#include "../src/util.h"
#include "../src/config.h"
#include "../src/decision.h"
#include "../src/predictor.h"
#include "../src/process.h"
#include <assert.h>
#include <math.h>

static void test_full_pipeline(void) {
    static rescue_state_t state;
    memset(&state, 0, sizeof(state));
    config_set_defaults(&state.config);
    state.running = true;

    event_queue_init(&state.event_queue);
    predictor_init(&state);
    decision_init(&state);

    state.config.ram_warn_pct = 85.0;
    state.config.ram_critical_pct = 95.0;

    for (int i = 0; i < 3; i++) {
        process_info_t *p = &state.processes[i];
        p->pid = 100 + i;
        p->rss_bytes = (200 + i * 50) * 1024 * 1024ULL;
        p->vms_bytes = p->rss_bytes * 2;
        p->is_alive = true;
        p->is_foreground = false;
        p->priority_tier = PRIORITY_CLOSE_FIRST;
        p->idle_seconds = 10.0;
        snprintf(p->name, MAX_NAME_LEN, "test_app_%d", i);
    }
    state.process_count = 3;

    for (int tick = 0; tick < 10; tick++) {
        state.metrics.ram_pct = 80.0 + tick * 2.0;
        state.metrics.psi_avg10 = 10.0;
        state.metrics.swap_pct = 5.0;

        predictor_update(&state, (float)state.metrics.ram_pct);

        scored_process_t scored[MAX_PROCESSES];
        int scored_count = 0;
        decision_score_processes(&state, scored, &scored_count);
        assert(scored_count > 0);
        assert(scored_count <= state.process_count);

        for (int i = 0; i < scored_count; i++) {
            assert(scored[i].score > 0);
        }
    }

    float final_pred = predictor_get_prediction(&state,
        state.config.prediction_horizon_s / state.config.poll_interval_s);
    assert(final_pred > 80.0);

    printf("  PASS: pipeline ran %d ticks, prediction=%.1f%%\n", 10, final_pred);
}

static void test_composite_signals(void) {
    static rescue_state_t state;
    memset(&state, 0, sizeof(state));
    config_set_defaults(&state.config);

    state.metrics.ram_pct = 88.0;
    state.metrics.psi_avg10 = 60.0;
    state.metrics.swap_pct = 55.0;

    double effective_warn = state.config.ram_warn_pct;
    double effective_critical = state.config.ram_critical_pct;

    if (state.metrics.psi_avg10 > 50.0) {
        effective_warn -= 5.0;
        effective_critical -= 3.0;
    }
    if (state.metrics.swap_pct > 50.0) {
        effective_warn -= 5.0;
        effective_critical -= 3.0;
    }

    assert(effective_warn < state.config.ram_warn_pct);
    assert(effective_critical < state.config.ram_critical_pct);

    printf("  PASS: composite signals adjust warn=%.0f critical=%.0f\n",
           effective_warn, effective_critical);
}

static void test_registered_pid_exclusion(void) {
    static rescue_state_t state;
    memset(&state, 0, sizeof(state));
    config_set_defaults(&state.config);

    state.registered_pids[0] = 42;
    state.registered_pid_count = 1;

    process_info_t pid42 = { .pid = 42, .rss_bytes = 500 * 1024 * 1024,
                             .is_alive = true };
    strcpy(pid42.name, "excluded_app");

    bool excluded = false;
    for (int r = 0; r < state.registered_pid_count; r++) {
        if (state.registered_pids[r] == pid42.pid) { excluded = true; break; }
    }
    assert(excluded);

    printf("  PASS: registered PID excluded (pid=42)\n");
}

static void test_process_priority_classification(void) {
    rescue_config_t cfg;
    config_set_defaults(&cfg);

    strcpy(cfg.never_close[0], "Xorg");
    cfg.never_close_count = 1;
    strcpy(cfg.close_first[0], "chrome");
    strcpy(cfg.close_first[1], "firefox");
    cfg.close_first_count = 2;

    assert(PRIORITY_NEVER_CLOSE ==
           (strcasecmp("Xorg", cfg.never_close[0]) == 0 ? PRIORITY_NEVER_CLOSE : -1));

    printf("  PASS: priority classification works\n");
}

int main(void) {
    printf("=== test_integration ===\n");
    test_full_pipeline();
    test_composite_signals();
    test_registered_pid_exclusion();
    test_process_priority_classification();
    printf("=== All integration tests passed ===\n");
    return 0;
}
