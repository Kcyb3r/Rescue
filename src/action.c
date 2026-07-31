#include "action.h"
#include "util.h"
#include <stdarg.h>
#include <sys/stat.h>

static const char *protected_comms[] = {
    "init", "systemd", "sshd", "dbus-daemon", "dbus-broker",
    "pulseaudio", "pipewire", "pipewire-pulse",
    "NetworkManager", "systemd-logind", "systemd-journald",
    "systemd-udevd", "systemd-resolved", "systemd-timesyncd",
    "accounts-daemon", "polkitd", "upowerd", "colord",
    "gdm", "gdm3", "lightdm", "sddm", "gdm-wayland-session",
    "gnome-shell", "plasmashell",
    NULL
};

#define MAX_ACTIONS_PER_WINDOW 3
#define ACTION_WINDOW_S 60

static time_t action_timestamps[MAX_ACTIONS_PER_WINDOW];
static int action_timestamp_count = 0;
static FILE *audit_fp = NULL;

static bool action_is_protected_pid(pid_t pid) {
    if (pid <= 1 || pid == getpid()) return true;
    char path[MAX_PATH_LEN];
    snprintf(path, sizeof(path), "/proc/%d/comm", pid);
    FILE *fp = fopen(path, "r");
    if (!fp) return false;
    char comm[64];
    if (!fgets(comm, sizeof(comm), fp)) { fclose(fp); return false; }
    fclose(fp);
    comm[strcspn(comm, "\n")] = '\0';
    for (int i = 0; protected_comms[i]; i++) {
        if (strcmp(comm, protected_comms[i]) == 0) return true;
    }
    return false;
}

static bool action_rate_limited(void) {
    time_t now = time(NULL);
    int write_idx = 0;
    for (int i = 0; i < action_timestamp_count; i++) {
        if (now - action_timestamps[i] < ACTION_WINDOW_S)
            action_timestamps[write_idx++] = action_timestamps[i];
    }
    action_timestamp_count = write_idx;
    if (action_timestamp_count >= MAX_ACTIONS_PER_WINDOW) return true;
    action_timestamps[action_timestamp_count++] = now;
    return false;
}

static void action_audit_write(const char *fmt, ...) {
    if (!audit_fp) return;
    time_t now = time(NULL);
    struct tm *tm = localtime(&now);
    fprintf(audit_fp, "[%04d-%02d-%02d %02d:%02d:%02d] ",
            tm->tm_year + 1900, tm->tm_mon + 1, tm->tm_mday,
            tm->tm_hour, tm->tm_min, tm->tm_sec);
    va_list args;
    va_start(args, fmt);
    vfprintf(audit_fp, fmt, args);
    va_end(args);
    fprintf(audit_fp, "\n");
    fflush(audit_fp);
}

void action_init(rescue_state_t *state) {
    (void)state;
    const char *home = getenv("HOME");
    if (home) {
        char path[512];
        snprintf(path, sizeof(path), "%s/.local/share/rescue", home);
        mkdir(path, 0755);
        snprintf(path, sizeof(path), "%s/.local/share/rescue/actions.log", home);
        audit_fp = fopen(path, "a");
        if (audit_fp) fprintf(stderr, "[action] Audit log: %s\n", path);
    }
    fprintf(stderr, "[action] Initialized\n");
}

int action_notify(const char *title, const char *body) {
    pid_t pid = fork();
    if (pid == 0) {
        execlp("notify-send", "notify-send", "-u", "critical",
               "--icon=dialog-warning", title, body, NULL);
        _exit(1);
    }
    if (pid > 0) {
        int status;
        waitpid(pid, &status, 0);
    }
    return 0;
}

int action_suspend(pid_t pid) {
    if (kill(pid, SIGSTOP) == 0) {
        action_audit_write("SUSPEND OK pid=%d", pid);
        fprintf(stderr, "[action] Suspended PID %d\n", pid);
        return 0;
    }
    action_audit_write("SUSPEND FAIL pid=%d errno=%d", pid, errno);
    perror("[action] SIGSTOP failed");
    return -1;
}

int action_close(pid_t pid) {
    action_audit_write("CLOSE SIGTERM pid=%d", pid);
    fprintf(stderr, "[action] Terminating PID %d (SIGTERM)\n", pid);
    kill(pid, SIGTERM);

    for (int i = 0; i < 30; i++) {
        usleep(100000);
        if (kill(pid, 0) != 0) {
            action_audit_write("CLOSE OK pid=%d (self-terminated)", pid);
            fprintf(stderr, "[action] PID %d terminated\n", pid);
            return 0;
        }
    }

    action_audit_write("CLOSE SIGKILL pid=%d", pid);
    fprintf(stderr, "[action] PID %d did not exit, sending SIGKILL\n", pid);
    kill(pid, SIGKILL);
    usleep(100000);
    action_audit_write("CLOSE OK pid=%d (forced)", pid);
    return 0;
}

