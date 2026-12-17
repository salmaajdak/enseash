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

        if (count < 0 && errno == EINTR) { /* Retry an interrupted write */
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

    do { /* Build digits backwards; execute once even for zero */
        digits[--position] = (char)('0' + number % DECIMAL_BASE);
        number /= DECIMAL_BASE;
    } while (number > 0);

    return display(STDOUT_FILENO, digits + position);
}

/*
 * Display the previous command's result and duration
 * Input: status, the encoded waitpid result or NO_STATUS;
 *        elapsed_ms, the duration in milliseconds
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

    if (WIFEXITED(status)) { /* Decode a normal termination, including failure codes */
        type = "exit:";
        value = (unsigned int)WEXITSTATUS(status);
    } else if (WIFSIGNALED(status)) { /* Decode termination caused by a signal */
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
        display(STDOUT_FILENO, "ms] % ") < 0) { /* Check every part of the prompt */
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

    while (1) { /* Read until a newline, EOF or an error */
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

        if (length == BUFFER_SIZE - 1) { /* Reserve space for the final null character */
            return -1;
        }

        command[length++] = character;
    }

    command[length] = '\0';
    return count == 0 && length == 0 ? 0 : 1;
}

/*
 * Split a command on spaces and tabs, without interpreting quotes
 * Input: command, a writable line; arguments, an array of MAX_ARGS pointers
 * Output: separators in command become null characters;
 *         arguments points to each word and ends with NULL
 * Return: the word count, including the program name, or -1 if too many
 */
int parse_command(char *command, char *arguments[])
{
    int count = 0;
    char *cursor = command;

    while (*cursor != '\0') { /* Find each word until the end of the line */
        while (*cursor == ' ' || *cursor == '\t') { /* Skip consecutive separators */
            *cursor = '\0';
            cursor++;
        }

        if (*cursor == '\0') { /* A line may end with spaces or tabs */
            break;
        }

        if (count == MAX_ARGS - 1) { /* Reserve the last pointer for NULL */
            return -1;
        }

        arguments[count++] = cursor;

        while (*cursor != '\0' &&
               *cursor != ' ' && *cursor != '\t') { /* Find the end of this word */
            cursor++;
        }
    }

    arguments[count] = NULL;
    return count;
}

/*
 * Execute a program with its arguments and measure its duration
 * Input: arguments, a NULL-terminated array whose first word is the program
 * Output: *status receives the encoded child termination status;
 *         *elapsed_ms receives the duration including fork and waitpid
 * Return: 0 if waiting and timing succeeded, -1 on a parent-side error
 *         A nonzero child exit code is reported through *status
 */
int execute_command(char *const arguments[], int *status,
                    unsigned long long *elapsed_ms)
{
    struct timespec start, end;

    if (clock_gettime(CLOCK_MONOTONIC, &start) < 0) { /* Use a clock unaffected by system clock jumps */
        return -1;
    }

    pid_t child = fork();

    if (child < 0) { /* Report failure to create the child process */
        return -1;
    }

    if (child == 0) { /* Only the child replaces itself with the requested program */
        if (signal(SIGINT, SIG_DFL) == SIG_ERR) { /* Restore Ctrl+C handling before execution */
            _exit(EXIT_FAILURE);
        }

        execvp(arguments[0], arguments);

        if (display(STDERR_FILENO, "Cannot execute command\n") < 0) { /* Reached only if execvp failed */
            _exit(EXIT_FAILURE);
        }

        _exit(EXEC_ERROR);
    }

    while (waitpid(child, status, 0) < 0) { /* Wait for the child; retry interrupted waits */
        if (errno != EINTR) { /* Other wait errors cannot be handled by retrying */
            return -1;
        }
    }

    if (clock_gettime(CLOCK_MONOTONIC, &end) < 0) { /* Measure the end after child termination */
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
    char *arguments[MAX_ARGS];
    int status = NO_STATUS;
    unsigned long long elapsed_ms = 0;

    if (signal(SIGINT, SIG_IGN) == SIG_ERR) { /* Keep the parent shell alive after Ctrl+C */
        return EXIT_FAILURE;
    }

    if (display(STDOUT_FILENO,
                "Bienvenue dans le Shell ENSEA.\n"
                "Pour quitter, tapez 'exit'.\n") < 0) { /* Check the welcome message output */
        return EXIT_FAILURE;
    }

    while (1) { /* Repeat the read-execute cycle until the user leaves */
        if (display_prompt(status, elapsed_ms) < 0) { /* Stop if displaying the prompt fails */
            return EXIT_FAILURE;
        }

        int result = read_command(command);

        if (result < 0) { /* Reject unreadable or oversized commands */
            if (display(STDERR_FILENO,
                        "Input error or command too long\n") < 0) { /* Check error reporting */
                return EXIT_FAILURE;
            }

            return EXIT_FAILURE;
        }

        if (result == 0) { /* Leave at the end of standard input */
            break;
        }

        int argument_count = parse_command(command, arguments);

        if (argument_count < 0) { /* Reject oversized argument lists without executing them */
            if (display(STDERR_FILENO, "Too many arguments\n") < 0) { /* Check error reporting */
                return EXIT_FAILURE;
            }

            continue;
        }

        if (argument_count == 0) { /* Ignore empty lines and lines containing only separators */
            continue;
        }

        if (argument_count == 1 &&
            strncmp(arguments[0], "exit", sizeof("exit")) == 0) { /* Handle exit in the parent shell */
            break;
        }

        if (execute_command(arguments, &status, &elapsed_ms) < 0) { /* Report execution or timing failures */
            if (display(STDERR_FILENO, "Execution or timing error\n") < 0) { /* Check error reporting */
                return EXIT_FAILURE;
            }

            return EXIT_FAILURE;
        }
    }

    if (display(STDOUT_FILENO, "Bye bye...\n") < 0) { /* Check the final output before returning success */
        return EXIT_FAILURE;
    }

    return EXIT_SUCCESS;
}
