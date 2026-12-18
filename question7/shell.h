#ifndef Q7_SHELL_H
#define Q7_SHELL_H

#define _POSIX_C_SOURCE 200809L

#include <unistd.h>
#include <sys/wait.h>
#include <string.h>
#include <errno.h>
#include <stdlib.h>
#include <signal.h>
#include <time.h>
#include <fcntl.h>

#define BUFFER_SIZE 1024
#define MAX_ARGS 64
#define OUTPUT_MODE 0644
#define NUMBER_SIZE 32
#define DECIMAL_BASE 10
#define EXEC_ERROR 127
#define NO_STATUS -1
#define NS_PER_SECOND 1000000000LL
#define NS_PER_MS 1000000LL

/* Keep program arguments separate from redirection filenames */
struct command {
    char *arguments[MAX_ARGS];
    const char *input_file;
    const char *output_file;
};

/* Declare the functions implemented in shell.c */
int display(int fd, const char *message);
int display_number(unsigned long long number);
int display_prompt(int status, unsigned long long elapsed_ms);
int read_command(char *command);
int parse_command(const char *line, char *words, struct command *parsed);
int redirect_stream(const char *path, int target, int flags);
int execute_command(const struct command *parsed, int *status,
                    unsigned long long *elapsed_ms);

#endif

