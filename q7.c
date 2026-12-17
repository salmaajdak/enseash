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

/* Store program arguments separately from redirection filenames. */
struct command {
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

    while (length > 0) { /* Handle partial writes until the message is complete. */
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

    do { /* Generate at least one digit, including for zero. */
        digits[--position] = (char)('0' + number % DECIMAL_BASE);
        number /= DECIMAL_BASE;
    } while (number > 0);

    return display(STDOUT_FILENO, digits + position);
}

/*
 * Display the prompt with the previous command's result and duration.
 * Input: status, an encoded waitpid result or NO_STATUS;
 *        elapsed_ms, the command duration in milliseconds.
 * Output: the prompt is written to standard output.
 * Return: 0 on success, -1 for an invalid status or a write failure.
 */
int display_prompt(int status, unsigned long long elapsed_ms)
{
    const char *type;
    unsigned int value;

    if (status == NO_STATUS) { /* The first prompt has no previous result. */
        return display(STDOUT_FILENO, "enseash % ");
    }

    if (WIFEXITED(status)) { /* Decode a normal termination. */
        type = "exit:";
        value = (unsigned int)WEXITSTATUS(status);
    } else if (WIFSIGNALED(status)) { /* Decode a termination caused by a signal. */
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
        display(STDOUT_FILENO, "ms] % ") < 0) { /* Check every part of the output */
        return -1;
    }

    return 0;
}

/*
 * Read one command line
 * Input: standard input; command, a BUFFER_SIZE character buffer
 * Output: command receives a null-terminated line
 * Return: 1 for a line, 0 for EOF without a command
 *         -1 for a read error or an oversized command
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

        if (length == BUFFER_SIZE - 1) { /* Reserve space for the null terminator */
            return -1;
        }

        command[length++] = character;
    }

    command[length] = '\0';

    return count == 0 && length == 0 ? 0 : 1;
}

/*
 * Parse arguments and optional < and > redirections
 * Input: line, the command text; words, a BUFFER_SIZE character buffer
 *        parsed, the command structure to fill
 * Output: words stores the strings referenced by parsed
 * Return: the argument count, or -1 for invalid syntax or too many argument
 * Quotes, escapes, append mode and repeated redirections are not supported
 */
