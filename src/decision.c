#include "decision.h"
#include "util.h"

void decision_init(rescue_state_t *state) {
    (void)state;
    fprintf(stderr, "[decision] Initialized (weights: ram=%.2f active=%.2f priority=%.2f idle=%.2f)\n",
            state->config.w_ram_footprint, state->config.w_user_active,
            state->config.w_priority_tier, state->config.w_idle_time);
}

static double normalize(double value, double max_val) {
    if (max_val <= 0) return 0;
    double v = value / max_val;
    return (v > 1.0) ? 1.0 : ((v < 0.0) ? 0.0 : v);
}

void decision_score_processes(rescue_state_t *state,
                              scored_process_t *out, int *out_count) {
    const rescue_config_t *cfg = &state->config;
    *out_count = 0;

    uint64_t max_rss = 1;
    for (int i = 0; i < state->process_count; i++) {
        if (state->processes[i].rss_bytes > max_rss)
            max_rss = state->processes[i].rss_bytes;
    }

    for (int i = 0; i < state->process_count && *out_count < MAX_PROCESSES; i++) {
        process_info_t *p = &state->processes[i];
        if (!p->is_alive || p->rss_bytes == 0) continue;
        if (p->priority_tier == PRIORITY_NEVER_CLOSE && !cfg->always_ask_before_kill) continue;

        double ram_norm = normalize((double)p->rss_bytes, (double)max_rss);
        double active   = p->is_foreground ? 1.0 : 0.0;
        double pri_norm = normalize((double)p->priority_tier, 3.0);
        double idle_norm = normalize(p->idle_seconds, 3600.0);

        double score = (cfg->w_ram_footprint * ram_norm)
                     + (cfg->w_user_active * (1.0 - active))
                     + (cfg->w_priority_tier * pri_norm)
                     + (cfg->w_idle_time * idle_norm);

        score *= 100.0;

        out[*out_count].process_index = i;
        out[*out_count].score = score;
        (*out_count)++;
    }

    for (int i = 0; i < *out_count - 1; i++) {
        for (int j = i + 1; j < *out_count; j++) {
            if (out[j].score > out[i].score) {
                scored_process_t tmp = out[i];
                out[i] = out[j];
                out[j] = tmp;
            }
        }
    }
}

int decision_select_target(const scored_process_t *scored, int count) {
    if (count == 0) return -1;
    return scored[0].process_index;
}

action_level_t decision_determine_action(const rescue_state_t *state,
                                         double ram_pct, double predicted_pct,
                                         priority_tier_t tier) {
    const rescue_config_t *cfg = &state->config;

    if (predicted_pct > cfg->ram_critical_pct) {
        if (ram_pct > cfg->ram_danger_pct) {
            if (tier == PRIORITY_NEVER_CLOSE) {
                return ACTION_CONFIRM_KILL;
            }
            return ACTION_CLOSE;
        }
        if (ram_pct > cfg->ram_critical_pct) {
            return ACTION_SUSPEND;
        }
        return ACTION_NOTIFY;
    }

    if (ram_pct > cfg->ram_warn_pct) {
        return ACTION_NOTIFY;
    }

    return ACTION_NONE;
}
