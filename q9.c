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

/* Store the executable arguments separately from redirection filenames */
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

/* Keep prompt information and background jobs outside executed child programs */
struct shell {
    struct job jobs[MAX_JOBS];
    unsigned int next_id;
    int status;
    unsigned long long elapsed_ms;
};

/*
 * Write a complete message to a file descriptor
 * Input: fd, the destination; message, a string shorter than BUFFER_SIZE
 * Output: the message is written to fd
 * Return: 0 on success, -1 if writing fails
 */
int display(int fd, const char *message)
{
    size_t length = strnlen(message, BUFFER_SIZE);

    while (length > 0) { /* Continue until the entire message is written */
        ssize_t count = write(fd, message, length);

        if (count < 0 && errno == EINTR) { /* Retry after a signal interrupts write */
            continue;
        }
        if (count <= 0) { /* Stop on failure or if write makes no progress */
            return -1;
        }

        message += count;
        length -= (size_t)count;
    }
    return 0;
}

/*
 * Display an unsigned integer without printf
 * Input: number, the value to display
 * Output: its decimal representation is written to standard output
 * Return: 0 on success, -1 if writing fails
 */
int display_number(unsigned long long number)
{
    char digits[NUMBER_SIZE];
    size_t position = sizeof(digits) - 1;
    digits[position] = '\0';

    do { /* Build digits backwards; execute once even when number is zero */
        digits[--position] = (char)('0' + number % DECIMAL_BASE);
        number /= DECIMAL_BASE;
    } while (number > 0);

    return display(STDOUT_FILENO, digits + position);
}

/*
 * Display the prompt with the previous command's result and duration
 * Input: status, the encoded waitpid result or NO_STATUS;
 *        elapsed_ms, the measured duration in milliseconds
 * Output: the prompt is written to standard output
 * Return: 0 on success, -1 for an invalid status or a write failure
 */
int display_prompt(int status, unsigned long long elapsed_ms)
{
    if (status == NO_STATUS) { /* No command has finished before the first prompt */
        return display(STDOUT_FILENO, "enseash % ");
    }

    const char *type;
    unsigned int value;

    if (WIFEXITED(status)) { /* Decode a normal termination, including nonzero exit codes */
        type = "exit:";
        value = (unsigned int)WEXITSTATUS(status);
    } else if (WIFSIGNALED(status)) { /* Decode a termination caused by a signal */
        type = "sign:";
        value = (unsigned int)WTERMSIG(status);
    } else { /* Only terminated child processes are expected here */
        return -1;
    }

    if (display(STDOUT_FILENO, "enseash [") < 0 ||
        display(STDOUT_FILENO, type) < 0 ||
        display_number(value) < 0 ||
        display(STDOUT_FILENO, "|") < 0 ||
        display_number(elapsed_ms) < 0 ||
        display(STDOUT_FILENO, "ms] % ") < 0) { /* Stop if any part of the prompt cannot be written */
        return -1;
    }
    return 0;
}

/*
 * Parse arguments and optional < and > redirections, with or without spaces
 * Input: line, the command text; words, a BUFFER_SIZE character buffer;
 *        parsed, the command structure to fill
 * Output: words stores the strings referenced by parsed
 * Return: the argument count, or -1 for invalid syntax or too many arguments
 * Quotes, escapes, append mode and repeated redirections are not supported
 */
