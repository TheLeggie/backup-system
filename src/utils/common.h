#ifndef COMMON_H
#define COMMON_H

#include <signal.h>
#include <stdio.h>
#include <stdlib.h>

#define ERR(source)                                                            \
  (kill(0, SIGKILL), perror(source),                                           \
   fprintf(stderr, "%s:%d\n", __FILE__, __LINE__), exit(EXIT_FAILURE))

#endif
