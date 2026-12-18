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
int display_number(unsigned int number)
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
 * Display the prompt with the previous command's termination result
 * Input: status, an encoded waitpid result or NO_STATUS
 * Output: the prompt is written to standard output
 * Return: 0 on success, -1 for an invalid status or a write failure
 */
int display_prompt(int status)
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
        display(STDOUT_FILENO, "] % ") < 0) {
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
 * Execute a simple command and collect its termination status
 * Input: command, the program name; status, a writable status pointer
 * Output: *status receives the encoded child termination result
 * Return: 0 if the child was collected, -1 on a fork or wait error
 */
int execute_command(const char *command, int *status)
{
    pid_t child = fork();

    if (child < 0) { /* Report failure to create a child process */
        return -1;
    }

    if (child == 0) { /* Execute the requested program in the child */
        if (signal(SIGINT, SIG_DFL) == SIG_ERR) {
            /* Allow Ctrl+C to terminate the child normally */
            _exit(EXIT_FAILURE);
        }

        execlp(command, command, (char *)NULL);

        if (display(STDERR_FILENO, "Cannot execute command\n") < 0) {
            /* This code is reached only if execlp failed */
            _exit(EXIT_FAILURE);
        }

        _exit(EXEC_ERROR);
    }

    while (waitpid(child, status, 0) < 0) {
        /* Wait for the child and collect its encoded termination status */
        if (errno != EINTR) { /* Retry only interrupted waits */
            return -1;
        }
    }

    return 0;
}