int parse_command(const char *line, char *words, struct command *parsed)
{
    int count = 0;
    char pending = '\0';
    size_t used = 0;
    parsed->input_file = NULL;
    parsed->output_file = NULL;

    while (*line != '\0') { /* Read arguments and redirection operators in order */
        if (*line == ' ' || *line == '\t') { /* Skip separators between tokens */
            line++;
            continue;
        }
        if (*line == '<' || *line == '>') { /* The next word must be a filename */
            if (pending != '\0' ||
                (*line == '<' && parsed->input_file != NULL) ||
                (*line == '>' && parsed->output_file != NULL)) { /* Reject missing filenames and repeated redirections */
                return -1;
            }
            pending = *line++;
            continue;
        }

        char *word = words + used;

        while (*line != '\0' && *line != ' ' && *line != '\t' &&
               *line != '<' && *line != '>') { /* Copy one argument or filename */
            if (used >= BUFFER_SIZE - 1) { /* Reserve space for its null terminator */
                return -1;
            }
            words[used++] = *line++;
        }
        words[used++] = '\0';

        if (pending == '<') { /* Remove the input filename from the program arguments */
            parsed->input_file = word;
        } else if (pending == '>') { /* Remove the output filename from the program arguments */
            parsed->output_file = word;
        } else { /* Keep ordinary words in the array passed to execvp */
            if (count == MAX_ARGS - 1) { /* Reserve the final pointer for NULL */
                return -1;
            }
            parsed->arguments[count++] = word;
        }
        pending = '\0';
    }

    parsed->arguments[count] = NULL;

    if (pending != '\0' ||
        (count == 0 && (parsed->input_file != NULL ||
                        parsed->output_file != NULL))) { /* Require both a filename after each operator and a program to run */
        return -1;
    }
    return count;
}

/*
 * Split a line into commands connected by pipes
 * Input: line, a writable string; commands, an array of MAX_COMMANDS entries
 * Output: each entry contains its own words, arguments and redirections
 * Return: the command count, 0 for an empty line, or -1 for invalid syntax
 * Quotes, escapes, append mode and background execution are not supported
 */
int parse_pipeline(char *line, struct command commands[])
{
    int count = 0;
    char *part = line;

    while (1) { /* Parse every command between two pipe operators */
        char *separator = part;

        while (*separator != '\0' && *separator != '|') { /* Locate the next pipe */
            separator++;
        }

        int has_pipe = *separator == '|';
        *separator = '\0';

        if (count == MAX_COMMANDS) { /* Keep the pipeline within its array bounds */
            return -1;
        }

        int arguments = parse_command(part, commands[count].words,
                                      &commands[count]);

        if (arguments < 0) { /* Reject invalid redirections or excessive arguments */
            return -1;
        }
        if (arguments == 0) { /* Empty pipeline stages are invalid */
            if (count == 0 && !has_pipe) { /* A completely empty line is harmless */
                return 0;
            }
            return -1;
        }

        count++;

        if (!has_pipe) { /* The final command has been parsed */
            return count;
        }
        part = separator + 1;
    }
}

/*
 * Duplicate a descriptor onto a standard stream
 * Input: fd, the source descriptor; target, the destination descriptor
 * Output: target refers to the same open file or pipe as fd
 * Return: 0 on success, -1 if dup2 fails
 */
int connect_stream(int fd, int target)
{
    while (dup2(fd, target) < 0) { /* Retry when a signal interrupts duplication */
        if (errno != EINTR) { /* Other failures cannot be resolved by retrying */
            return -1;
        }
    }
    return 0;
}

/*
 * Redirect a standard stream to a file in a child process
 * Input: path, the filename; target, the stream; flags, the open options
 * Output: target refers to the file; the temporary descriptor is closed
 * Return: 0 on success, -1 if opening, duplicating or closing fails
 */
int redirect_stream(const char *path, int target, int flags)
{
    int fd = open(path, flags, OUTPUT_MODE);

    if (fd < 0) { /* The file may be missing or inaccessible */
        return -1;
    }
    if (fd == target) { /* The file already uses the required descriptor */
        return 0;
    }
    if (connect_stream(fd, target) < 0) { /* Release the descriptor after a duplication failure */
        close(fd);
        return -1;
    }
    return close(fd);
}

/*
 * Release the original pipe descriptors held by the calling process
 * Input: pipes, the descriptor array; count, the number of created pipes
 * Output: both original ends of each pipe are closed
 * Return: none; duplicates on standard input or output remain open
 */
void close_pipes(int pipes[][PIPE_ENDS], int count)
{
    for (int i = 0; i < count; i++) { /* Release unused ends so readers can eventually receive EOF */
        close(pipes[i][PIPE_READ]);
        close(pipes[i][PIPE_WRITE]);
    }
}

/*
 * Stop and reap children if pipeline creation fails
 * Input: children, the owned child PIDs; count, their number
 * Output: existing children are terminated and their resources collected
 * Return: none; this function is used only after a parent-side failure
 */
