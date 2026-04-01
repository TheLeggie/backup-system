#ifndef WORKER_H
#define WORKER_H

#include <stdint.h>

int initial_copy(const char *src, const char *dst);
void monitor_loop(const char *source, const char *target);
int sync_dir(const char *src, const char *dst);

#endif
