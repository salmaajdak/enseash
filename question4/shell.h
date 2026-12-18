#ifndef Q4_SHELL_H
#define Q4_SHELL_H

#define _POSIX_C_SOURCE 200809L

#include <unistd.h>
#include <sys/wait.h>
#include <string.h>
#include <errno.h>
#include <stdlib.h>
#include <signal.h>

#define BUFFER_SIZE 1024
#define NUMBER_SIZE 16
#define DECIMAL_BASE 10
#define EXEC_ERROR 127
#define NO_STATUS -1

/* Declare the functions implemented in shell.c */
int display(int fd, const char *message);
int display_number(unsigned int number);
int display_prompt(int status);
int read_command(char *command);
int execute_command(const char *command, int *status);

#endif
