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
 * Display the previous command's termination result and duration
 * Input: status, an encoded child termination result or NO_STATUS;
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
 *        pipes, the array of pipes; background, whether to detach input
 * Output: the child connects its streams and replaces itself with the program
 * Return: never; a setup failure exits with failure, an exec failure with 127
 */
void run_child(const struct command *command, int index, int count,
               int pipes[][PIPE_ENDS], int background)
{
    if (background && setpgid(0, 0) < 0) {
        /* Protect background commands from terminal Ctrl+C */
        _exit(EXIT_FAILURE);
    }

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

    if (clock_gettime(CLOCK_MONOTONIC, &job->start) < 0) {
        /* Record launch time before creating children */
        return -1;
    }

    for (int i = 0; i < count - 1; i++) { /* Connect each adjacent pair of commands */
        if (pipe(pipes[i]) < 0) {
            /* Release previously created pipes on failure */
            close_pipes(pipes, i);
            return -1;
        }
    }

    for (int i = 0; i < count; i++) {
        /* Start all commands before waiting for any of them */
        job->children[i] = fork();

        if (job->children[i] < 0) { /* Cancel an incomplete pipeline */
            close_pipes(pipes, count - 1);
            cancel_children(job->children, i);
            return -1;
        }

        if (job->children[i] == 0) { /* Execute this stage in its child */
            run_child(&commands[i], i, count, pipes, background);
        }
    }

    close_pipes(pipes, count - 1);
    job->active = 1;

    return 0;
}

/*
 * Collect terminated children of a job without blocking
 * Input: job, a running foreground or background pipeline
 * Output: child states, remaining count, wall duration and accumulated CPU time
 * Return: 0 on success, -1 if waiting or reading the clock fails
 */
int collect_job(struct job *job)
{
    for (int i = 0; i < job->count; i++) {
        /* Examine every child that has not been collected yet */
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

        if (i == job->count - 1) {
            /* Preserve the final stage's status even if it ends first */
            job->status = status;
        }
    }

    if (job->remaining == 0) {
        /* Stop wall timing as soon as completion is detected */
        struct timespec end;

        if (clock_gettime(CLOCK_MONOTONIC, &end) < 0) {
            /* Require a valid finishing timestamp */
            return -1;
        }

        long long ns =
            (long long)(end.tv_sec - job->start.tv_sec) * NS_PER_SECOND
            + end.tv_nsec - job->start.tv_nsec;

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

    if (count > 0) { /* Advertise running background jobs */
        if (display(STDOUT_FILENO, "enseash [") < 0 ||
            display_number((unsigned int)count) < 0 ||
            display(STDOUT_FILENO, "&] % ") < 0) {
            /* Check each part of the prompt */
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

    for (int i = 0; i < MAX_JOBS; i++) { /* Poll active background entries */
        struct job *job = &shell->jobs[i];

        if (!job->active) { /* Empty entries have no children to inspect */
            continue;
        }

        if (collect_job(job) < 0) { /* Propagate wait and timing errors */
            return -1;
        }

        if (job->remaining != 0) {
            /* A pipeline finishes only after all its children end */
            continue;
        }

        if (display(STDOUT_FILENO, "\n[") < 0 ||
            display_number(job->id) < 0 ||
            display(STDOUT_FILENO, "]+ Ended: ") < 0 ||
            display(STDOUT_FILENO, job->text) < 0 ||
            display(STDOUT_FILENO, "\nCPU: ") < 0 ||
            display_number(job->cpu_us / US_PER_MS) < 0 ||
            display(STDOUT_FILENO, "ms\n") < 0) {
            /* Display wait4 CPU usage separately from elapsed wall time */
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

    while (1) { /* Alternate input polling with nonblocking job collection */
        int completed = check_jobs(shell);

        if (completed < 0) { /* Report wait or notification failures */
            return -1;
        }

        if (completed > 0) { /* Redraw the prompt after a notification */
            if (show_prompt(shell) < 0 ||
                display(STDOUT_FILENO, line) < 0) {
                /* Restore any characters already read */
                return -1;
            }
        }

        struct pollfd input = {STDIN_FILENO, POLLIN, 0};
        int delay = active_jobs(shell) > 0 ? POLL_DELAY_MS : -1;
        int ready = poll(&input, 1, delay);

        if (ready < 0 && errno == EINTR) { /* Retry interrupted polling */
            continue;
        }

        if (ready < 0 || (input.revents & (POLLERR | POLLNVAL))) {
            /* Reject input descriptor errors */
            return -1;
        }

        if (ready == 0) { /* Check jobs again when the interval expires */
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

        if (count == 0 || character == '\n') {
            /* Return a complete line or EOF */
            return count == 0 && length == 0 ? 0 : 1;
        }

        if (length == BUFFER_SIZE - 1) { /* Reserve the null terminator */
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

    while (length > 0 &&
           (line[length - 1] == ' ' || line[length - 1] == '\t')) {
        /* Ignore trailing whitespace */
        line[--length] = '\0';
    }

    int background = length > 0 && line[length - 1] == '&';

    if (background) { /* Remove the operator before parsing commands */
        line[--length] = '\0';
    }

    for (size_t i = 0; i < length; i++) {
        /* Accept only one ampersand at the end of the line */
        if (line[i] == '&') { /* Reject command lists and the && operator */
            return -1;
        }
    }

    return background;
}

/*
 * Wait for a foreground pipeline while collecting background jobs
 * Input: shell, the background table; job, the foreground job
 * Output: prompt result and duration become those of the foreground pipeline
 * Return: 0 on success, -1 on a wait or notification error
 */
int wait_foreground(struct shell *shell, struct job *job)
{
    while (job->remaining > 0) { /* Monitor all children until completion */
        if (collect_job(job) < 0 || check_jobs(shell) < 0) {
            /* Collect foreground and background children independently */
            return -1;
        }

        if (job->remaining > 0) { /* Yield CPU between monitoring attempts */
            if (poll(NULL, 0, POLL_DELAY_MS) < 0 && errno != EINTR) {
                /* Reject unexpected timer errors */
                return -1;
            }
        }
    }

    shell->status = job->status;
    shell->elapsed_ms = job->elapsed_ms;
    job->active = 0;

    return 0;
}
