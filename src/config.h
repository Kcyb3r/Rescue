#ifndef RESCUE_CONFIG_H
#define RESCUE_CONFIG_H

#include "main.h"

void config_set_defaults(rescue_config_t *cfg);
int config_load(rescue_config_t *cfg, const char *path);

#endif