int action_confirm_and_close(pid_t pid, const char *name) {
    char msg[MAX_NOTIFY_MSG];
    snprintf(msg, sizeof(msg),
             "RESCUE needs to close '%s' (PID %d) to prevent system freeze.\n"
             "This process is normally protected but system memory is critical.",
             name, pid);
    action_notify("RESCUE — Confirmation Required", msg);

    fprintf(stderr, "[action] Waiting 15s for user confirmation on PID %d (%s)\n", pid, name);
    for (int i = 0; i < 150; i++) {
        usleep(100000);
    }

    fprintf(stderr, "[action] Auto-closing PID %d after confirmation timeout\n", pid);
    return action_close(pid);
}

int action_execute(rescue_state_t *state, action_level_t level, int process_index) {
    if (process_index < 0 || process_index >= state->process_count) return -1;

    process_info_t *p = &state->processes[process_index];

    if (level == ACTION_SUSPEND || level == ACTION_CLOSE || level == ACTION_CONFIRM_KILL) {
        if (p->priority_tier == PRIORITY_NEVER_CLOSE) {
            fprintf(stderr, "[action] BLOCKED: %s (PID %d) is never_close\n", p->name, p->pid);
            action_audit_write("BLOCKED never_close action=%s pid=%d name=%s",
                               action_level_name(level), p->pid, p->name);
            return -1;
        }
        if (action_is_protected_pid(p->pid)) {
            fprintf(stderr, "[action] BLOCKED: %s (PID %d) is a protected system process\n", p->name, p->pid);
            action_audit_write("BLOCKED protected action=%s pid=%d name=%s",
                               action_level_name(level), p->pid, p->name);
            p->priority_tier = PRIORITY_NEVER_CLOSE;
            return -1;
        }
    }

    char msg[MAX_NOTIFY_MSG];

    switch (level) {
    case ACTION_NOTIFY:
        if (action_rate_limited()) {
            fprintf(stderr, "[action] Rate-limited NOTIFY, skipping\n");
            return -1;
        }
        snprintf(msg, sizeof(msg),
                 "RAM at %.1f%%. Process '%s' (PID %d) is a candidate for closure.",
                 state->metrics.ram_pct, p->name, p->pid);
        action_notify("RESCUE — Memory Warning", msg);
        break;

    case ACTION_SUSPEND:
        if (action_rate_limited()) {
            fprintf(stderr, "[action] Rate-limited SUSPEND, skipping\n");
            return -1;
        }
        snprintf(msg, sizeof(msg),
                 "RAM at %.1f%%. Susending '%s' (PID %d) to free memory.",
                 state->metrics.ram_pct, p->name, p->pid);
        action_notify("RESCUE — Suspending Process", msg);
        action_suspend(p->pid);
        break;

    case ACTION_CLOSE:
        if (action_rate_limited()) {
            fprintf(stderr, "[action] Rate-limited CLOSE, skipping\n");
            return -1;
        }
        snprintf(msg, sizeof(msg),
                 "RAM at %.1f%%. Closing '%s' (PID %d) to prevent freeze.",
                 state->metrics.ram_pct, p->name, p->pid);
        action_notify("RESCUE — Closing Process", msg);
        action_close(p->pid);
        p->is_alive = false;
        break;

    case ACTION_CONFIRM_KILL:
        if (action_rate_limited()) {
            fprintf(stderr, "[action] Rate-limited CONFIRM_KILL, skipping\n");
            return -1;
        }
        action_confirm_and_close(p->pid, p->name);
        p->is_alive = false;
        break;

    case ACTION_NONE:
        return 0;
    }

    event_t ev = {
        .type = EVENT_ACTION_TAKEN,
        .source_module = 3,
        .target_pid = p->pid,
    };
    snprintf(ev.payload, sizeof(ev.payload), "%s PID %d (ram=%.1f%%)",
             action_level_name(level), p->pid, state->metrics.ram_pct);
    event_queue_push(&state->event_queue, &ev);

    fprintf(stderr, "[action] %s -> %s (PID %d, RSS=%.0fMB)\n",
            action_level_name(level), p->name, p->pid,
            p->rss_bytes / (1024.0 * 1024.0));
    action_audit_write("EXECUTED action=%s pid=%d name=%s ram=%.1f%% rss=%.0fMB",
                       action_level_name(level), p->pid, p->name,
                       state->metrics.ram_pct, p->rss_bytes / (1024.0 * 1024.0));
    return 0;
}
