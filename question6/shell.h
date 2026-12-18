#ifndef Q6_SHELL_H
#define Q6_SHELL_H

#define _POSIX_C_SOURCE 200809L

#include <unistd.h>
#include <sys/wait.h>
#include <string.h>
#include <errno.h>
#include <stdlib.h>
#include <signal.h>
#include <time.h>

#define BUFFER_SIZE 1024
#define MAX_ARGS 64
#define NUMBER_SIZE 32
#define DECIMAL_BASE 10
#define EXEC_ERROR 127
#define NO_STATUS -1
#define NS_PER_SECOND 1000000000LL
#define NS_PER_MS 1000000LL

/* Declare the functions implemented in shell.c */
int display(int fd, const char *message);
int display_number(unsigned long long number);
int display_prompt(int status, unsigned long long elapsed_ms);
int read_command(char *command);
int parse_command(char *command, char *arguments[]);
int execute_command(char *const arguments[], int *status,
                    unsigned long long *elapsed_ms);

#endif
