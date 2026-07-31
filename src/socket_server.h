#ifndef RESCUE_SOCKET_SERVER_H
#define RESCUE_SOCKET_SERVER_H

#include "main.h"

#define MAX_CLIENTS 8
#define SOCKET_PATH "/tmp/rescue.sock"
#define SOCK_BUF_SIZE 8192
#define SEND_BUF_SIZE 131072
#define MAX_CMDS_PER_WINDOW 10
#define CMD_WINDOW_S 60

typedef struct {
    int fd;
    char read_buf[SOCK_BUF_SIZE];
    int read_pos;
    bool active;
    time_t cmd_timestamps[MAX_CMDS_PER_WINDOW];
    int cmd_count;
    char send_buf[SEND_BUF_SIZE];
    int send_len;
    bool write_pending;
} client_conn_t;

int  socket_server_init(rescue_state_t *state);
void socket_server_push_state(rescue_state_t *state);
void socket_server_push_event(rescue_state_t *state, const char *json);
void socket_server_accept(rescue_state_t *state);
void socket_server_accept_fd(int server_fd);
void socket_server_read_client(rescue_state_t *state, int fd);
void socket_server_flush_all(rescue_state_t *state);
void socket_server_flush_one(int fd);
void socket_server_cleanup(rescue_state_t *state);

#endif