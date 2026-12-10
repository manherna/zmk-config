#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <errno.h>
struct device { const char *name; const void *config; void *data; };
static inline bool device_is_ready(const struct device *d) { return d != NULL; }
