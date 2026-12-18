#include "shell.h"

/*
 * Write a complete message to a file descriptor
 * Input: fd, the destination; message, a string shorter than BUFFER_SIZE
 * Output: the message is written to fd
 * Return: 0 on success, -1 if writing fails
 */
int display(int fd, const char *message)
{
    size_t length = strnlen(message, BUFFER_SIZE);

    while (length > 0) { /* Handle partial writes until the message is complete */
        ssize_t count = write(fd, message, length);

        if (count < 0 && errno == EINTR) { /* Retry an interrupted write */
            continue;
        }

        if (count <= 0) { /* Stop on failure or lack of progress */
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
 * Output: decimal digits are written to standard output
 * Return: 0 on success, -1 if writing fails
 */
int display_number(unsigned long long number)
{
    char digits[NUMBER_SIZE];
    size_t position = sizeof(digits) - 1;

    digits[position] = '\0';

    do { /* Generate at least one digit, including for zero */
        digits[--position] = (char)('0' + number % DECIMAL_BASE);
        number /= DECIMAL_BASE;
    } while (number > 0);

    return display(STDOUT_FILENO, digits + position);
}

/*
 * Display the prompt with the previous command's result and duration
 * Input: status, an encoded waitpid result or NO_STATUS;
 *        elapsed_ms, the measured duration in milliseconds
 * Output: the prompt is written to standard output
 * Return: 0 on success, -1 for an invalid status or a write failure
 */
int display_prompt(int status, unsigned long long elapsed_ms)
{
    const char *type;
    unsigned int value;

    if (status == NO_STATUS) { /* The first prompt has no previous result */
        return display(STDOUT_FILENO, "enseash % ");
    }

    if (WIFEXITED(status)) { /* Decode a normal termination */
        type = "exit:";
        value = (unsigned int)WEXITSTATUS(status);
    } else if (WIFSIGNALED(status)) { /* Decode termination caused by a signal */
        type = "sign:";
        value = (unsigned int)WTERMSIG(status);
    } else { /* Only terminated child processes are expected */
        return -1;
    }

    if (display(STDOUT_FILENO, "enseash [") < 0 ||
        display(STDOUT_FILENO, type) < 0 ||
        display_number(value) < 0 ||
        display(STDOUT_FILENO, "|") < 0 ||
        display_number(elapsed_ms) < 0 ||
        display(STDOUT_FILENO, "ms] % ") < 0) {
        /* Check every part of the prompt output */
        return -1;
    }

    return 0;
}

/*
 * Read one command line from standard input
 * Input: command, a BUFFER_SIZE character buffer
 * Output: command receives a null-terminated line
 * Return: 1 for a line, 0 for EOF without a command, -1 on error or overflow
 */
int read_command(char *command)
{
    size_t length = 0;
    char character;
    ssize_t count;

    while (1) { /* Read until a newline, EOF or an error */
        count = read(STDIN_FILENO, &character, 1);

        if (count < 0 && errno == EINTR) { /* Retry an interrupted read */
            continue;
        }

        if (count < 0) { /* Report other read failures */
            return -1;
        }

        if (count == 0 || character == '\n') { /* End the current line */
            break;
        }

        if (length == BUFFER_SIZE - 1) { /* Reserve the null terminator */
            return -1;
        }

        command[length++] = character;
    }

    command[length] = '\0';

    return count == 0 && length == 0 ? 0 : 1;
}

/*
 * Parse arguments and optional input and output redirections
 * Input: line, the command text; words, a BUFFER_SIZE buffer;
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

        if (*line == '<' || *line == '>') { /* Expect a filename after the operator */
            if (pending != '\0' ||
                (*line == '<' && parsed->input_file != NULL) ||
                (*line == '>' && parsed->output_file != NULL)) {
                /* Reject missing filenames and repeated redirections */
                return -1;
            }

            pending = *line++;
            continue;
        }

        char *word = words + used;

        while (*line != '\0' && *line != ' ' && *line != '\t' &&
               *line != '<' && *line != '>') {
            /* Copy one argument or filename into the storage buffer */
            if (used >= BUFFER_SIZE - 1) { /* Reserve its null terminator */
                return -1;
            }

            words[used++] = *line++;
        }

        words[used++] = '\0';

        if (pending == '<') { /* Keep the input filename outside the arguments */
            parsed->input_file = word;
        } else if (pending == '>') { /* Keep the output filename outside the arguments */
            parsed->output_file = word;
        } else { /* Pass ordinary words to the executed program */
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
                        parsed->output_file != NULL))) {
        /* Require a filename after each operator and a program to execute */
        return -1;
    }

    return count;
}

