#include "monitor.h"
#include "process.h"
#include "config.h"
#include "util.h"
#include <pthread.h>

#define PROC_RETRY_COUNT 3
#define PROC_RETRY_DELAY_US 10000

static FILE *fopen_retry(const char *path, const char *mode) {
    for (int attempt = 0; attempt < PROC_RETRY_COUNT; attempt++) {
        FILE *fp = fopen(path, mode);
        if (fp) return fp;
        if (errno != EINTR && errno != EAGAIN) break;
        usleep(PROC_RETRY_DELAY_US);
    }
    return NULL;
}

int monitor_init(rescue_state_t *state) {
    state->timer_fd = timerfd_create(CLOCK_MONOTONIC, TFD_NONBLOCK | TFD_CLOEXEC);
    if (state->timer_fd < 0) {
        perror("timerfd_create");
        return -1;
    }

    struct itimerspec its = {
        .it_interval = { .tv_sec = state->config.poll_interval_s, .tv_nsec = 0 },
        .it_value    = { .tv_sec = state->config.poll_interval_s, .tv_nsec = 0 },
    };
    timerfd_settime(state->timer_fd, 0, &its, NULL);

    state->epoll_fd = epoll_create1(EPOLL_CLOEXEC);
    if (state->epoll_fd < 0) {
        perror("epoll_create1");
        close(state->timer_fd);
        return -1;
    }

    struct epoll_event ev = {
        .events = EPOLLIN,
        .data.fd = state->timer_fd,
    };
    epoll_ctl(state->epoll_fd, EPOLL_CTL_ADD, state->timer_fd, &ev);

    fprintf(stderr, "[monitor] Initialized, polling every %ds\n", state->config.poll_interval_s);
    return 0;
}

int monitor_read_system(rescue_state_t *state) {
    system_metrics_t *m = &state->metrics;
    clock_gettime(CLOCK_REALTIME, &m->timestamp);

    FILE *fp = fopen_retry("/proc/meminfo", "r");
    if (!fp) return -1;
    char line[256];
    unsigned long mem_total = 0, mem_avail = 0, swap_total = 0, swap_free = 0;
    while (fgets(line, sizeof(line), fp)) {
        if (sscanf(line, "MemTotal: %lu kB", &mem_total) == 1) continue;
        if (sscanf(line, "MemAvailable: %lu kB", &mem_avail) == 1) continue;
        if (sscanf(line, "SwapTotal: %lu kB", &swap_total) == 1) continue;
        if (sscanf(line, "SwapFree: %lu kB", &swap_free) == 1) continue;
    }
    fclose(fp);

    m->ram_total_mb    = mem_total / 1024.0;
    m->ram_available_mb = mem_avail / 1024.0;
    m->ram_used_mb     = m->ram_total_mb - m->ram_available_mb;
    m->ram_pct         = (m->ram_total_mb > 0) ? (m->ram_used_mb / m->ram_total_mb) * 100.0 : 0;
    m->swap_total_mb   = swap_total / 1024.0;
    m->swap_used_mb    = (swap_total - swap_free) / 1024.0;
    m->swap_pct        = (m->swap_total_mb > 0) ? (m->swap_used_mb / m->swap_total_mb) * 100.0 : 0;

    fp = fopen_retry("/proc/pressure/memory", "r");
    if (fp) {
        while (fgets(line, sizeof(line), fp)) {
            double avg10 = 0, avg60 = 0, avg300 = 0;
            if (sscanf(line, "some avg10=%lf avg60=%lf avg300=%lf",
                       &avg10, &avg60, &avg300) == 3) {
                m->psi_avg10  = avg10;
                m->psi_avg60  = avg60;
                m->psi_avg300 = avg300;
            }
        }
        fclose(fp);
    }

    fp = fopen_retry("/proc/stat", "r");
    if (fp) {
        unsigned long user = 0, nice = 0, system = 0, idle = 0, iowait = 0;
        if (fscanf(fp, "cpu %lu %lu %lu %lu %lu", &user, &nice, &system, &idle, &iowait) == 5) {
            m->cpu_user   = user + nice;
            m->cpu_system = system;
            m->cpu_idle   = idle;
            m->cpu_iowait = iowait;
        }
        fclose(fp);
    }

    return 0;
}

int monitor_read_processes(rescue_state_t *state) {
    return process_enumerate(state);
}

int monitor_run_loop(rescue_state_t *state) {
    fprintf(stderr, "[monitor] Starting event loop\n");
    struct epoll_event events[1];

    while (state->running) {
        int nfds = epoll_wait(state->epoll_fd, events, 1, -1);
        if (nfds < 0) {
            if (errno == EINTR) continue;
            perror("epoll_wait");
            break;
        }

        for (int i = 0; i < nfds; i++) {
            if (events[i].data.fd == state->timer_fd) {
                uint64_t expirations;
                ssize_t rd = read(state->timer_fd, &expirations, sizeof(expirations));
                (void)rd;

                monitor_read_system(state);
                monitor_read_processes(state);

                event_t ev = {
                    .type = EVENT_METRIC_TICK,
                    .source_module = 0,
                    .target_pid = 0,
                };
                event_queue_push(&state->event_queue, &ev);
            }
        }
    }

    fprintf(stderr, "[monitor] Event loop exiting\n");
    return 0;
}
