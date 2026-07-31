#include "main.h"
#include "config.h"
#include "monitor.h"
#include "predictor.h"
#include "decision.h"
#include "action.h"
#include "process.h"
#include "log.h"
#include "util.h"
#include "socket_server.h"
#include <sys/file.h>
#include <sys/stat.h>

static rescue_state_t state;
static int server_fd = -1;
static volatile sig_atomic_t shutdown_requested = 0;
static volatile sig_atomic_t reload_requested = 0;
static const char *g_config_path = NULL;
static const char *g_log_path = NULL;
static int lock_fd = -1;

static void runtime_dir(char *out, size_t sz) {
    const char *xdg = getenv("XDG_RUNTIME_DIR");
    if (xdg && *xdg) {
        snprintf(out, sz, "%s", xdg);
        return;
    }
    snprintf(out, sz, "/tmp");
}

static const char *default_log_path(void) {
    static char path[512];
    const char *home = getenv("HOME");
    if (home && *home) {
        snprintf(path, sizeof(path), "%s/.local/share/rescue/rescue.log", home);
    } else {
        snprintf(path, sizeof(path), "/tmp/rescue.log");
    }
    return path;
}

static int acquire_singleton_lock(void) {
    char dir[256];
    char path[512];
    runtime_dir(dir, sizeof(dir));
    snprintf(path, sizeof(path), "%s/rescue.lock", dir);

    lock_fd = open(path, O_CREAT | O_RDWR, 0600);
    if (lock_fd < 0) {
        fprintf(stderr, "[main] Cannot open lock file %s: %s\n", path, strerror(errno));
        return -1;
    }
    if (flock(lock_fd, LOCK_EX | LOCK_NB) < 0) {
        fprintf(stderr, "[main] RESCUE is already running "
                        "(another instance holds the lock).\n");
        fprintf(stderr, "[main] Lock file: %s\n", path);
        close(lock_fd);
        lock_fd = -1;
        return -1;
    }
    off_t trunc_rc = ftruncate(lock_fd, 0);
    (void)trunc_rc;
    dprintf(lock_fd, "%d\n", getpid());
    fprintf(stderr, "[main] Singleton lock acquired (%s)\n", path);
    return 0;
}

static void release_singleton_lock(void) {
    if (lock_fd >= 0) {
        flock(lock_fd, LOCK_UN);
        close(lock_fd);
        lock_fd = -1;
    }
}

static void write_pid_file(void) {
    char dir[256];
    char path[512];
    runtime_dir(dir, sizeof(dir));
    snprintf(path, sizeof(path), "%s/rescue.pid", dir);
    FILE *fp = fopen(path, "w");
    if (fp) {
        fprintf(fp, "%d\n", getpid());
        fclose(fp);
    }
}

static void remove_pid_file(void) {
    char dir[256];
    char path[512];
    runtime_dir(dir, sizeof(dir));
    snprintf(path, sizeof(path), "%s/rescue.pid", dir);
    unlink(path);
}

static int self_executable(char *out, size_t sz) {
    ssize_t len = readlink("/proc/self/exe", out, sz - 1);
    if (len <= 0) return -1;
    out[len] = '\0';
    return 0;
}

static int check_running(void) {
    char dir[256];
    char path[512];
    runtime_dir(dir, sizeof(dir));
    snprintf(path, sizeof(path), "%s/rescue.pid", dir);

    FILE *fp = fopen(path, "r");
    if (fp) {
        char buf[32];
        if (fgets(buf, sizeof(buf), fp)) {
            fclose(fp);
            long pid = atol(buf);
            if (pid > 0 && kill((pid_t)pid, 0) == 0) {
                printf("RESCUE: running (pid %ld)\n", pid);
                return 0;
            }
        } else {
            fclose(fp);
        }
    }

    snprintf(path, sizeof(path), "%s/rescue.lock", dir);
    int lockfd = open(path, O_RDWR);
    if (lockfd >= 0) {
        if (flock(lockfd, LOCK_EX | LOCK_NB) == 0) {
            flock(lockfd, LOCK_UN);
        } else if (errno == EWOULDBLOCK) {
            printf("RESCUE: running (singleton lock held at %s)\n", path);
            close(lockfd);
            return 0;
        }
        close(lockfd);
    }

    printf("RESCUE: not running (no lock held, no live pid at %s)\n", path);
    return 1;
}

