#ifndef RESCUE_ACTION_H
#define RESCUE_ACTION_H

#include "main.h"

void action_init(rescue_state_t *state);
int  action_execute(rescue_state_t *state, action_level_t level, int process_index);
int  action_notify(const char *title, const char *body);
int  action_suspend(pid_t pid);
int  action_close(pid_t pid);
int  action_confirm_and_close(pid_t pid, const char *name);

#endif
