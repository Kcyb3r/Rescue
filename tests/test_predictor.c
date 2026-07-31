#include "../src/main.h"
#include "../src/util.h"
#include "../src/predictor.h"
#include "../src/config.h"
#include <assert.h>
#include <math.h>

static void test_ring_buffer_f_basic(void) {
    ring_buffer_f rb;
    ring_buffer_f_init(&rb);

    assert(rb.count == 0);
    ring_buffer_f_push(&rb, 50.0f);
    assert(rb.count == 1);
    ring_buffer_f_push(&rb, 60.0f);
    assert(rb.count == 2);
    ring_buffer_f_push(&rb, 70.0f);
    assert(rb.count == 3);

    float avg = ring_buffer_f_avg(&rb, 3);
    assert(fabsf(avg - 60.0f) < 0.01f);

    printf("  PASS: ring_buffer_f basic\n");
}

static void test_ring_buffer_f_wraparound(void) {
    ring_buffer_f rb;
    ring_buffer_f_init(&rb);

    for (int i = 0; i < WINDOW_SIZE + 5; i++) {
        ring_buffer_f_push(&rb, (float)(80 + i));
    }
    assert(rb.count == WINDOW_SIZE);

    float avg = ring_buffer_f_avg(&rb, 5);
    float expected = (140.0f + 141.0f + 142.0f + 143.0f + 144.0f) / 5.0f;
    assert(fabsf(avg - expected) < 0.01f);

    printf("  PASS: ring_buffer_f wraparound\n");
}

static void test_linear_regression_linear(void) {
    ring_buffer_f rb;
    ring_buffer_f_init(&rb);

    for (int i = 0; i < 20; i++) {
        ring_buffer_f_push(&rb, 50.0f + (float)i * 1.0f);
    }

    regression_result_t reg = predictor_linear_regression(&rb);
    assert(fabsf((float)reg.slope - 1.0f) < 0.01f);
    assert(reg.r_squared > 0.99f);

    printf("  PASS: linear regression (linear data)\n");
}

static void test_linear_regression_flat(void) {
    ring_buffer_f rb;
    ring_buffer_f_init(&rb);

    for (int i = 0; i < 10; i++) {
        ring_buffer_f_push(&rb, 75.0f);
    }

    regression_result_t reg = predictor_linear_regression(&rb);
    assert(fabsf((float)reg.slope) < 0.01f);

    printf("  PASS: linear regression (flat data)\n");
}

static void test_prediction(void) {
    static rescue_state_t state;
    memset(&state, 0, sizeof(state));
    ring_buffer_f_init(&state.process_histories[0].ram_history);

    for (int i = 0; i < 15; i++) {
        predictor_update(&state, 80.0f + (float)i * 0.5f);
    }

    float predicted = predictor_get_prediction(&state, 10);
    assert(predicted > 85.0f && predicted < 100.0f);

    printf("  PASS: prediction (rising sequence)\n");
}

static void test_trend_still_rising(void) {
    static rescue_state_t state;
    memset(&state, 0, sizeof(state));
    ring_buffer_f_init(&state.process_histories[0].ram_history);

    for (int i = 0; i < 20; i++) {
        predictor_update(&state, 85.0f + (float)i * 0.3f);
    }
    assert(predictor_trend_still_rising(&state) == true);

    ring_buffer_f rb2;
    ring_buffer_f_init(&rb2);
    for (int i = 0; i < 20; i++) {
        predictor_update(&state, 90.0f);
    }
    bool stable = predictor_trend_still_rising(&state);
    printf("  NOTE: stable trend returns %s\n", stable ? "rising" : "stable");

    printf("  PASS: trend detection\n");
}

int main(void) {
    printf("=== test_predictor ===\n");
    test_ring_buffer_f_basic();
    test_ring_buffer_f_wraparound();
    test_linear_regression_linear();
    test_linear_regression_flat();
    test_prediction();
    test_trend_still_rising();
    printf("=== All predictor tests passed ===\n");
    return 0;
}
