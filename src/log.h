#ifndef RESCUE_LOG_H
#define RESCUE_LOG_H

#include "main.h"

void log_init(const char *path);
void log_write(const char *format, ...);
void log_reopen(void);
void log_close(void);

#endif