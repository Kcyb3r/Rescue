#include "config.h"
#include "toml.h"

void config_set_defaults(rescue_config_t *cfg) {
    memset(cfg, 0, sizeof(*cfg));
    cfg->ram_warn_pct          = 90.0;
    cfg->ram_critical_pct      = 97.0;
    cfg->ram_danger_pct        = 99.0;
    cfg->prediction_horizon_s  = 20;
    cfg->poll_interval_s       = 2;
    cfg->escalation_delay_s    = 10;
    cfg->w_ram_footprint       = 0.35;
    cfg->w_user_active         = 0.25;
    cfg->w_priority_tier       = 0.25;
    cfg->w_idle_time           = 0.15;
    cfg->never_close_count     = 0;
    cfg->close_first_count     = 0;
    cfg->leak_detection_enabled      = true;
    cfg->leak_growth_threshold_pct   = 50.0;
    cfg->leak_min_samples            = 10;
    cfg->always_ask_before_kill      = false;
    cfg->log_level                   = 1;
}

static int read_double(toml_table_t *t, const char *key, double *out) {
    toml_datum_t d = toml_double_in(t, key);
    if (d.ok) { *out = d.u.d; return 0; }
    return -1;
}

static int read_int(toml_table_t *t, const char *key, int *out) {
    toml_datum_t d = toml_int_in(t, key);
    if (d.ok) { *out = (int)d.u.i; return 0; }
    return -1;
}

static int read_bool(toml_table_t *t, const char *key, bool *out) {
    toml_datum_t d = toml_bool_in(t, key);
    if (d.ok) { *out = d.u.b; return 0; }
    return -1;
}

static void read_string_array(toml_table_t *t, const char *key,
                              char arr[][MAX_NAME_LEN], int *count, int max) {
    toml_array_t *a = toml_array_in(t, key);
    if (!a) { *count = 0; return; }
    int n = toml_array_nelem(a);
    if (n > max) n = max;
    *count = 0;
    for (int i = 0; i < n; i++) {
        toml_datum_t d = toml_string_at(a, i);
        if (d.ok && d.u.s) {
            strncpy(arr[*count], d.u.s, MAX_NAME_LEN - 1);
            arr[*count][MAX_NAME_LEN - 1] = '\0';
            (*count)++;
            free(d.u.s);
        }
    }
}

int config_load(rescue_config_t *cfg, const char *path) {
    config_set_defaults(cfg);

    FILE *fp = fopen(path, "r");
    if (!fp) {
        fprintf(stderr, "[config] No config file at %s, using defaults\n", path);
        return 0;
    }

    char errbuf[256];
    toml_table_t *conf = toml_parse_file(fp, errbuf, sizeof(errbuf));
    fclose(fp);
    if (!conf) {
        fprintf(stderr, "[config] Parse error: %s\n", errbuf);
        return -1;
    }

    toml_table_t *thr = toml_table_in(conf, "thresholds");
    if (thr) {
        read_double(thr, "ram_warn_pct",          &cfg->ram_warn_pct);
        read_double(thr, "ram_critical_pct",       &cfg->ram_critical_pct);
        read_double(thr, "ram_danger_pct",         &cfg->ram_danger_pct);
        read_int(thr,    "prediction_horizon_s",    &cfg->prediction_horizon_s);
    }

    toml_table_t *intv = toml_table_in(conf, "intervals");
    if (intv) {
        read_int(intv, "poll_interval_s",    &cfg->poll_interval_s);
        read_int(intv, "escalation_delay_s", &cfg->escalation_delay_s);
    }

    toml_table_t *wt = toml_table_in(conf, "weights");
    if (wt) {
        read_double(wt, "ram_footprint", &cfg->w_ram_footprint);
        read_double(wt, "user_active",   &cfg->w_user_active);
        read_double(wt, "priority_tier", &cfg->w_priority_tier);
        read_double(wt, "idle_time",     &cfg->w_idle_time);
    }

    toml_table_t *pr = toml_table_in(conf, "priority");
    if (pr) {
        read_string_array(pr, "never_close", cfg->never_close,
                          &cfg->never_close_count, MAX_WHITELIST);
        read_string_array(pr, "close_first", cfg->close_first,
                          &cfg->close_first_count, MAX_BLACKLIST);
    }

    toml_table_t *ld = toml_table_in(conf, "leak_detection");
    if (ld) {
        read_bool(ld,  "enabled",              &cfg->leak_detection_enabled);
        read_double(ld, "growth_threshold_pct", &cfg->leak_growth_threshold_pct);
        read_int(ld,    "min_samples",          &cfg->leak_min_samples);
    }

    toml_table_t *sf = toml_table_in(conf, "safety");
    if (sf) {
        read_bool(sf, "always_ask_before_kill", &cfg->always_ask_before_kill);
    }

    toml_free(conf);

    if (cfg->log_level >= 1) {
        fprintf(stderr, "[config] Loaded: warn=%.0f%% critical=%.0f%% danger=%.0f%% poll=%ds\n",
                cfg->ram_warn_pct, cfg->ram_critical_pct, cfg->ram_danger_pct,
                cfg->poll_interval_s);
    }
    return 0;
}
