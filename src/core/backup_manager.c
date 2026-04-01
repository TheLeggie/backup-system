#define _GNU_SOURCE
#include "backup_manager.h"
#include "../utils/common.h"
#include "../utils/fs_utils.h"
#include "worker.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

struct BackupJob active_backups[MAX_BACKUPS];
int backup_count = 0;
volatile sig_atomic_t is_running = 1;

void init_backups() {
  backup_count = 0;
  memset(active_backups, 0, sizeof(active_backups));
}

int add_backup(const char *source, const char *target) {
  if (backup_count >= MAX_BACKUPS) {
    fprintf(stderr, "Maximum backups reached.\n");
    return -1;
  }

  struct stat st;
  char *abs_source = get_absolute_path(source);
  if (!abs_source) {
    fprintf(stderr, "Error: Source path can not be processed: %s\n", source);
    return -1;
  }

  if (stat(abs_source, &st) != 0 || !S_ISDIR(st.st_mode)) {
    fprintf(stderr, "Error: Source '%s' is invalid or not a directory.\n",
            abs_source);
    free(abs_source);
    return -1;
  }

  char abs_target_buf[PATH_MAX];
  if (realpath(target, abs_target_buf) == NULL) {
    if (target[0] != '/') {
      char cwd[PATH_MAX];
      if (getcwd(cwd, sizeof(cwd))) {
        size_t cwd_len = strlen(cwd);
        size_t target_len = strlen(target);

        if (cwd_len + 1 + target_len + 1 > sizeof(abs_target_buf)) {
          fprintf(stderr, "Error: Path too long\n");
          free(abs_source);
          return -1;
        }

        memcpy(abs_target_buf, cwd, cwd_len);
        abs_target_buf[cwd_len] = '/';
        strcpy(abs_target_buf + cwd_len + 1, target);
      } else {
        ERR("getcwd");
      }
    } else {
      strncpy(abs_target_buf, target, sizeof(abs_target_buf));
    }
  }

  if (is_subpath(abs_source, abs_target_buf)) {
    fprintf(stderr, "Error: Target '%s' is inside source '%s'.\n",
            abs_target_buf, abs_source);
    free(abs_source);
    return -1;
  }

  for (int i = 0; i < backup_count; i++) {
    if (strcmp(active_backups[i].source_path, abs_source) == 0 &&
        strcmp(active_backups[i].target_path, abs_target_buf) == 0) {
      fprintf(stderr, "Error: Backup for %s -> %s already active.\n",
              abs_source, abs_target_buf);
      free(abs_source);
      return -1;
    }
  }

  if (stat(abs_target_buf, &st) == 0) {
    if (!S_ISDIR(st.st_mode)) {
      fprintf(stderr, "Error: Target '%s' exists and is not a directory.\n",
              abs_target_buf);
      free(abs_source);
      return -1;
    }
    if (!is_dir_empty(abs_target_buf)) {
      fprintf(stderr, "Error: Target directory '%s' is not empty.\n",
              abs_target_buf);
      free(abs_source);
      return -1;
    }
  } else {
    if (mkdir_p(abs_target_buf) != 0) {
      ERR("mkdir_p");
    }
  }

  pid_t pid = fork();
  if (pid < 0) {
    ERR("fork");
  }

  if (pid == 0) {
    if (initial_copy(abs_source, abs_target_buf) != 0) {
      fprintf(stderr, "Initial copy failed for %s -> %s\n", abs_source,
              abs_target_buf);
      exit(EXIT_FAILURE);
    }
    monitor_loop(abs_source, abs_target_buf);
    exit(0);
  }

  active_backups[backup_count].pid = pid;
  active_backups[backup_count].source_path = abs_source;
  active_backups[backup_count].target_path = strdup(abs_target_buf);
  backup_count++;

  printf("Backup started: %s -> %s (PID: %d)\n", abs_source, abs_target_buf,
         pid);
  return 0;
}

int end_backup(const char *source, const char *target) {
  char *abs_src = get_absolute_path(source);
  char *abs_tgt = get_absolute_path(target);

  for (int i = 0; i < backup_count; i++) {
    bool match_src = false;
    bool match_tgt = false;

    if (abs_src && strcmp(active_backups[i].source_path, abs_src) == 0)
      match_src = true;
    if (!abs_src && strcmp(active_backups[i].source_path, source) == 0)
      match_src = true;

    if (abs_tgt && strcmp(active_backups[i].target_path, abs_tgt) == 0)
      match_tgt = true;
    if (!abs_tgt && strcmp(active_backups[i].target_path, target) == 0)
      match_tgt = true;

    if (match_src && match_tgt) {
      kill(active_backups[i].pid, SIGTERM);
      waitpid(active_backups[i].pid, NULL, 0);
      printf("Backup %s -> %s stopped.\n", active_backups[i].source_path,
             active_backups[i].target_path);

      free(active_backups[i].source_path);
      free(active_backups[i].target_path);

      for (int k = i; k < backup_count - 1; k++) {
        active_backups[k] = active_backups[k + 1];
      }
      backup_count--;
      if (abs_src)
        free(abs_src);
      if (abs_tgt)
        free(abs_tgt);
      return 0;
    }
  }

  fprintf(stderr, "Backup not found for %s -> %s\n", source, target);

  if (abs_src)
    free(abs_src);
  if (abs_tgt)
    free(abs_tgt);
  return -1;
}

void list_backups(void) {
  for (int i = 0; i < backup_count; i++) {
    printf("[%d] %s -> %s (PID: %d)\n", i, active_backups[i].source_path,
           active_backups[i].target_path, active_backups[i].pid);
  }
}

int restore_backup(const char *source, const char *target) {
  printf("Restoring %s from %s\n", source, target);
  char *abs_src = get_absolute_path(source);
  char *abs_tgt = get_absolute_path(target);

  if (!abs_src || !abs_tgt) {
    fprintf(stderr, "Invalid paths for restore.\n");
    if (abs_src)
      free(abs_src);
    if (abs_tgt)
      free(abs_tgt);
    return -1;
  }

  int ret = sync_dir(abs_tgt, abs_src);

  free(abs_src);
  free(abs_tgt);
  return ret;
}

void cleanup_backups(void) {
  for (int i = 0; i < backup_count; i++) {
    kill(active_backups[i].pid, SIGTERM);
    waitpid(active_backups[i].pid, NULL, 0);
    free(active_backups[i].source_path);
    free(active_backups[i].target_path);
  }
  backup_count = 0;
}