int parse_command(const char *line, char *words, struct command *parsed)
{
    int count = 0;
    char pending = '\0';
    size_t used = 0;

    parsed->input_file = NULL;
    parsed->output_file = NULL;

    while (*line != '\0') { /* Read words and redirection operators in order */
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

        if (pending == '<') { /* Keep the input filename outside the argument list */
            parsed->input_file = word;
        } else if (pending == '>') { /* Keep the output filename outside the argument list */
            parsed->output_file = word;
        } else { /* Pass ordinary words to the executed program */
            if (count == MAX_ARGS - 1) { /* Reserve the last pointer for NULL */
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
 * Connect a standard stream to a file in the child process
 * Input: path, the filename; target, STDIN_FILENO or STDOUT_FILENO;
 *        flags, the access mode and optional creation flags
 * Output: target refers to the file; the temporary descriptor is closed
 * Return: 0 on success, -1 if open, dup2 or close fails
 */
int redirect_stream(const char *path, int target, int flags)
{
    int fd = open(path, flags, OUTPUT_MODE);

    if (fd < 0) { /* Opening can fail because of permissions or a missing file */
        return -1;
    }

    if (fd == target) { /* The file already uses the required descriptor */
        return 0;
    }

    while (dup2(fd, target) < 0) { /* Replace the stream and retry interrupted calls */
        if (errno != EINTR) { /* Release the temporary descriptor on failure */
            close(fd);
            return -1;
        }
    }

    return close(fd);
}

/*
 * Execute a command with redirections and measure its duration
 * Input: parsed, the arguments and optional redirection filenames
 * Output: *status receives the encoded child termination status;
 *         *elapsed_ms receives the duration including fork and waitpid
 * Return: 0 if waiting and timing succeeded, -1 on a parent-side error
 *         Command failures are reported through *status
 */
int execute_command(const struct command *parsed, int *status,
                    unsigned long long *elapsed_ms)
{
    struct timespec start, end;

    if (clock_gettime(CLOCK_MONOTONIC, &start) < 0) {
        /* Use a clock unaffected by system clock adjustments */
        return -1;
    }

    pid_t child = fork();

    if (child < 0) { /* Report failure to create a child process */
        return -1;
    }

    if (child == 0) { /* Prepare and execute the command in the child only */
        if (signal(SIGINT, SIG_DFL) == SIG_ERR) {
            /* Allow Ctrl+C to terminate the executed command */
            _exit(EXIT_FAILURE);
        }

        if ((parsed->input_file != NULL &&
             redirect_stream(parsed->input_file, STDIN_FILENO, O_RDONLY) < 0) ||
            (parsed->output_file != NULL &&
             redirect_stream(parsed->output_file, STDOUT_FILENO,
                             O_WRONLY | O_CREAT | O_TRUNC) < 0)) {
            /* Change child streams while preserving the parent shell streams */
            if (display(STDERR_FILENO,
                        "Cannot redirect input or output\n") < 0) {
                /* Report errors through the unchanged standard error stream */
                _exit(EXIT_FAILURE);
            }

            _exit(EXIT_FAILURE);
        }

        execvp(parsed->arguments[0], parsed->arguments);

        if (display(STDERR_FILENO, "Cannot execute command\n") < 0) {
            /* This code is reached only if execvp failed */
            _exit(EXIT_FAILURE);
        }

        _exit(EXEC_ERROR);
    }

    while (waitpid(child, status, 0) < 0) { /* Wait for the command to terminate */
        if (errno != EINTR) { /* Retry only when a signal interrupted the wait */
            return -1;
        }
    }

    if (clock_gettime(CLOCK_MONOTONIC, &end) < 0) {
        /* Record the finishing time after the child has terminated */
        return -1;
    }

    long long elapsed_ns =
        (long long)(end.tv_sec - start.tv_sec) * NS_PER_SECOND
        + end.tv_nsec - start.tv_nsec;

    *elapsed_ms = (unsigned long long)(elapsed_ns / NS_PER_MS);

    return 0;
}

/*
 * Run the shell until exit or the end of standard input
 * Input: commands from standard input; no function parameters
 * Output: welcome message, prompts, command results and goodbye message
 * Return: EXIT_SUCCESS on normal exit, EXIT_FAILURE on a shell error
 */
int main(void)
{
    char command[BUFFER_SIZE];
    char words[BUFFER_SIZE];
    struct command parsed;
    int status = NO_STATUS;
    unsigned long long elapsed_ms = 0;

    if (signal(SIGINT, SIG_IGN) == SIG_ERR) {
        /* Keep the parent shell alive when Ctrl+C is pressed */
        return EXIT_FAILURE;
    }

    if (display(STDOUT_FILENO,
                "Bienvenue dans le Shell ENSEA.\n"
                "Pour quitter, tapez 'exit'.\n") < 0) {
        /* Stop if the welcome message cannot be displayed */
        return EXIT_FAILURE;
    }

    while (1) { /* Repeat the read-execute cycle until exit or EOF */
        if (display_prompt(status, elapsed_ms) < 0) {
            /* Stop if the prompt cannot be displayed */
            return EXIT_FAILURE;
        }

        int result = read_command(command);

        if (result < 0) { /* Reject unreadable or oversized command lines */
            if (display(STDERR_FILENO,
                        "Input error or command too long\n") < 0) {
                /* Check error reporting before leaving the shell */
                return EXIT_FAILURE;
            }

            return EXIT_FAILURE;
        }

        if (result == 0) { /* Leave the shell when standard input reaches EOF */
            break;
        }

        int argument_count = parse_command(command, words, &parsed);

        if (argument_count < 0) {
            /* Reject invalid redirections and oversized argument lists */
            if (display(STDERR_FILENO,
                        "Invalid redirection or too many arguments\n") < 0) {
                /* Stop if the error message cannot be written */
                return EXIT_FAILURE;
            }

            continue;
        }

        if (argument_count == 0) { /* Ignore empty lines and whitespace */
            continue;
        }

        if (argument_count == 1 && parsed.input_file == NULL &&
            parsed.output_file == NULL &&
            strncmp(parsed.arguments[0], "exit", sizeof("exit")) == 0) {
            /* Handle standalone exit directly in the parent shell */
            break;
        }

        if (execute_command(&parsed, &status, &elapsed_ms) < 0) {
            /* Report parent-side execution or timing failures */
            if (display(STDERR_FILENO, "Execution or timing error\n") < 0) {
                /* Stop if reporting the failure also fails */
                return EXIT_FAILURE;
            }

            return EXIT_FAILURE;
        }
    }

    if (display(STDOUT_FILENO, "Bye bye...\n") < 0) {
        /* Check the final output before returning success */
        return EXIT_FAILURE;
    }

    return EXIT_SUCCESS;
}