/*
 * Split a line into commands connected by pipes
 * Input: line, a writable string; commands, an array of MAX_COMMANDS entries
 * Output: each entry contains its own words, arguments and redirections
 * Return: the command count, 0 for an empty line, or -1 for invalid syntax
 */
int parse_pipeline(char *line, struct command commands[])
{
    int count = 0;
    char *part = line;

    while (1) { /* Parse each command between pipe operators */
        char *separator = part;

        while (*separator != '\0' && *separator != '|') {
            /* Locate the next pipe operator or the end of the line */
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
            if (count == 0 && !has_pipe) { /* Ignore a completely empty line */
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
    while (dup2(fd, target) < 0) { /* Retry interrupted duplication calls */
        if (errno != EINTR) { /* Other failures cannot be resolved by retrying */
            return -1;
        }
    }

    return 0;
}

/*
 * Redirect a standard stream to a file in a child process
 * Input: path, the filename; target, the stream; flags, the open options
 * Output: target refers to the file and the temporary descriptor is closed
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

    if (connect_stream(fd, target) < 0) {
        /* Release the temporary descriptor after a duplication failure */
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
    for (int i = 0; i < count; i++) {
        /* Release unused ends so readers can eventually receive EOF */
        close(pipes[i][PIPE_READ]);
        close(pipes[i][PIPE_WRITE]);
    }
}

/*
 * Stop and reap children if pipeline creation fails
 * Input: children, the owned child PIDs; count, their number
 * Output: existing children are terminated and their resources collected
 * Return: none; used only after a parent-side creation failure
 */
void cancel_children(const pid_t children[], int count)
{
    for (int i = 0; i < count; i++) {
        /* Stop only children already created for this pipeline */
        kill(children[i], SIGKILL);
    }

    for (int i = 0; i < count; i++) { /* Collect children to avoid zombies */
        while (waitpid(children[i], NULL, 0) < 0) {
            /* Retry waits interrupted by signals */
            if (errno != EINTR) { /* Stop if the child cannot be collected */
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
        signal(SIGPIPE, SIG_DFL) == SIG_ERR) {
        /* Restore normal command signal handling */
        _exit(EXIT_FAILURE);
    }

    if ((index > 0 &&
         connect_stream(pipes[index - 1][PIPE_READ], STDIN_FILENO) < 0) ||
        (index < count - 1 &&
         connect_stream(pipes[index][PIPE_WRITE], STDOUT_FILENO) < 0)) {
        /* Read from the preceding pipe and write to the following pipe */
        if (display(STDERR_FILENO, "Cannot connect pipe\n") < 0) {
            /* Keep setup errors outside the pipeline output */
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
        if (display(STDERR_FILENO, "Cannot redirect input or output\n") < 0) {
            /* Keep the diagnostic on standard error */
            _exit(EXIT_FAILURE);
        }

        _exit(EXIT_FAILURE);
    }

    execvp(command->arguments[0], command->arguments);

    if (display(STDERR_FILENO, "Cannot execute command\n") < 0) {
        /* execvp returns only on failure */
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

    if (clock_gettime(CLOCK_MONOTONIC, &start) < 0) {
        /* Start timing before creating pipes and processes */
        return -1;
    }

    for (int i = 0; i < count - 1; i++) {
        /* One pipe connects each adjacent pair of commands */
        if (pipe(pipes[i]) < 0) { /* Release pipes created before the failure */
            close_pipes(pipes, i);
            return -1;
        }
    }

    for (int i = 0; i < count; i++) {
        /* Start all stages before waiting to avoid a full-pipe deadlock */
        children[i] = fork();

        if (children[i] < 0) { /* Cancel an incomplete pipeline */
            close_pipes(pipes, count - 1);
            cancel_children(children, i);
            return -1;
        }

        if (children[i] == 0) { /* Only the new child executes this stage */
            run_child(&commands[i], i, count, pipes);
        }
    }

    close_pipes(pipes, count - 1);

    for (int i = 0; i < count; i++) { /* Collect every pipeline child */
        int child_status;
        pid_t result;

        do { /* Retry waits interrupted by signals */
            result = waitpid(children[i], &child_status, 0);
        } while (result < 0 && errno == EINTR);

        if (result < 0) { /* Continue collecting other children after a failure */
            failed = 1;
        } else if (i == count - 1) { /* Report the final command's status */
            *status = child_status;
        }
    }

    if (failed || clock_gettime(CLOCK_MONOTONIC, &end) < 0) {
        /* Require successful waiting and a final timestamp */
        return -1;
    }

    long long elapsed_ns =
        (long long)(end.tv_sec - start.tv_sec) * NS_PER_SECOND
        + end.tv_nsec - start.tv_nsec;

    *elapsed_ms = (unsigned long long)(elapsed_ns / NS_PER_MS);

    return 0;
}
