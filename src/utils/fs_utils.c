#define _GNU_SOURCE
#include "fs_utils.h"
#include "common.h"
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

char *get_absolute_path(const char *path) {
  char *resolved = realpath(path, NULL);
  if (!resolved) {
    return NULL;
  }
  return resolved;
}

bool is_subpath(const char *source, const char *target) {
  char *abs_source = get_absolute_path(source);
  char *abs_target = get_absolute_path(target);

  if (!abs_source || !abs_target) {
    if (abs_source)
      free(abs_source);
    if (abs_target)
      free(abs_target);
    return false;
  }

  size_t len_src = strlen(abs_source);

  bool result = false;
  if (strncmp(abs_source, abs_target, len_src) == 0) {
    if (abs_target[len_src] == '/' || abs_target[len_src] == '\0') {
      result = true;
    }
  }

  free(abs_source);
  free(abs_target);
  return result;
}

int mkdir_p(const char *path) {
  char temp[PATH_MAX];
  char *p = NULL;

  snprintf(temp, sizeof(temp), "%s", path);

  for (p = temp + 1; *p; p++) {
    if (*p == '/') {
      *p = 0;
      if (mkdir(temp, S_IRWXU) != 0 && errno != EEXIST) {
        return -1;
      }
      *p = '/';
    }
  }
  if (mkdir(temp, S_IRWXU) != 0 && errno != EEXIST) {
    return -1;
  }
  return 0;
}

bool is_dir_empty(const char *path) {
  DIR *d = opendir(path);
  if (!d)
    return false;

  struct dirent *ent;
  bool empty = true;
  while ((ent = readdir(d))) {
    if (strcmp(ent->d_name, ".") != 0 && strcmp(ent->d_name, "..") != 0) {
      empty = false;
      break;
    }
  }
  closedir(d);
  return empty;
}

ssize_t bulk_read(int fd, char *buf, size_t count) {
  ssize_t c;
  ssize_t len = 0;
  do {
    c = TEMP_FAILURE_RETRY(read(fd, buf, count));
    if (c < 0)
      return c;
    if (c == 0)
      return len;
    buf += c;
    len += c;
    count -= c;
  } while (count > 0);
  return len;
}

ssize_t bulk_write(int fd, char *buf, size_t count) {
  ssize_t c;
  ssize_t len = 0;
  do {
    c = TEMP_FAILURE_RETRY(write(fd, buf, count));
    if (c < 0)
      return c;
    buf += c;
    len += c;
    count -= c;
  } while (count > 0);
  return len;
}

int copy_file(const char *src, const char *dst) {
  int input_fd = open(src, O_RDONLY);
  if (input_fd == -1)
    return -1;

  int output_fd = open(dst, O_WRONLY | O_CREAT | O_TRUNC, 0666);
  if (output_fd == -1) {
    close(input_fd);
    return -1;
  }

  char buf[131072];
  ssize_t bytes_read;
  while (1) {
    bytes_read = bulk_read(input_fd, buf, sizeof(buf));

    if (bytes_read < 0) {
      close(input_fd);
      close(output_fd);
      return -1;
    }

    if (bytes_read == 0) {
      break;
    }

    if (bulk_write(output_fd, buf, bytes_read) != bytes_read) {
      close(input_fd);
      close(output_fd);
      return -1;
    }
  }

  struct stat st;
  fstat(input_fd, &st);
  fchmod(output_fd, st.st_mode);

  close(input_fd);
  close(output_fd);
  return 0;
}

int rm_rf(const char *path) {
  struct stat st;
  if (lstat(path, &st) != 0)
    return -1;
  if (S_ISDIR(st.st_mode)) {
    DIR *d = opendir(path);
    if (d) {
      struct dirent *ent;
      while ((ent = readdir(d))) {
        if (strcmp(ent->d_name, ".") == 0 || strcmp(ent->d_name, "..") == 0)
          continue;
        char p[PATH_MAX];
        snprintf(p, sizeof(p), "%s/%s", path, ent->d_name);
        rm_rf(p);
      }
      closedir(d);
    }
    rmdir(path);
  } else {
    unlink(path);
  }
  return 0;
}