static int install_autostart(void) {
    char exe[1024];
    if (self_executable(exe, sizeof(exe)) < 0) {
        fprintf(stderr, "Cannot resolve own executable path\n");
        return 1;
    }
    const char *config = getenv("XDG_CONFIG_HOME");
    char dir[512], path[1024];
    if (config && *config) {
        snprintf(dir, sizeof(dir), "%s/autostart", config);
    } else {
        const char *home = getenv("HOME");
        if (!home || !*home) { fprintf(stderr, "No HOME set\n"); return 1; }
        snprintf(dir, sizeof(dir), "%s/.config/autostart", home);
    }
    if (mkdir(dir, 0755) < 0 && errno != EEXIST) {
        perror("mkdir autostart dir");
        return 1;
    }
    snprintf(path, sizeof(path), "%s/rescue.desktop", dir);
    FILE *fp = fopen(path, "w");
    if (!fp) { perror("fopen desktop file"); return 1; }
    fprintf(fp,
        "[Desktop Entry]\n"
        "Type=Application\n"
        "Name=RESCUE Memory Manager\n"
        "Comment=Prevents system freezes from memory exhaustion\n"
        "Exec=\"%s\" --daemon\n"
        "Terminal=false\n"
        "X-GNOME-Autostart-enabled=true\n"
        "X-GNOME-Autostart-Delay=5\n",
        exe);
    fclose(fp);
    printf("Autostart installed: %s\n", path);
    return 0;
}

static int remove_autostart(void) {
    const char *config = getenv("XDG_CONFIG_HOME");
    char dir[512], path[1024];
    if (config && *config) {
        snprintf(dir, sizeof(dir), "%s/autostart", config);
    } else {
        const char *home = getenv("HOME");
        if (!home || !*home) { fprintf(stderr, "No HOME set\n"); return 1; }
        snprintf(dir, sizeof(dir), "%s/.config/autostart", home);
    }
    snprintf(path, sizeof(path), "%s/rescue.desktop", dir);
    if (unlink(path) == 0) {
        printf("Autostart removed: %s\n", path);
        return 0;
    }
    printf("No autostart entry at %s\n", path);
    return 1;
}

static int install_systemd_unit(void) {
    char exe[1024];
    if (self_executable(exe, sizeof(exe)) < 0) {
        fprintf(stderr, "Cannot resolve own executable path\n");
        return 1;
    }
    const char *config = getenv("XDG_CONFIG_HOME");
    char dir[512], path[1024];
    if (config && *config) {
        snprintf(dir, sizeof(dir), "%s/systemd/user", config);
    } else {
        const char *home = getenv("HOME");
        if (!home || !*home) { fprintf(stderr, "No HOME set\n"); return 1; }
        snprintf(dir, sizeof(dir), "%s/.config/systemd/user", home);
    }
    if (mkdir(dir, 0755) < 0 && errno != EEXIST) {
        perror("mkdir systemd dir");
        return 1;
    }
    snprintf(path, sizeof(path), "%s/rescue.service", dir);
    FILE *fp = fopen(path, "w");
    if (!fp) { perror("fopen service file"); return 1; }
    fprintf(fp,
        "[Unit]\n"
        "Description=RESCUE Memory Manager\n"
        "After=graphical-session.target\n"
        "\n"
        "[Service]\n"
        "Type=simple\n"
        "ExecStart=%s\n"
        "Restart=on-failure\n"
        "RestartSec=5\n"
        "\n"
        "[Install]\n"
        "WantedBy=default.target\n",
        exe);
    fclose(fp);
    printf("systemd user unit installed: %s\n", path);
    printf("Enable with:  systemctl --user enable --now rescue\n");
    return 0;
}

