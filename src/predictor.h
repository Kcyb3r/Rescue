#ifndef RESCUE_PREDICTOR_H
#define RESCUE_PREDICTOR_H

#include "main.h"

typedef struct {
    double slope;
    double intercept;
    double r_squared;
    int n_points;
} regression_result_t;

void predictor_init(rescue_state_t *state);
void predictor_update(rescue_state_t *state, float ram_pct);
float predictor_get_prediction(const rescue_state_t *state, int horizon_samples);
float predictor_get_trend(const rescue_state_t *state);
regression_result_t predictor_linear_regression(const ring_buffer_f *rb);
bool predictor_trend_still_rising(const rescue_state_t *state);

#endif
