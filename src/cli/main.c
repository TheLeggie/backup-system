#define _GNU_SOURCE
#include <ctype.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "../core/backup_manager.h"
#include "../utils/common.h"
#include "parser.h"

void sethandler(void (*f)(int), int sigNo) {
  struct sigaction act;
  memset(&act, 0, sizeof(struct sigaction));
  act.sa_handler = f;
  if (-1 == sigaction(sigNo, &act, NULL))
    ERR("sigaction");
}

void handle_add(int argc, char **args) {
  if (argc < 3) {
    fprintf(stderr, "Usage: add <source> <target1> [target2 ...]\n");
    return;
  }
  for (int i = 2; i < argc; i++) {
    add_backup(args[1], args[i]);
  }
}

void handle_end(int argc, char **args) {
  if (argc < 3) {
    fprintf(stderr, "Usage: end <source> <target1> [target2 ...]\n");
    return;
  }
  for (int i = 2; i < argc; i++) {
    end_backup(args[1], args[i]);
  }
}

void handle_list() { list_backups(); }

void handle_restore(int argc, char **args) {
  if (argc != 3) {
    fprintf(stderr, "Usage: restore <source> <target>\n");
    return;
  }
  restore_backup(args[1], args[2]);
}

void sig_handler(int sig) { is_running = 0; }

int main() {
  sigset_t mask;
  sigfillset(&mask);
  sigdelset(&mask, SIGINT);
  sigdelset(&mask, SIGTERM);

  if (sigprocmask(SIG_SETMASK, &mask, NULL) == -1) {
    ERR("sigprocmask");
    exit(EXIT_FAILURE);
  }

  sethandler(sig_handler, SIGINT);
  sethandler(sig_handler, SIGTERM);

  printf("Backup System. Available commands: add, list, end, restore, exit\n");

  char *line = NULL;
  size_t len = 0;

  while (is_running) {

    ssize_t nread = getline(&line, &len, stdin);
    if (nread == -1) {
      break;
    }

    if (nread > 0 && line[nread - 1] == '\n') {
      line[nread - 1] = '\0';
    }

    if (strlen(line) == 0)
      continue;

    char *args[MAX_ARGS];
    int argc = parse_command(line, args);

    if (argc > 0) {
      if (strcmp(args[0], "exit") == 0) {
        is_running = 0;
        cleanup_backups();
        cleanup_args(argc, args);
        break;
      } else if (strcmp(args[0], "add") == 0) {
        handle_add(argc, args);
      } else if (strcmp(args[0], "end") == 0) {
        handle_end(argc, args);
      } else if (strcmp(args[0], "list") == 0) {
        handle_list();
      } else if (strcmp(args[0], "restore") == 0) {
        handle_restore(argc, args);
      } else {
        fprintf(stderr, "Unknown command: %s\n", args[0]);
      }
    }
    cleanup_args(argc, args);
  }

  free(line);
  return 0;
}