static int remove_systemd_unit(void) {
    const char *config = getenv("XDG_CONFIG_HOME");
    char dir[512], path[1024];
    if (config && *config) {
        snprintf(dir, sizeof(dir), "%s/systemd/user", config);
    } else {
        const char *home = getenv("HOME");
        if (!home || !*home) { fprintf(stderr, "No HOME set\n"); return 1; }
        snprintf(dir, sizeof(dir), "%s/.config/systemd/user", home);
    }
    snprintf(path, sizeof(path), "%s/rescue.service", dir);
    if (unlink(path) == 0) {
        printf("systemd user unit removed: %s\n", path);
        return 0;
    }
    printf("No systemd unit at %s\n", path);
    return 1;
}

static void signal_handler(int sig) {
    if (sig == SIGHUP) {
        reload_requested = 1;
        return;
    }
    shutdown_requested = 1;
    state.running = false;
}

static void daemonize(void) {
    pid_t pid = fork();
    if (pid < 0) {
        perror("fork");
        exit(1);
    }
    if (pid > 0) {
        fprintf(stderr, "[main] Daemonized (PID %d)\n", pid);
        _exit(0);
    }
    if (setsid() < 0) {
        perror("setsid");
        exit(1);
    }
    pid = fork();
    if (pid < 0) {
        perror("fork");
        exit(1);
    }
    if (pid > 0) _exit(0);

    int fd = open("/dev/null", O_RDWR);
    if (fd >= 0) {
        dup2(fd, STDIN_FILENO);
        dup2(fd, STDOUT_FILENO);
        dup2(fd, STDERR_FILENO);
        if (fd > 2) close(fd);
    }
}

static const char *find_config(void) {
    static const char *paths[] = {
        "rescue.toml",
        "./rescue.toml",
        "/etc/rescue/rescue.toml",
        "/home/arch/Music/Rescue/rescue.toml",
        NULL
    };
    for (int i = 0; paths[i]; i++) {
        FILE *f = fopen(paths[i], "r");
        if (f) { fclose(f); return paths[i]; }
    }
    return "rescue.toml";
}

static void reload_config_and_logs(void) {
    fprintf(stderr, "[main] SIGHUP received, reloading config and logs\n");
    const char *path = g_config_path ? g_config_path : find_config();
    config_load(&state.config, path);
    log_reopen();
    reload_requested = 0;
}

static void print_banner(void) {
    fprintf(stderr,
        "============================================\n"
        "  RESCUE v%s\n"
        "  Real-time Engine for System Crash and\n"
        "  Usage Elimination\n"
        "============================================\n", RESCUE_VERSION);
}

static void handle_risk_event(rescue_state_t *s) {
    double ram = s->metrics.ram_pct;
    double predicted = predictor_get_prediction(s, s->config.prediction_horizon_s / s->config.poll_interval_s);

    double effective_warn = s->config.ram_warn_pct;
    double effective_critical = s->config.ram_critical_pct;

    if (s->metrics.psi_avg10 > 50.0) {
        effective_warn -= 5.0;
        effective_critical -= 3.0;
    }
    if (s->metrics.swap_pct > 50.0) {
        effective_warn -= 5.0;
        effective_critical -= 3.0;
    }

    if (predicted <= effective_critical && ram <= effective_warn) {
        return;
    }

    scored_process_t scored[MAX_PROCESSES];
    int scored_count = 0;
    decision_score_processes(s, scored, &scored_count);

    int target = decision_select_target(scored, scored_count);
    if (target < 0) return;

    action_level_t action = decision_determine_action(s, ram, predicted,
                                                      s->processes[target].priority_tier);

    if (action == ACTION_NONE) return;

    fprintf(stderr, "[engine] RAM=%.1f%% predicted=%.1f%% target=%s score=%.1f action=%s\n",
            ram, predicted,
            s->processes[target].name,
            scored[0].score,
            action_level_name(action));

    action_execute(s, action, target);

    if ((action == ACTION_NOTIFY || action == ACTION_SUSPEND) &&
        predictor_trend_still_rising(s)) {
        fprintf(stderr, "[engine] Trend still rising after action, may escalate next cycle\n");
    }
}

