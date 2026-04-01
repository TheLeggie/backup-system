#ifndef PARSER_H
#define PARSER_H

#define MAX_ARGS 64

int parse_command(char *line, char **args);
void cleanup_args(int argc, char **args);

#endif
