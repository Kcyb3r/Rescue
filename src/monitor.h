#ifndef RESCUE_MONITOR_H
#define RESCUE_MONITOR_H

#include "main.h"

int  monitor_init(rescue_state_t *state);
int  monitor_read_system(rescue_state_t *state);
int  monitor_read_processes(rescue_state_t *state);
int  monitor_run_loop(rescue_state_t *state);

#endif
