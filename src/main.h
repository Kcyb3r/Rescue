#ifndef RESCUE_MAIN_H
#define RESCUE_MAIN_H

#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include <stdint.h>
#include <stdbool.h>
#include <time.h>
#include <signal.h>
#include <unistd.h>
#include <string.h>
#include <stdio.h>
#include <stdlib.h>
#include <errno.h>
#include <dirent.h>
#include <fcntl.h>
#include <math.h>
#include <pthread.h>
#include <ctype.h>
#include <sys/epoll.h>
#include <sys/timerfd.h>
#include <sys/types.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <sys/resource.h>
#include <sys/socket.h>
#include <sys/un.h>

#define RESCUE_VERSION "0.1.0"

#define WINDOW_SIZE         60
#define PID_SLOTS           4096
#define EVENT_QUEUE_SIZE    256
#define MAX_PROCESSES       1024
#define MAX_PATH_LEN        256
#define MAX_NAME_LEN        64
#define MAX_WHITELIST       64
#define MAX_BLACKLIST       64
#define MAX_NOTIFY_MSG      512

typedef enum {
    ACTION_NONE = 0,
    ACTION_NOTIFY,
    ACTION_SUSPEND,
    ACTION_CLOSE,
    ACTION_CONFIRM_KILL,
} action_level_t;

typedef enum {
    PRIORITY_NEVER_CLOSE = 0,
    PRIORITY_MIDDLE      = 1,
    PRIORITY_CLOSE_FIRST = 2,
    PRIORITY_CLOSE_WILD  = 3,
} priority_tier_t;

typedef enum {
    EVENT_METRIC_TICK = 0,
    EVENT_PROCESS_SCAN,
    EVENT_RISK_HIGH,
    EVENT_RISK_CRITICAL,
    EVENT_LEAK_SUSPECTED,
    EVENT_ACTION_TAKEN,
    EVENT_SHUTDOWN,
} event_type_t;

typedef struct {
    struct timespec timestamp;
    double ram_total_mb;
    double ram_used_mb;
    double ram_available_mb;
    double ram_pct;
    double swap_total_mb;
    double swap_used_mb;
    double swap_pct;
    double psi_avg10;
    double psi_avg60;
    double psi_avg300;
    uint64_t cpu_user;
    uint64_t cpu_system;
    uint64_t cpu_idle;
    uint64_t cpu_iowait;
} system_metrics_t;

typedef struct {
    pid_t pid;
    char name[MAX_NAME_LEN];
    uint64_t rss_bytes;
    uint64_t vms_bytes;
    uint64_t swap_bytes;
    int oom_score;
    int oom_score_adj;
    bool is_foreground;
    priority_tier_t priority_tier;
    double idle_seconds;
    int cpu_ticks;
    bool is_alive;
} process_info_t;

typedef struct {
    float samples[WINDOW_SIZE];
    int head;
    int count;
} ring_buffer_f;

typedef struct {
    uint64_t samples[WINDOW_SIZE];
    int head;
    int count;
} ring_buffer_u64;

typedef struct {
    event_type_t type;
    int source_module;
    pid_t target_pid;
    char payload[MAX_NOTIFY_MSG];
} event_t;

typedef struct {
    event_t events[EVENT_QUEUE_SIZE];
    int head;
    int tail;
    int count;
    pthread_mutex_t mutex;
} event_queue_t;

typedef struct {
    ring_buffer_f ram_history;
    ring_buffer_u64 rss_history;
    pid_t pid;
    char name[MAX_NAME_LEN];
    bool active;
    double growth_pct;
    bool leak_suspected;
    int sample_count;
    time_t last_notified_at;
} process_history_t;

typedef struct {
    double ram_warn_pct;
    double ram_critical_pct;
    double ram_danger_pct;
    int prediction_horizon_s;
    int poll_interval_s;
    int escalation_delay_s;
    double w_ram_footprint;
    double w_user_active;
    double w_priority_tier;
    double w_idle_time;
    char never_close[MAX_WHITELIST][MAX_NAME_LEN];
    int never_close_count;
    char close_first[MAX_BLACKLIST][MAX_NAME_LEN];
    int close_first_count;
    bool leak_detection_enabled;
    double leak_growth_threshold_pct;
    int leak_min_samples;
    bool always_ask_before_kill;
    int log_level;
} rescue_config_t;

typedef struct {
    system_metrics_t metrics;
    process_info_t processes[MAX_PROCESSES];
    int process_count;
    process_history_t process_histories[PID_SLOTS];
    rescue_config_t config;
    event_queue_t event_queue;
    bool running;
    int epoll_fd;
    int timer_fd;
    pid_t registered_pids[32];
    int registered_pid_count;
} rescue_state_t;

#endif