void cancel_children(const pid_t children[], int count)
{
    for (int i = 0; i < count; i++) { /* Stop only children already created for this pipeline */
        kill(children[i], SIGKILL);
    }

    for (int i = 0; i < count; i++) { /* Reap each child to avoid leaving zombies */
        while (waitpid(children[i], NULL, 0) < 0) { /* Retry waits interrupted by signals */
            if (errno != EINTR) { /* Stop retrying if the child cannot be collected */
                break;
            }
        }
    }
}

/*
 * Configure and execute one pipeline stage in its child process
 * Input: command, the stage; index, its position; count, the stage count;
 *        pipes, the array of count - 1 pipes; background, whether to detach input
 * Output: the child connects its streams and replaces itself with the program
 * Return: never; a setup failure exits with failure, an exec failure with 127
 */
void run_child(const struct command *command, int index, int count,
               int pipes[][PIPE_ENDS], int background)
{
    if (background && setpgid(0, 0) < 0) { /* Protect background commands from terminal Ctrl+C */
        _exit(EXIT_FAILURE);
    }
    if (signal(SIGINT, SIG_DFL) == SIG_ERR ||
        signal(SIGPIPE, SIG_DFL) == SIG_ERR) { /* Restore normal command signal handling */
        _exit(EXIT_FAILURE);
    }

    if ((index > 0 &&
         connect_stream(pipes[index - 1][PIPE_READ], STDIN_FILENO) < 0) ||
        (index < count - 1 &&
         connect_stream(pipes[index][PIPE_WRITE], STDOUT_FILENO) < 0)) {
        /* Read from the preceding pipe and write to the following pipe */
        if (display(STDERR_FILENO, "Cannot connect pipe\n") < 0) { /* Report setup errors outside the pipeline output */
            _exit(EXIT_FAILURE);
        }
        _exit(EXIT_FAILURE);
    }

    close_pipes(pipes, count - 1);

    if (background && index == 0 && command->input_file == NULL &&
        redirect_stream("/dev/null", STDIN_FILENO, O_RDONLY) < 0) {
        /* Prevent a background program from consuming shell input */
        _exit(EXIT_FAILURE);
    }

    if ((command->input_file != NULL &&
         redirect_stream(command->input_file, STDIN_FILENO, O_RDONLY) < 0) ||
        (command->output_file != NULL &&
         redirect_stream(command->output_file, STDOUT_FILENO,
                         O_WRONLY | O_CREAT | O_TRUNC) < 0)) {
        /* Explicit file redirections override this stage's pipe connections */
        if (display(STDERR_FILENO, "Cannot redirect input or output\n") < 0) { /* Keep the diagnostic on standard error */
            _exit(EXIT_FAILURE);
        }
        _exit(EXIT_FAILURE);
    }

    execvp(command->arguments[0], command->arguments);

    if (display(STDERR_FILENO, "Cannot execute command\n") < 0) { /* execvp returns only on failure */
        _exit(EXIT_FAILURE);
    }
    _exit(EXEC_ERROR);
}

/*
 * Start a pipeline without waiting for its completion
 * Input: commands, the parsed stages; count, their number; background, the mode
 * Output: job receives child PIDs, timing information and termination tracking
 * Return: 0 on success, -1 if creating pipes or children fails
 */
int start_pipeline(const struct command commands[], int count,
                   int background, struct job *job)
{
    int pipes[MAX_COMMANDS - 1][PIPE_ENDS];
    job->count = count;
    job->remaining = count;
    job->status = NO_STATUS;
    job->cpu_us = 0;

    if (clock_gettime(CLOCK_MONOTONIC, &job->start) < 0) { /* Record launch time before creating children */
        return -1;
    }
    for (int i = 0; i < count - 1; i++) { /* Connect each adjacent pair of commands */
        if (pipe(pipes[i]) < 0) { /* Release previously created pipes on failure */
            close_pipes(pipes, i);
            return -1;
        }
    }
    for (int i = 0; i < count; i++) { /* Start all commands before waiting for any of them */
        job->children[i] = fork();
        if (job->children[i] < 0) { /* Cancel an incomplete pipeline */
            close_pipes(pipes, count - 1);
            cancel_children(job->children, i);
            return -1;
        }
        if (job->children[i] == 0) { /* Configure and execute this stage in its child */
            run_child(&commands[i], i, count, pipes, background);
        }
    }
    close_pipes(pipes, count - 1);
    job->active = 1;
    return 0;
}

