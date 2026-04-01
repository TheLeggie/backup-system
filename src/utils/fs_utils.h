#ifndef FS_UTILS_H
#define FS_UTILS_H

#include <limits.h>
#include <stdbool.h>
#include <sys/types.h>
#include <unistd.h>

char *get_absolute_path(const char *path);
bool is_subpath(const char *source, const char *target);
int mkdir_p(const char *path);
bool is_dir_empty(const char *path);
ssize_t bulk_read(int fd, char *buf, size_t count);
ssize_t bulk_write(int fd, char *buf, size_t count);
int copy_file(const char *src, const char *dst);
int rm_rf(const char *path);

#endif