static time_t last_leak_notify_at = 0;
#define LEAK_NOTIFY_COOLDOWN_S  300
#define LEAK_GLOBAL_RATE_S      60
#define LEAK_MIN_RSS_MB         10

static void handle_leak_detection(rescue_state_t *s) {
    if (!s->config.leak_detection_enabled) return;

    time_t now = time(NULL);

    for (int i = 0; i < s->process_count; i++) {
        process_info_t *p = &s->processes[i];
        if (!p->is_alive || p->rss_bytes == 0) continue;
        if (p->rss_bytes < (uint64_t)(LEAK_MIN_RSS_MB * 1024 * 1024)) continue;
        if (p->pid == getpid()) continue;

        bool excluded = false;
        for (int r = 0; r < s->registered_pid_count; r++) {
            if (s->registered_pids[r] == p->pid) { excluded = true; break; }
        }
        if (excluded) continue;

        int slot = p->pid % PID_SLOTS;
        process_history_t *ph = &s->process_histories[slot];

        if (ph->pid != p->pid || !ph->active) {
            ph->pid = p->pid;
            ph->active = true;
            ph->leak_suspected = false;
            ph->sample_count = 0;
            ph->growth_pct = 0.0;
            ph->last_notified_at = 0;
            ring_buffer_u64_init(&ph->rss_history);
            strncpy(ph->name, p->name, MAX_NAME_LEN - 1);
        }

        ring_buffer_u64_push(&ph->rss_history, p->rss_bytes);
        ph->sample_count++;

        if (ph->sample_count < s->config.leak_min_samples) continue;
        if (ph->leak_suspected) continue;

        int cnt = ring_buffer_u64_count(&ph->rss_history);
        int head = ph->rss_history.head;
        int tail = (head - cnt + WINDOW_SIZE) % WINDOW_SIZE;
        uint64_t oldest = ph->rss_history.samples[tail];
        uint64_t newest = ph->rss_history.samples[(head - 1 + WINDOW_SIZE) % WINDOW_SIZE];

        if (oldest == 0 || newest == 0) continue;

        double growth = ((double)newest - (double)oldest) / (double)oldest * 100.0;
        ph->growth_pct = growth;

        if (growth <= s->config.leak_growth_threshold_pct) continue;

        if (cnt >= 6) {
            int mid = (head - cnt / 2 + WINDOW_SIZE) % WINDOW_SIZE;
            uint64_t mid_val = ph->rss_history.samples[mid];
            uint64_t rec_val = newest;
            if (mid_val > 0 && rec_val > mid_val) {
                double recent_growth = ((double)rec_val - (double)mid_val) / (double)mid_val * 100.0;
                if (recent_growth < 5.0) continue;
            } else if (mid_val > 0 && rec_val <= mid_val) {
                continue;
            }
        }

        if ((now - ph->last_notified_at) < LEAK_NOTIFY_COOLDOWN_S) continue;
        if ((now - last_leak_notify_at) < LEAK_GLOBAL_RATE_S) continue;

        ph->leak_suspected = true;
        ph->last_notified_at = now;
        last_leak_notify_at = now;
        fprintf(stderr, "[leak] Possible memory leak in '%s' (PID %d): "
                "RSS grew %.1f%% over %d samples (%lu -> %lu KB)\n",
                p->name, p->pid, growth, cnt,
                (unsigned long)(oldest / 1024),
                (unsigned long)(newest / 1024));

        log_write("LEAK_SUSPECTED PID=%d RSS grew %.1f%% over %d samples",
                  p->pid, growth, cnt);
    }
}