/*
 * Collect any terminated children of a job without blocking
 * Input: job, a running foreground or background pipeline
 * Output: child states, remaining count, wall duration and accumulated CPU time
 * Return: 0 on success, -1 if waiting or reading the clock fails
 */
int collect_job(struct job *job)
{
    for (int i = 0; i < job->count; i++) { /* Examine every child that has not been collected yet */
        if (job->children[i] <= 0) { /* Skip already reaped children */
            continue;
        }
        int status;
        struct rusage usage;
        pid_t result;
        do { /* Retry an interrupted nonblocking wait */
            result = wait4(job->children[i], &status, WNOHANG, &usage);
        } while (result < 0 && errno == EINTR);

        if (result < 0) { /* Report unexpected wait errors */
            return -1;
        }
        if (result == 0) { /* This child is still running */
            continue;
        }
        job->children[i] = -1;
        job->remaining--;
        job->cpu_us +=
            (unsigned long long)usage.ru_utime.tv_sec * US_PER_SECOND
            + (unsigned long long)usage.ru_utime.tv_usec
            + (unsigned long long)usage.ru_stime.tv_sec * US_PER_SECOND
            + (unsigned long long)usage.ru_stime.tv_usec;

        if (i == job->count - 1) { /* Preserve the final stage's status even if it ends first */
            job->status = status;
        }
    }
    if (job->remaining == 0) { /* Stop wall timing as soon as completion is detected */
        struct timespec end;
        if (clock_gettime(CLOCK_MONOTONIC, &end) < 0) { /* Require a valid finishing timestamp */
            return -1;
        }
        long long ns = (long long)(end.tv_sec - job->start.tv_sec)
                       * NS_PER_SECOND + end.tv_nsec - job->start.tv_nsec;
        job->elapsed_ms = (unsigned long long)(ns / NS_PER_MS);
    }
    return 0;
}

/*
 * Count running background jobs
 * Input: shell, the table containing tracked jobs
 * Output: none
 * Return: the number of active jobs rather than the number of child processes
 */
int active_jobs(const struct shell *shell)
{
    int count = 0;
    for (int i = 0; i < MAX_JOBS; i++) { /* Count occupied job entries */
        count += shell->jobs[i].active != 0;
    }
    return count;
}

/*
 * Display the current shell prompt
 * Input: shell, the previous result and background job table
 * Output: a background count or the previous result is written to the terminal
 * Return: 0 on success, -1 if writing fails
 */
int show_prompt(const struct shell *shell)
{
    int count = active_jobs(shell);
    if (count > 0) { /* Advertise running background jobs while keeping input available */
        if (display(STDOUT_FILENO, "enseash [") < 0 ||
            display_number((unsigned int)count) < 0 ||
            display(STDOUT_FILENO, "&] % ") < 0) { /* Check each part of the prompt */
            return -1;
        }
        return 0;
    }
    return display_prompt(shell->status, shell->elapsed_ms);
}

/*
 * Collect background completions and announce them
 * Input: shell, the background jobs and previous prompt result
 * Output: completion messages, CPU times and updated prompt information
 * Return: the number of announced jobs, or -1 on a wait or output error
 */
int check_jobs(struct shell *shell)
{
    int completed = 0;
    for (int i = 0; i < MAX_JOBS; i++) { /* Poll only active background entries */
        struct job *job = &shell->jobs[i];
        if (!job->active) { /* Empty entries have no children to inspect */
            continue;
        }
        if (collect_job(job) < 0) { /* Propagate errors without losing their cause */
            return -1;
        }
        if (job->remaining != 0) { /* A pipeline finishes only after all its children end */
            continue;
        }
        if (display(STDOUT_FILENO, "\n[") < 0 ||
            display_number(job->id) < 0 ||
            display(STDOUT_FILENO, "]+ Ended: ") < 0 ||
            display(STDOUT_FILENO, job->text) < 0 ||
            display(STDOUT_FILENO, "\nCPU: ") < 0 ||
            display_number(job->cpu_us / US_PER_MS) < 0 ||
            display(STDOUT_FILENO, "ms\n") < 0) { /* Print CPU usage from wait4 separately from elapsed wall time */
            return -1;
        }
        shell->status = job->status;
        shell->elapsed_ms = job->elapsed_ms;
        job->active = 0;
        completed++;
    }
    return completed;
}

