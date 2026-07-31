#ifndef RESCUE_PROCESS_H
#define RESCUE_PROCESS_H

#include "main.h"

int  process_enumerate(rescue_state_t *state);
int  process_find_slot(rescue_state_t *state, pid_t pid);
void process_update_priorities(rescue_state_t *state);
int  process_get_foreground_pid(void);

#endif
