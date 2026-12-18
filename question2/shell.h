#ifndef Q2_SHELL_H
#define Q2_SHELL_H

#define _POSIX_C_SOURCE 200809L

#include <unistd.h>
#include <sys/wait.h>
#include <string.h>
#include <errno.h>
#include <stdlib.h>

#define BUFFER_SIZE 1024
#define EXEC_ERROR 127

/* Declare the functions shared by the source files */
int display(int fd, const char *message);
int read_command(char *command);
int execute_command(const char *command);

#endif
