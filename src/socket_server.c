#include "socket_server.h"
#include "log.h"
#include "predictor.h"
#include "util.h"
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>
#include <time.h>

static client_conn_t clients[MAX_CLIENTS];
static int s_epoll_fd = -1;

static void client_set_epollout(int idx, bool want_out) {
    if (idx < 0 || idx >= MAX_CLIENTS || clients[idx].fd < 0) return;
    struct epoll_event ev = {
        .events = EPOLLIN | EPOLLRDHUP | (want_out ? EPOLLOUT : 0),
        .data.fd = clients[idx].fd,
    };
    epoll_ctl(s_epoll_fd, EPOLL_CTL_MOD, clients[idx].fd, &ev);
}

static int client_write(int idx, const char *data, int len) {
    client_conn_t *c = &clients[idx];
    if (c->write_pending) {
        int room = (int)sizeof(c->send_buf) - c->send_len;
        if (len > room) len = room;
        memcpy(c->send_buf + c->send_len, data, len);
        c->send_len += len;
        return len;
    }
    ssize_t written = write(c->fd, data, len);
    if (written < 0) {
        if (errno == EAGAIN || errno == EWOULDBLOCK) {
            int room = (int)sizeof(c->send_buf) - c->send_len;
            if (len > room) len = room;
            memcpy(c->send_buf + c->send_len, data, len);
            c->send_len += len;
            c->write_pending = true;
            client_set_epollout(idx, true);
            return len;
        }
        return -1;
    }
    if (written < len) {
        int remaining = len - (int)written;
        int room = (int)sizeof(c->send_buf) - c->send_len;
        if (remaining > room) remaining = room;
        memcpy(c->send_buf + c->send_len, data + written, remaining);
        c->send_len += remaining;
        c->write_pending = true;
        client_set_epollout(idx, true);
    }
    return (int)written;
}

static void remove_client(int idx) {
    if (clients[idx].fd >= 0) {
        epoll_ctl(s_epoll_fd, EPOLL_CTL_DEL, clients[idx].fd, NULL);
        close(clients[idx].fd);
        fprintf(stderr, "[socket] Client disconnected (fd=%d)\n", clients[idx].fd);
    }
    clients[idx].fd = -1;
    clients[idx].active = false;
    clients[idx].read_pos = 0;
    clients[idx].send_len = 0;
    clients[idx].write_pending = false;
}

static int add_client(int fd) {
    for (int i = 0; i < MAX_CLIENTS; i++) {
        if (!clients[i].active) {
            clients[i].fd = fd;
            clients[i].active = true;
            clients[i].read_pos = 0;
            clients[i].send_len = 0;
            clients[i].write_pending = false;
            clients[i].cmd_count = 0;

            struct epoll_event ev = {
                .events = EPOLLIN | EPOLLRDHUP,
                .data.fd = fd,
            };
            epoll_ctl(s_epoll_fd, EPOLL_CTL_ADD, fd, &ev);

            fprintf(stderr, "[socket] Client connected (fd=%d slot=%d)\n", fd, i);
            return i;
        }
    }
    fprintf(stderr, "[socket] Max clients reached, rejecting fd=%d\n", fd);
    close(fd);
    return -1;
}

int socket_server_init(rescue_state_t *state) {
    s_epoll_fd = state->epoll_fd;

    for (int i = 0; i < MAX_CLIENTS; i++) {
        clients[i].fd = -1;
        clients[i].active = false;
    }

    unlink(SOCKET_PATH);

    int server_fd = socket(AF_UNIX, SOCK_STREAM | SOCK_NONBLOCK | SOCK_CLOEXEC, 0);
    if (server_fd < 0) {
        perror("[socket] socket()");
        return -1;
    }

    struct sockaddr_un addr;
    memset(&addr, 0, sizeof(addr));
    addr.sun_family = AF_UNIX;
    strncpy(addr.sun_path, SOCKET_PATH, sizeof(addr.sun_path) - 1);

    if (bind(server_fd, (struct sockaddr *)&addr, sizeof(addr)) < 0) {
        perror("[socket] bind()");
        close(server_fd);
        return -1;
    }

    if (chmod(SOCKET_PATH, 0700) < 0) {
        perror("[socket] chmod()");
        close(server_fd);
        return -1;
    }

    if (listen(server_fd, 4) < 0) {
        perror("[socket] listen()");
        close(server_fd);
        return -1;
    }

    struct epoll_event ev = {
        .events = EPOLLIN,
        .data.fd = server_fd,
    };
    epoll_ctl(state->epoll_fd, EPOLL_CTL_ADD, server_fd, &ev);

    fprintf(stderr, "[socket] Listening on %s (fd=%d)\n", SOCKET_PATH, server_fd);
    return server_fd;
}

void socket_server_accept(rescue_state_t *state) {
    (void)state;
    while (1) {
        int client_fd = accept4(-1, NULL, NULL, SOCK_NONBLOCK | SOCK_CLOEXEC);
        if (client_fd < 0) break;
        add_client(client_fd);
    }
}

