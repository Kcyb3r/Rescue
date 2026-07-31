#include "predictor.h"
#include "util.h"

void predictor_init(rescue_state_t *state) {
    ring_buffer_f_init(&state->process_histories[0].ram_history);
    fprintf(stderr, "[predictor] Initialized (window=%d samples)\n", WINDOW_SIZE);
}

void predictor_update(rescue_state_t *state, float ram_pct) {
    ring_buffer_f_push(&state->process_histories[0].ram_history, ram_pct);
}

float predictor_get_prediction(const rescue_state_t *state, int horizon_samples) {
    const ring_buffer_f *rb = &state->process_histories[0].ram_history;
    if (rb->count < 3) return ring_buffer_f_avg(rb, rb->count);

    regression_result_t reg = predictor_linear_regression(rb);
    float current_avg = ring_buffer_f_avg(rb, rb->count);
    float predicted = current_avg + reg.slope * (float)horizon_samples;

    if (predicted > 100.0f) predicted = 100.0f;
    if (predicted < 0.0f) predicted = 0.0f;
    return predicted;
}

float predictor_get_trend(const rescue_state_t *state) {
    const ring_buffer_f *rb = &state->process_histories[0].ram_history;
    if (rb->count < 3) return 0.0f;
    regression_result_t reg = predictor_linear_regression(rb);
    return (float)reg.slope;
}

regression_result_t predictor_linear_regression(const ring_buffer_f *rb) {
    regression_result_t result = {0, 0, 0, 0};
    int n = rb->count;
    if (n < 2) return result;

    int start = (rb->head - n + WINDOW_SIZE) % WINDOW_SIZE;
    double sum_x = 0, sum_y = 0, sum_xy = 0, sum_x2 = 0, sum_y2 = 0;

    for (int i = 0; i < n; i++) {
        int idx = (start + i) % WINDOW_SIZE;
        double x = (double)i;
        double y = (double)rb->samples[idx];
        sum_x  += x;
        sum_y  += y;
        sum_xy += x * y;
        sum_x2 += x * x;
        sum_y2 += y * y;
    }

    double denom = n * sum_x2 - sum_x * sum_x;
    if (fabs(denom) < 1e-10) {
        result.slope = 0;
        result.intercept = sum_y / n;
        return result;
    }

    result.slope = (n * sum_xy - sum_x * sum_y) / denom;
    result.intercept = (sum_y - result.slope * sum_x) / n;

    double ss_res = 0, ss_tot = 0;
    double mean_y = sum_y / n;
    for (int i = 0; i < n; i++) {
        int idx = (start + i) % WINDOW_SIZE;
        double y = (double)rb->samples[idx];
        double y_hat = result.slope * i + result.intercept;
        ss_res += (y - y_hat) * (y - y_hat);
        ss_tot += (y - mean_y) * (y - mean_y);
    }
    result.r_squared = (ss_tot > 1e-10) ? 1.0 - ss_res / ss_tot : 0;
    result.n_points = n;
    return result;
}

bool predictor_trend_still_rising(const rescue_state_t *state) {
    const ring_buffer_f *rb = &state->process_histories[0].ram_history;
    if (rb->count < 5) return false;

    int n = rb->count;
    int start = (rb->head - n + WINDOW_SIZE) % WINDOW_SIZE;
    int half = n / 2;

    float first_half_avg = 0, second_half_avg = 0;
    for (int i = 0; i < half; i++) {
        first_half_avg += rb->samples[(start + i) % WINDOW_SIZE];
    }
    for (int i = half; i < n; i++) {
        second_half_avg += rb->samples[(start + i) % WINDOW_SIZE];
    }
    first_half_avg /= half;
    second_half_avg /= (n - half);

    return second_half_avg > first_half_avg + 0.5f;
}