static void push_event_to_gui(rescue_state_t *s, const char *action_str,
                               const char *name, pid_t pid, const char *reason) {
    char json[1024];
    time_t now = time(NULL);
    struct tm *tm = gmtime(&now);
    char ts[32];
    strftime(ts, sizeof(ts), "%Y-%m-%dT%H:%M:%SZ", tm);

    snprintf(json, sizeof(json),
        "{\"type\":\"event\",\"ts\":\"%s\",\"action\":\"%s\","
        "\"pid\":%d,\"name\":\"%s\",\"reason\":\"%s\"}\n",
        ts, action_str, pid, name, reason);
    socket_server_push_event(s, json);
}

static void process_event_queue(rescue_state_t *s) {
    event_t ev;
    while (event_queue_pop(&s->event_queue, &ev)) {
        switch (ev.type) {
        case EVENT_METRIC_TICK:
            predictor_update(s, (float)s->metrics.ram_pct);
            handle_risk_event(s);
            handle_leak_detection(s);
            socket_server_push_state(s);
            break;
        case EVENT_LEAK_SUSPECTED:
            log_write("LEAK_SUSPECTED PID=%d %s", ev.target_pid, ev.payload);
            {
                process_info_t *p = NULL;
                for (int i = 0; i < s->process_count; i++) {
                    if (s->processes[i].pid == ev.target_pid) {
                        p = &s->processes[i];
                        break;
                    }
                }
                push_event_to_gui(s, "leak_detected",
                    p ? p->name : "unknown", ev.target_pid, ev.payload);
            }
            break;
        case EVENT_ACTION_TAKEN:
            log_write("ACTION %s PID=%d %s", action_level_name(ACTION_NOTIFY),
                      ev.target_pid, ev.payload);
            push_event_to_gui(s, "notify", "unknown", ev.target_pid, ev.payload);
            break;
        case EVENT_RISK_HIGH:
            log_write("RISK_HIGH PID=%d %s", ev.target_pid, ev.payload);
            break;
        case EVENT_RISK_CRITICAL:
            log_write("RISK_CRITICAL PID=%d %s", ev.target_pid, ev.payload);
            break;
        default:
            break;
        }
    }
}