void socket_server_accept_fd(int server_fd) {
    while (1) {
        int client_fd = accept4(server_fd, NULL, NULL, SOCK_NONBLOCK | SOCK_CLOEXEC);
        if (client_fd < 0) break;
        add_client(client_fd);
    }
}

static const char *valid_actions[] = {
    "register", "whitelist", "suspend_now", "close_now",
    "set_threshold", "set_confirm_mode",
    NULL
};

static bool is_valid_action(const char *act) {
    for (int i = 0; valid_actions[i]; i++) {
        if (strcmp(act, valid_actions[i]) == 0) return true;
    }
    return false;
}

static bool client_rate_limited(client_conn_t *c) {
    time_t now = time(NULL);
    int write_idx = 0;
    for (int i = 0; i < c->cmd_count; i++) {
        if (now - c->cmd_timestamps[i] < CMD_WINDOW_S)
            c->cmd_timestamps[write_idx++] = c->cmd_timestamps[i];
    }
    c->cmd_count = write_idx;
    if (c->cmd_count >= MAX_CMDS_PER_WINDOW) return true;
    c->cmd_timestamps[c->cmd_count++] = now;
    return false;
}

static void dispatch_command(const char *cmd_json, rescue_state_t *state, int client_idx) {
    const char *action = strstr(cmd_json, "\"action\"");
    if (!action) return;
    action = strchr(action + 8, '"');
    if (!action) return;
    action++;
    const char *end = strchr(action, '"');
    if (!end) return;

    char act[64] = {0};
    int len = (int)(end - action);
    if (len >= (int)sizeof(act)) len = (int)sizeof(act) - 1;
    memcpy(act, action, len);

    if (!is_valid_action(act)) {
        fprintf(stderr, "[socket] Unknown command: action=%s\n", act);
        return;
    }

    if (client_idx >= 0 && client_idx < MAX_CLIENTS) {
        if (client_rate_limited(&clients[client_idx])) {
            fprintf(stderr, "[socket] Rate-limited client %d (action=%s)\n", client_idx, act);
            return;
        }
    }

    fprintf(stderr, "[socket] Command received: action=%s\n", act);

    if (strcmp(act, "whitelist") == 0 || strcmp(act, "suspend_now") == 0 ||
        strcmp(act, "close_now") == 0 || strcmp(act, "set_threshold") == 0 ||
        strcmp(act, "set_confirm_mode") == 0) {
        log_write("GUI_COMMAND action=%s", act);
    }

    if (strcmp(act, "register") == 0) {
        const char *pid_str = strstr(cmd_json, "\"pid\"");
        if (pid_str) {
            pid_str = strchr(pid_str + 4, ':');
            if (pid_str) {
                pid_t pid = (pid_t)atol(pid_str + 1);
                if (pid > 0 && state->registered_pid_count < 32) {
                    for (int r = 0; r < state->registered_pid_count; r++) {
                        if (state->registered_pids[r] == pid) return;
                    }
                    state->registered_pids[state->registered_pid_count++] = pid;
                    fprintf(stderr, "[socket] Registered PID %d for exclusion\n", pid);
                }
            }
        }
    }
}

void socket_server_read_client(rescue_state_t *state, int fd) {
    (void)state;
    for (int i = 0; i < MAX_CLIENTS; i++) {
        if (!clients[i].active || clients[i].fd != fd) continue;

        char buf[SOCK_BUF_SIZE];
        ssize_t n = read(clients[i].fd, buf, sizeof(buf) - 1);
        if (n <= 0) {
            remove_client(i);
            return;
        }
        buf[n] = '\0';

        int avail = (int)sizeof(clients[i].read_buf) - clients[i].read_pos - 1;
        if (n < avail) {
            memcpy(clients[i].read_buf + clients[i].read_pos, buf, n);
            clients[i].read_pos += n;
            clients[i].read_buf[clients[i].read_pos] = '\0';
        } else {
            fprintf(stderr, "[socket] Client %d buffer full, resetting\n", i);
            clients[i].read_pos = 0;
            clients[i].read_buf[0] = '\0';
        }

        char *line;
        char *saveptr = NULL;
        char *whole = clients[i].read_buf;
        while ((line = strtok_r(whole, "\n", &saveptr)) != NULL) {
            whole = NULL;
            dispatch_command(line, state, i);
        }

        char *last_nl = strrchr(clients[i].read_buf, '\n');
        if (last_nl) {
            last_nl++;
            int remaining = (int)(clients[i].read_buf + clients[i].read_pos - last_nl);
            memmove(clients[i].read_buf, last_nl, remaining);
            clients[i].read_pos = remaining;
            clients[i].read_buf[remaining] = '\0';
        }
        return;
    }
}

