#define _GNU_SOURCE
#include "parser.h"
#include <ctype.h>
#include <stdlib.h>
#include <string.h>

int parse_command(char *line, char **args) {
  int argc = 0;
  char *p = line;

  while (*p && isspace(*p))
    p++;

  while (*p) {
    if (argc >= MAX_ARGS - 1)
      break;

    char *start = p;
    char *arg = NULL;
    int len = 0;

    if (*p == '"') {
      p++;
      start = p;
      while (*p && *p != '"') {
        p++;
        len++;
      }
      if (*p == '"') {
        p++;
      }
      arg = strndup(start, len);
    } else {
      while (*p && !isspace(*p)) {
        p++;
        len++;
      }
      if (*p) {
        p++;
      }
      arg = strndup(start, len);
    }

    if (arg) {
      args[argc++] = arg;
    }

    while (*p && isspace(*p))
      p++;
  }
  args[argc] = NULL;
  return argc;
}

void cleanup_args(int argc, char **args) {
  for (int i = 0; i < argc; i++) {
    if (args[i])
      free(args[i]);
    args[i] = NULL;
  }
}
