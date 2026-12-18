#ifndef Q9_SHELL_H
#define Q9_SHELL_H

#define _DEFAULT_SOURCE
#define _DARWIN_C_SOURCE

#include <unistd.h>
#include <sys/wait.h>
#include <string.h>
#include <errno.h>
#include <stdlib.h>
#include <signal.h>
#include <time.h>
#include <fcntl.h>
#include <poll.h>
#include <sys/resource.h>

#define BUFFER_SIZE 1024
#define MAX_ARGS 64
#define MAX_COMMANDS 16
#define MAX_JOBS 16
#define POLL_DELAY_MS 20
#define US_PER_MS 1000ULL
#define US_PER_SECOND 1000000ULL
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

/* Keep program arguments separate from redirection filenames */
struct command {
    char words[BUFFER_SIZE];
    char *arguments[MAX_ARGS];
    const char *input_file;
    const char *output_file;
};

/* Track all children belonging to one foreground or background pipeline */
struct job {
    pid_t children[MAX_COMMANDS];
    int count;
    int remaining;
    int status;
    unsigned int id;
    int active;
    struct timespec start;
    unsigned long long elapsed_ms;
    unsigned long long cpu_us;
    char text[BUFFER_SIZE];
};

/* Store prompt information and the background job table */
struct shell {
    struct job jobs[MAX_JOBS];
    unsigned int next_id;
    int status;
    unsigned long long elapsed_ms;
};

/* Declare the functions implemented in shell.c */
int display(int fd, const char *message);
int display_number(unsigned long long number);
int display_prompt(int status, unsigned long long elapsed_ms);
int parse_command(const char *line, char *words, struct command *parsed);
int parse_pipeline(char *line, struct command commands[]);
int connect_stream(int fd, int target);
int redirect_stream(const char *path, int target, int flags);
void close_pipes(int pipes[][PIPE_ENDS], int count);
void cancel_children(const pid_t children[], int count);
void run_child(const struct command *command, int index, int count,
               int pipes[][PIPE_ENDS], int background);
int start_pipeline(const struct command commands[], int count,
                   int background, struct job *job);
int collect_job(struct job *job);
int active_jobs(const struct shell *shell);
int show_prompt(const struct shell *shell);
int check_jobs(struct shell *shell);
int read_command(char *line, struct shell *shell);
int parse_background(char *line);
int wait_foreground(struct shell *shell, struct job *job);

#endif