void socket_server_push_state(rescue_state_t *state) {
    char buf[16384];
    int off = 0;

    const char *risk = "low";
    if (state->metrics.ram_pct > state->config.ram_critical_pct)
        risk = "critical";
    else if (state->metrics.ram_pct > state->config.ram_warn_pct)
        risk = "warning";
    else if (state->metrics.ram_pct > 70.0)
        risk = "elevated";

    int eta = -1;
    if (strcmp(risk, "low") != 0) {
        float predicted = predictor_get_prediction(state,
            state->config.prediction_horizon_s / state->config.poll_interval_s);
        if (predicted > state->metrics.ram_pct) {
            double rate = (predicted - state->metrics.ram_pct) /
                          (double)(state->config.prediction_horizon_s);
            if (rate > 0.01) {
                eta = (int)((100.0 - state->metrics.ram_pct) / rate);
                if (eta > 300) eta = 300;
            }
        }
    }

    off += snprintf(buf + off, sizeof(buf) - off,
        "{\"type\":\"state\","
        "\"ram_pct\":%.1f,\"swap_pct\":%.1f,\"cpu_pct\":%.1f,"
        "\"ram_used_gb\":%.1f,\"ram_total_gb\":%.1f,"
        "\"swap_used_gb\":%.1f,\"swap_total_gb\":%.1f,"
        "\"risk\":\"%s\",\"eta_seconds\":",
        state->metrics.ram_pct,
        state->metrics.swap_pct,
        (state->metrics.cpu_user + state->metrics.cpu_system + state->metrics.cpu_idle) > 0
            ? (double)(state->metrics.cpu_user + state->metrics.cpu_system) /
              (double)(state->metrics.cpu_user + state->metrics.cpu_system + state->metrics.cpu_idle + state->metrics.cpu_iowait) * 100.0
            : 0.0,
        state->metrics.ram_used_mb / 1024.0,
        state->metrics.ram_total_mb / 1024.0,
        state->metrics.swap_used_mb / 1024.0,
        state->metrics.swap_total_mb / 1024.0,
        risk);

    if (eta >= 0)
        off += snprintf(buf + off, sizeof(buf) - off, "%d", eta);
    else
        off += snprintf(buf + off, sizeof(buf) - off, "null");

    off += snprintf(buf + off, sizeof(buf) - off, ",\"processes\":[");

    int limit = state->process_count;
    if (limit > 50) limit = 50;

    for (int i = 0; i < limit; i++) {
        process_info_t *p = &state->processes[i];
        if (!p->is_alive || p->rss_bytes == 0) continue;

        if (i > 0) buf[off++] = ',';
        off += snprintf(buf + off, sizeof(buf) - off,
            "{\"pid\":%d,\"name\":\"%s\","
            "\"ram_mb\":%.0f,\"priority\":\"%s\","
            "\"idle_seconds\":%.0f,\"score\":%.0f}",
            p->pid, p->name,
            p->rss_bytes / (1024.0 * 1024.0),
            priority_tier_name(p->priority_tier),
            p->idle_seconds,
            0.0);
    }

    off += snprintf(buf + off, sizeof(buf) - off, "]}\n");

    for (int i = 0; i < MAX_CLIENTS; i++) {
        if (!clients[i].active) continue;
        if (client_write(i, buf, off) < 0) {
            remove_client(i);
        }
    }
}

void socket_server_push_event(rescue_state_t *state, const char *json) {
    (void)state;
    int len = (int)strlen(json);
    for (int i = 0; i < MAX_CLIENTS; i++) {
        if (!clients[i].active) continue;
        if (client_write(i, json, len) < 0) {
            remove_client(i);
        }
    }
}

void socket_server_flush_all(rescue_state_t *state) {
    (void)state;
    for (int i = 0; i < MAX_CLIENTS; i++) {
        if (!clients[i].active || !clients[i].write_pending) continue;
        ssize_t written = write(clients[i].fd,
                                clients[i].send_buf,
                                clients[i].send_len);
        if (written < 0) {
            if (errno == EAGAIN || errno == EWOULDBLOCK) continue;
            remove_client(i);
            continue;
        }
        if (written < clients[i].send_len) {
            memmove(clients[i].send_buf,
                    clients[i].send_buf + written,
                    clients[i].send_len - (int)written);
            clients[i].send_len -= (int)written;
        } else {
            clients[i].send_len = 0;
            clients[i].write_pending = false;
            client_set_epollout(i, false);
        }
    }
}

void socket_server_flush_one(int fd) {
    for (int i = 0; i < MAX_CLIENTS; i++) {
        if (!clients[i].active || clients[i].fd != fd) continue;
        if (!clients[i].write_pending) return;
        ssize_t written = write(clients[i].fd,
                                clients[i].send_buf,
                                clients[i].send_len);
        if (written < 0) {
            if (errno == EAGAIN || errno == EWOULDBLOCK) return;
            remove_client(i);
            return;
        }
        if (written < clients[i].send_len) {
            memmove(clients[i].send_buf,
                    clients[i].send_buf + written,
                    clients[i].send_len - (int)written);
            clients[i].send_len -= (int)written;
        } else {
            clients[i].send_len = 0;
            clients[i].write_pending = false;
            client_set_epollout(i, false);
        }
        return;
    }
}

void socket_server_cleanup(rescue_state_t *state) {
    (void)state;
    for (int i = 0; i < MAX_CLIENTS; i++) {
        if (clients[i].active) remove_client(i);
    }
    unlink(SOCKET_PATH);
}
