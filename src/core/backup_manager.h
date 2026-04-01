#ifndef BACKUP_MANAGER_H
#define BACKUP_MANAGER_H

#include <signal.h>
#include <stdbool.h>
#include <sys/types.h>

#define MAX_BACKUPS 100

struct BackupJob {
  pid_t pid;
  char *source_path;
  char *target_path;
};

extern struct BackupJob active_backups[MAX_BACKUPS];
extern int backup_count;
extern volatile sig_atomic_t is_running;

void init_backups();
int add_backup(const char *source, const char *target);
int end_backup(const char *source, const char *target);
void list_backups(void);
int restore_backup(const char *source, const char *target);
void cleanup_backups(void);

#endif
