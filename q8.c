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

/* Store the executable arguments separately from redirection filenames */
struct command {
    char words[BUFFER_SIZE];
    char *arguments[MAX_ARGS];
    const char *input_file;
    const char *output_file;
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
 * Read one command line from standard input
 * Input: standard input; command points to a BUFFER_SIZE character buffer
 * Output: command receives a null-terminated line on success
 * Return: 1 for a line, 0 for EOF without a command,
 *         -1 for a read error or a command that exceeds the buffer
 */
int read_command(char *command)
{
    size_t length = 0;
    char character;
    ssize_t count;

    while (1) { /* Read until a newline, EOF or an error is encountered */
        count = read(STDIN_FILENO, &character, 1);

        if (count < 0 && errno == EINTR) { /* Retry an interrupted read */
            continue;
        }
        if (count < 0) { /* Report other read errors to the caller */
            return -1;
        }
        if (count == 0 || character == '\n') { /* Stop at EOF or the end of the line */
            break;
        }
        if (length == BUFFER_SIZE - 1) { /* Keep one position for the final null character */
            return -1;
        }

        command[length++] = character;
    }

    command[length] = '\0';
    return count == 0 && length == 0 ? 0 : 1;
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
 *        pipes, the array of count - 1 pipes
 * Output: the child connects its streams and replaces itself with the program
 * Return: never; a setup failure exits with failure, an exec failure with 127
 */
void run_child(const struct command *command, int index, int count,
               int pipes[][PIPE_ENDS])
{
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
 * Start all pipeline stages, wait for them and measure the total duration
 * Input: commands, the parsed stages; count, their number from 1 to MAX_COMMANDS
 * Output: *status receives the last stage's termination status;
 *         *elapsed_ms receives the duration until all stages have terminated
 * Return: 0 on success, -1 on a parent-side pipe, fork, wait or clock error
 */
int execute_pipeline(const struct command commands[], int count,
                     int *status, unsigned long long *elapsed_ms)
{
    int pipes[MAX_COMMANDS - 1][PIPE_ENDS];
    pid_t children[MAX_COMMANDS];
    struct timespec start, end;
    int failed = 0;

    if (clock_gettime(CLOCK_MONOTONIC, &start) < 0) { /* Start timing before creating pipes and processes */
        return -1;
    }

    for (int i = 0; i < count - 1; i++) { /* One pipe connects each adjacent pair of commands */
        if (pipe(pipes[i]) < 0) { /* Release pipes created before the failure */
            close_pipes(pipes, i);
            return -1;
        }
    }

    for (int i = 0; i < count; i++) { /* Launch every stage before waiting to avoid a full-pipe deadlock */
        children[i] = fork();

        if (children[i] < 0) { /* Cancel an incomplete pipeline instead of leaving children running */
            close_pipes(pipes, count - 1);
            cancel_children(children, i);
            return -1;
        }
        if (children[i] == 0) { /* Only the new child executes this stage */
            run_child(&commands[i], i, count, pipes);
        }
    }

    close_pipes(pipes, count - 1);

    for (int i = 0; i < count; i++) { /* Collect all children, including stages before the final command */
        int child_status;
        pid_t result;

        do { /* Retry waits interrupted by signals */
            result = waitpid(children[i], &child_status, 0);
        } while (result < 0 && errno == EINTR);

        if (result < 0) { /* Continue collecting the other children after a wait failure */
            failed = 1;
        } else if (i == count - 1) { /* The prompt reports the final command's status */
            *status = child_status;
        }
    }

    if (failed || clock_gettime(CLOCK_MONOTONIC, &end) < 0) { /* Require successful waiting and a final timestamp */
        return -1;
    }

    long long elapsed_ns =
        (long long)(end.tv_sec - start.tv_sec) * NS_PER_SECOND
        + end.tv_nsec - start.tv_nsec;

    *elapsed_ms = (unsigned long long)(elapsed_ns / NS_PER_MS);
    return 0;
}

/*
 * Run the shell until standalone exit or EOF
 * Input: command lines from standard input; no function parameters
 * Output: prompts, command results, diagnostics and the goodbye message
 * Return: EXIT_SUCCESS on normal exit, EXIT_FAILURE on a shell error
 */
int main(void)
{
    char line[BUFFER_SIZE];
    struct command commands[MAX_COMMANDS];
    int status = NO_STATUS;
    unsigned long long elapsed_ms = 0;

    if (signal(SIGINT, SIG_IGN) == SIG_ERR) { /* Keep the parent shell alive when Ctrl+C is pressed */
        return EXIT_FAILURE;
    }
    if (display(STDOUT_FILENO,
                "Bienvenue dans le Shell ENSEA.\n"
                "Pour quitter, tapez 'exit'.\n") < 0) { /* Verify the initial output */
        return EXIT_FAILURE;
    }

    while (1) { /* Repeat the read, parse and execute cycle */
        if (display_prompt(status, elapsed_ms) < 0) { /* Stop if the prompt cannot be written */
            return EXIT_FAILURE;
        }

        int result = read_command(line);

        if (result < 0) { /* Reject unreadable or oversized command lines */
            if (display(STDERR_FILENO, "Input error or command too long\n") < 0) { /* Check diagnostic output */
                return EXIT_FAILURE;
            }
            return EXIT_FAILURE;
        }
        if (result == 0) { /* Leave at the end of standard input */
            break;
        }

        int count = parse_pipeline(line, commands);

        if (count < 0) { /* Reject empty stages, invalid redirections and excessive arguments or stages */
            if (display(STDERR_FILENO, "Invalid command or too many arguments/stages\n") < 0) { /* Check diagnostic output */
                return EXIT_FAILURE;
            }
            continue;
        }
        if (count == 0) { /* Ignore empty lines and whitespace */
            continue;
        }
        if (count == 1 && commands[0].arguments[1] == NULL &&
            commands[0].input_file == NULL && commands[0].output_file == NULL &&
            strncmp(commands[0].arguments[0], "exit", sizeof("exit")) == 0) {
            /* Handle standalone exit in the parent rather than executing a program */
            break;
        }

        if (execute_pipeline(commands, count, &status, &elapsed_ms) < 0) { /* Stop on parent-side execution or timing failures */
            if (display(STDERR_FILENO, "Execution or timing error\n") < 0) { /* Check diagnostic output */
                return EXIT_FAILURE;
            }
            return EXIT_FAILURE;
        }
    }

    if (display(STDOUT_FILENO, "Bye bye...\n") < 0) { /* Check the final output */
        return EXIT_FAILURE;
    }
    return EXIT_SUCCESS;
}