int main(int argc, char *argv[]) {
    const char *config_path = NULL;
    bool daemon_mode = false;

    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "-c") == 0 && i + 1 < argc) {
            config_path = argv[++i];
        } else if (strcmp(argv[i], "-l") == 0 && i + 1 < argc) {
            g_log_path = argv[++i];
        } else if (strcmp(argv[i], "-d") == 0 || strcmp(argv[i], "--daemon") == 0) {
            daemon_mode = true;
        } else if (strcmp(argv[i], "-v") == 0 || strcmp(argv[i], "--verbose") == 0) {
            state.config.log_level++;
        } else if (strcmp(argv[i], "-q") == 0 || strcmp(argv[i], "--quiet") == 0) {
            state.config.log_level--;
        } else if (strcmp(argv[i], "--version") == 0) {
            printf("rescue %s\n", RESCUE_VERSION);
            return 0;
        } else if (strcmp(argv[i], "--status") == 0) {
            return check_running();
        } else if (strcmp(argv[i], "--install-autostart") == 0) {
            return install_autostart();
        } else if (strcmp(argv[i], "--remove-autostart") == 0) {
            return remove_autostart();
        } else if (strcmp(argv[i], "--install-service") == 0) {
            return install_systemd_unit();
        } else if (strcmp(argv[i], "--remove-service") == 0) {
            return remove_systemd_unit();
        } else if (strcmp(argv[i], "-h") == 0 || strcmp(argv[i], "--help") == 0) {
            printf("Usage: rescue [-c config.toml] [-l logpath] [-d] [-v] [-q] [--version] [-h]\n");
            printf("  -c <path>                Config file (default: rescue.toml)\n");
            printf("  -l <path>                Log file (default: ~/.local/share/rescue/rescue.log)\n");
            printf("  -d, --daemon             Daemonize (fork to background)\n");
            printf("  -v, --verbose            Increase verbosity\n");
            printf("  -q, --quiet              Decrease verbosity\n");
            printf("  --status                 Print whether the daemon is running\n");
            printf("  --install-autostart      Install XDG autostart entry (login autostart)\n");
            printf("  --remove-autostart       Remove the XDG autostart entry\n");
            printf("  --install-service        Install a systemd user unit (rescue.service)\n");
            printf("  --remove-service         Remove the systemd user unit\n");
            printf("  --version                Print version\n");
            printf("  -h, --help               This help\n");
            printf("\nOnly one daemon instance may run at a time (flock-serialized).\n");
            return 0;
        }
    }

    g_config_path = config_path;
    if (!g_log_path) g_log_path = default_log_path();

    if (acquire_singleton_lock() < 0) return 1;

    if (daemon_mode) daemonize();

    print_banner();

    memset(&state, 0, sizeof(state));
    state.running = true;

    signal(SIGINT, signal_handler);
    signal(SIGTERM, signal_handler);
    signal(SIGPIPE, SIG_IGN);
    signal(SIGHUP, signal_handler);

    if (!config_path) config_path = find_config();
    if (config_load(&state.config, config_path) < 0) {
        fprintf(stderr, "[main] Config load failed, using defaults\n");
    }

    log_init(g_log_path);
    log_write("RESCUE started (pid=%d)", getpid());

    if (daemon_mode) write_pid_file();

    event_queue_init(&state.event_queue);

    for (int i = 0; i < PID_SLOTS; i++) {
        state.process_histories[i].active = false;
        state.process_histories[i].pid = 0;
        ring_buffer_f_init(&state.process_histories[i].ram_history);
        ring_buffer_u64_init(&state.process_histories[i].rss_history);
    }

    predictor_init(&state);
    decision_init(&state);
    action_init(&state);

    if (monitor_init(&state) < 0) {
        fprintf(stderr, "[main] Monitor init failed\n");
        return 1;
    }

    server_fd = socket_server_init(&state);
    if (server_fd < 0) {
        fprintf(stderr, "[main] Socket server init failed (GUI will not connect)\n");
    }

    fprintf(stderr, "[main] RESCUE is running.\n");

    struct epoll_event events[8];
    while (state.running) {
        if (reload_requested) {
            reload_config_and_logs();
        }

        int nfds = epoll_wait(state.epoll_fd, events, 8, -1);
        if (nfds < 0) {
            if (errno == EINTR) continue;
            perror("epoll_wait");
            break;
        }

        for (int i = 0; i < nfds; i++) {
            int fd = events[i].data.fd;

            if (events[i].events & (EPOLLERR | EPOLLRDHUP)) {
                if (fd != state.timer_fd && fd != server_fd) {
                    socket_server_read_client(&state, fd);
                }
                continue;
            }

            if (events[i].events & EPOLLOUT) {
                socket_server_flush_one(fd);
            }

            if (!(events[i].events & EPOLLIN)) continue;

            if (fd == state.timer_fd) {
                uint64_t expirations;
                ssize_t rd = read(state.timer_fd, &expirations, sizeof(expirations));
                (void)rd;

                monitor_read_system(&state);
                monitor_read_processes(&state);

                event_t ev = {
                    .type = EVENT_METRIC_TICK,
                    .source_module = 0,
                    .target_pid = 0,
                };
                event_queue_push(&state.event_queue, &ev);
            } else if (fd == server_fd) {
                socket_server_accept_fd(server_fd);
            } else {
                socket_server_read_client(&state, fd);
            }
        }

        process_event_queue(&state);

        if (shutdown_requested) break;
    }

    fprintf(stderr, "\n[main] Shutting down RESCUE...\n");
    log_write("RESCUE shutting down");

    socket_server_cleanup(&state);
    close(state.timer_fd);
    close(state.epoll_fd);
    log_close();
    remove_pid_file();
    release_singleton_lock();

    fprintf(stderr, "[main] Goodbye.\n");
    return 0;
}
