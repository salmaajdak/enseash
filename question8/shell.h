#ifndef Q8_SHELL_H
#define Q8_SHELL_H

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
#define MAX_COMMANDS 16
#define PIPE_READ 0
#define PIPE_WRITE 1
#define PIPE_ENDS 2
#define OUTPUT_MODE 0644
#define NUMBER_SIZE 32
#define DECIMAL_BASE 10
#define EXEC_ERROR 127
#define NO_STATUS -1
#define NS_PER_SECOND 1000000000LL
#define NS_PER_MS 1000000LL

/* Keep each command's arguments and redirection filenames together */
struct command {
    char words[BUFFER_SIZE];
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
int parse_pipeline(char *line, struct command commands[]);
int connect_stream(int fd, int target);
int redirect_stream(const char *path, int target, int flags);
void close_pipes(int pipes[][PIPE_ENDS], int count);
void cancel_children(const pid_t children[], int count);
void run_child(const struct command *command, int index, int count,
               int pipes[][PIPE_ENDS]);
int execute_pipeline(const struct command commands[], int count,
                     int *status, unsigned long long *elapsed_ms);

#endif
