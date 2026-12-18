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
 * Read one command line from standard input
 * Input: command, a BUFFER_SIZE character buffer
 * Output: command receives a null-terminated line
 * Return: 1 for a line, 0 for EOF without input, -1 on error or overflow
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
 * Execute a command without arguments in a child process
 * Input: command, the program name or executable path
 * Output: the program uses the inherited standard streams
 * Return: 0 after collecting the child, -1 if fork or waitpid fails
 */
int execute_command(const char *command)
{
    pid_t child = fork();

    if (child < 0) { /* Report failure to create a child process */
        return -1;
    }

    if (child == 0) { /* Replace only the child with the requested program */
        execlp(command, command, (char *)NULL);

        if (display(STDERR_FILENO, "Cannot execute command\n") < 0) {
            /* This code is reached only if execlp fails */
            _exit(EXIT_FAILURE);
        }

        _exit(EXEC_ERROR);
    }

    while (waitpid(child, NULL, 0) < 0) { /* Collect the child before accepting another command */
        if (errno != EINTR) { /* Retry only waits interrupted by a signal */
            return -1;
        }
    }

    return 0;
}