/*
 * Read a line while monitoring background jobs
 * Input: standard input; shell, the job table; line, a BUFFER_SIZE buffer
 * Output: line receives a terminated string and completed jobs are announced
 * Return: 1 for a line, 0 for EOF without input, -1 on error or overflow
 */
int read_command(char *line, struct shell *shell)
{
    size_t length = 0;
    line[0] = '\0';
    while (1) { /* Alternate input readiness checks with nonblocking job collection */
        int completed = check_jobs(shell);
        if (completed < 0) { /* Report wait or notification failures */
            return -1;
        }
        if (completed > 0) { /* Redraw the prompt after an asynchronous notification */
            if (show_prompt(shell) < 0 || display(STDOUT_FILENO, line) < 0) { /* Restore any characters already read */
                return -1;
            }
        }
        struct pollfd input = {STDIN_FILENO, POLLIN, 0};
        int delay = active_jobs(shell) > 0 ? POLL_DELAY_MS : -1;
        int ready = poll(&input, 1, delay);
        if (ready < 0 && errno == EINTR) { /* Retry interrupted input polling */
            continue;
        }
        if (ready < 0 || (input.revents & (POLLERR | POLLNVAL))) { /* Reject input descriptor errors */
            return -1;
        }
        if (ready == 0) { /* Poll jobs again when the monitoring interval expires */
            continue;
        }
        char character;
        ssize_t count = read(STDIN_FILENO, &character, 1);
        if (count < 0 && errno == EINTR) { /* Retry an interrupted read */
            continue;
        }
        if (count < 0) { /* Report other read errors */
            return -1;
        }
        if (count == 0 || character == '\n') { /* Return a complete line or EOF */
            return count == 0 && length == 0 ? 0 : 1;
        }
        if (length == BUFFER_SIZE - 1) { /* Preserve space for the null terminator */
            return -1;
        }
        line[length++] = character;
        line[length] = '\0';
    }
}

/*
 * Recognize an optional trailing background operator
 * Input: line, a writable command line
 * Output: the final ampersand and trailing whitespace are removed
 * Return: 1 for background execution, 0 for foreground, -1 for invalid syntax
 */
int parse_background(char *line)
{
    size_t length = strnlen(line, BUFFER_SIZE);
    while (length > 0 && (line[length - 1] == ' ' || line[length - 1] == '\t')) { /* Ignore trailing whitespace */
        line[--length] = '\0';
    }
    int background = length > 0 && line[length - 1] == '&';
    if (background) { /* Remove the operator before parsing commands and pipes */
        line[--length] = '\0';
    }
    for (size_t i = 0; i < length; i++) { /* This version accepts only one ampersand at the end */
        if (line[i] == '&') { /* Reject command lists and the unsupported && operator */
            return -1;
        }
    }
    return background;
}

/*
 * Wait for a foreground pipeline while continuing to collect background jobs
 * Input: shell, the background table; job, the newly launched foreground job
 * Output: prompt result and duration become those of the foreground pipeline
 * Return: 0 on success, -1 on a wait or notification error
 */
int wait_foreground(struct shell *shell, struct job *job)
{
    while (job->remaining > 0) { /* Monitor every child until this pipeline finishes */
        if (collect_job(job) < 0 || check_jobs(shell) < 0) { /* Collect foreground and background children independently */
            return -1;
        }
        if (job->remaining > 0) { /* Yield CPU instead of repeatedly polling without a pause */
            if (poll(NULL, 0, POLL_DELAY_MS) < 0 && errno != EINTR) { /* Reject unexpected timer errors */
                return -1;
            }
        }
    }
    shell->status = job->status;
    shell->elapsed_ms = job->elapsed_ms;
    job->active = 0;
    return 0;
}

