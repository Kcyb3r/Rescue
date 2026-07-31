#ifndef RESCUE_DECISION_H
#define RESCUE_DECISION_H

#include "main.h"

typedef struct {
    int process_index;
    double score;
} scored_process_t;

void decision_init(rescue_state_t *state);
void decision_score_processes(rescue_state_t *state,
                              scored_process_t *out, int *out_count);
int  decision_select_target(const scored_process_t *scored, int count);
action_level_t decision_determine_action(const rescue_state_t *state,
                                         double ram_pct, double predicted_pct,
                                         priority_tier_t tier);

#endif
