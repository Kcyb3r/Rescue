#include "../src/main.h"
#include "../src/util.h"
#include "../src/decision.h"
#include "../src/config.h"
#include <assert.h>
#include <math.h>

static void test_scoring_basic(void) {
    static rescue_state_t state;
    memset(&state, 0, sizeof(state));
    config_set_defaults(&state.config);

    state.process_count = 3;

    state.processes[0] = (process_info_t){
        .pid = 100, .rss_bytes = 500 * 1024 * 1024,
        .is_foreground = false, .priority_tier = PRIORITY_CLOSE_FIRST,
        .idle_seconds = 3600, .is_alive = true,
    };
    strcpy(state.processes[0].name, "firefox");

    state.processes[1] = (process_info_t){
        .pid = 200, .rss_bytes = 200 * 1024 * 1024,
        .is_foreground = true, .priority_tier = PRIORITY_MIDDLE,
        .idle_seconds = 0, .is_alive = true,
    };
    strcpy(state.processes[1].name, "code");

    state.processes[2] = (process_info_t){
        .pid = 300, .rss_bytes = 800 * 1024 * 1024,
        .is_foreground = false, .priority_tier = PRIORITY_CLOSE_FIRST,
        .idle_seconds = 1800, .is_alive = true,
    };
    strcpy(state.processes[2].name, "spotify");

    scored_process_t scored[MAX_PROCESSES];
    int count = 0;
    decision_score_processes(&state, scored, &count);

    assert(count == 3);
    assert(scored[0].score >= scored[1].score);
    assert(scored[1].score >= scored[2].score);

    printf("  PASS: scoring basic (sorted=%d)\n", count);
    for (int i = 0; i < count; i++) {
        printf("    #%d: %s score=%.1f\n", i,
               state.processes[scored[i].process_index].name,
               scored[i].score);
    }
}

static void test_foreground_deprioritized(void) {
    static rescue_state_t state;
    memset(&state, 0, sizeof(state));
    config_set_defaults(&state.config);

    state.process_count = 2;
    state.processes[0] = (process_info_t){
        .pid = 100, .rss_bytes = 500 * 1024 * 1024,
        .is_foreground = false, .priority_tier = PRIORITY_MIDDLE,
        .idle_seconds = 600, .is_alive = true,
    };
    strcpy(state.processes[0].name, "bg_app");

    state.processes[1] = (process_info_t){
        .pid = 200, .rss_bytes = 500 * 1024 * 1024,
        .is_foreground = true, .priority_tier = PRIORITY_MIDDLE,
        .idle_seconds = 600, .is_alive = true,
    };
    strcpy(state.processes[1].name, "fg_app");

    scored_process_t scored[MAX_PROCESSES];
    int count = 0;
    decision_score_processes(&state, scored, &count);

    assert(count == 2);
    int fg_idx = -1, bg_idx = -1;
    for (int i = 0; i < count; i++) {
        if (strcmp(state.processes[scored[i].process_index].name, "fg_app") == 0) fg_idx = i;
        if (strcmp(state.processes[scored[i].process_index].name, "bg_app") == 0) bg_idx = i;
    }
    assert(bg_idx < fg_idx);

    printf("  PASS: foreground deprioritized (bg=#%d fg=#%d)\n", bg_idx, fg_idx);
}

static void test_never_close_excluded(void) {
    static rescue_state_t state;
    memset(&state, 0, sizeof(state));
    config_set_defaults(&state.config);

    state.process_count = 2;
    state.processes[0] = (process_info_t){
        .pid = 100, .rss_bytes = 1000 * 1024 * 1024,
        .priority_tier = PRIORITY_NEVER_CLOSE, .is_alive = true,
    };
    strcpy(state.processes[0].name, "sshd");

    state.processes[1] = (process_info_t){
        .pid = 200, .rss_bytes = 100 * 1024 * 1024,
        .priority_tier = PRIORITY_CLOSE_FIRST, .is_alive = true,
    };
    strcpy(state.processes[1].name, "firefox");

    scored_process_t scored[MAX_PROCESSES];
    int count = 0;
    decision_score_processes(&state, scored, &count);

    assert(count == 1);
    assert(strcmp(state.processes[scored[0].process_index].name, "firefox") == 0);

    printf("  PASS: never_close excluded\n");
}

static void test_action_determination(void) {
    static rescue_state_t state;
    memset(&state, 0, sizeof(state));
    config_set_defaults(&state.config);

    action_level_t a;

    a = decision_determine_action(&state, 85.0, 92.0, PRIORITY_MIDDLE);
    assert(a == ACTION_NONE);

    a = decision_determine_action(&state, 92.0, 98.0, PRIORITY_MIDDLE);
    assert(a == ACTION_NOTIFY);

    a = decision_determine_action(&state, 98.0, 99.0, PRIORITY_MIDDLE);
    assert(a == ACTION_SUSPEND);

    a = decision_determine_action(&state, 99.5, 99.8, PRIORITY_CLOSE_FIRST);
    assert(a == ACTION_CLOSE);

    a = decision_determine_action(&state, 99.5, 99.8, PRIORITY_NEVER_CLOSE);
    assert(a == ACTION_CONFIRM_KILL);

    printf("  PASS: action determination\n");
}

int main(void) {
    printf("=== test_decision ===\n");
    test_scoring_basic();
    test_foreground_deprioritized();
    test_never_close_excluded();
    test_action_determination();
    printf("=== All decision tests passed ===\n");
    return 0;
}