/*
 * Run the shell with arguments, redirections, pipes and background jobs
 * Input: command lines on standard input; no function parameters
 * Output: prompts, job identifiers, completion messages and command output
 * Return: EXIT_SUCCESS on exit or EOF, EXIT_FAILURE on a shell error
 */
int main(void)
{
    struct shell shell = {.next_id = 1, .status = NO_STATUS};
    struct command commands[MAX_COMMANDS];
    char line[BUFFER_SIZE];
    char original[BUFFER_SIZE];

    if (signal(SIGINT, SIG_IGN) == SIG_ERR) { /* Keep terminal Ctrl+C from terminating the shell */
        return EXIT_FAILURE;
    }
    if (display(STDOUT_FILENO, "Bienvenue dans le Shell ENSEA.\nPour quitter, tapez 'exit'.\n") < 0) { /* Check welcome output */
        return EXIT_FAILURE;
    }
    while (1) { /* Read and launch one command line at a time */
        if (check_jobs(&shell) < 0 || show_prompt(&shell) < 0) { /* Announce completed jobs before prompting */
            return EXIT_FAILURE;
        }
        int result = read_command(line, &shell);
        if (result < 0) { /* Report input failures without executing a partial line */
            display(STDERR_FILENO, "Input or background monitoring error\n");
            return EXIT_FAILURE;
        }
        if (result == 0) { /* Exit on EOF without waiting for background commands */
            break;
        }
        size_t length = strnlen(line, BUFFER_SIZE);
        for (size_t i = 0; i <= length; i++) { /* Save the original text before parsers modify it */
            original[i] = line[i];
        }
        int background = parse_background(line);
        int count = background < 0 ? -1 : parse_pipeline(line, commands);
        if (count < 0 || (background && count == 0)) { /* Reject invalid operators, redirections and empty jobs */
            if (display(STDERR_FILENO, "Invalid command or too many arguments/stages\n") < 0) { /* Check diagnostic output */
                return EXIT_FAILURE;
            }
            continue;
        }
        if (count == 0) { /* Ignore empty lines */
            continue;
        }
        if (!background && count == 1 && commands[0].arguments[1] == NULL &&
            commands[0].input_file == NULL && commands[0].output_file == NULL &&
            strncmp(commands[0].arguments[0], "exit", sizeof("exit")) == 0) { /* Handle standalone exit in the parent */
            break;
        }
        struct job foreground = {0};
        struct job *job = &foreground;
        if (background) { /* Reserve a free table entry before starting children */
            job = NULL;
            for (int i = 0; i < MAX_JOBS; i++) { /* Find the first reusable job slot */
                if (!shell.jobs[i].active) { /* Reuse entries only after their children were collected */
                    job = &shell.jobs[i];
                    break;
                }
            }
            if (job == NULL) { /* Refuse additional jobs when the bounded table is full */
                if (display(STDERR_FILENO, "Too many background jobs\n") < 0) { /* Check diagnostic output */
                    return EXIT_FAILURE;
                }
                continue;
            }
        }
        if (start_pipeline(commands, count, background, job) < 0) { /* Stop if creating the pipeline fails */
            display(STDERR_FILENO, "Cannot start pipeline\n");
            return EXIT_FAILURE;
        }
        if (background) { /* Return immediately after registering the new background job */
            job->id = shell.next_id++;
            for (size_t i = 0; i <= length; i++) { /* Keep the command text after the next input line overwrites its buffer */
                job->text[i] = original[i];
            }
            if (display(STDOUT_FILENO, "[") < 0 ||
                display_number(job->id) < 0 || display(STDOUT_FILENO, "] ") < 0 ||
                display_number((unsigned long long)job->children[count - 1]) < 0 ||
                display(STDOUT_FILENO, "\n") < 0) { /* Show the job number and final stage PID */
                return EXIT_FAILURE;
            }
        } else { /* Foreground commands keep the shell waiting until all stages finish */
            if (wait_foreground(&shell, job) < 0) { /* Report wait or notification failures */
                return EXIT_FAILURE;
            }
        }
    }
    if (display(STDOUT_FILENO, "Bye bye...\n") < 0) { /* Check final output before leaving running background jobs detached */
        return EXIT_FAILURE;
    }
    return EXIT_SUCCESS;
}
