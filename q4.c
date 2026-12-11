#include <unistd.h>
#include <sys/wait.h>
#include <string.h>
#include <errno.h>
#include <stdlib.h>
#include <signal.h>

#define BUFFER_SIZE 1024
#define NUMBER_SIZE 16
#define DECIMAL_BASE 10
#define EXEC_ERROR 127
#define NO_STATUS -1

int display(int fd, const char *message)
{
    size_t length = strnlen(message, BUFFER_SIZE);

    while (length > 0) {
        ssize_t count = write(fd, message, length);

        if (count < 0 && errno == EINTR)
            continue;
        if (count <= 0)
            return -1;

        message += count; // Handle partial writes
        length -= (size_t)count;
    }

    return 0;
}

int display_number(unsigned int number)
{
    char digits[NUMBER_SIZE];
    size_t position = sizeof(digits) - 1;
    digits[position] = '\0';

    do {
        digits[--position] = (char)('0' + number % DECIMAL_BASE);
        number /= DECIMAL_BASE; // Convert the number without printf
    } while (number > 0);

    return display(STDOUT_FILENO, digits + position);
}

int display_prompt(int status)
{
    if (status == NO_STATUS)
        return display(STDOUT_FILENO, "enseash % ");

    const char *type;
    unsigned int value;

    if (WIFEXITED(status)) {
        type = "exit:";
        value = (unsigned int)WEXITSTATUS(status);
    } else if (WIFSIGNALED(status)) {
        type = "sign:";
        value = (unsigned int)WTERMSIG(status);
    } else {
        return -1;
    }

    if (display(STDOUT_FILENO, "enseash [") < 0 ||
        display(STDOUT_FILENO, type) < 0 ||
        display_number(value) < 0 ||
        display(STDOUT_FILENO, "] % ") < 0)
        return -1;

    return 0;
}

int read_command(char *command)
{
    size_t length = 0;
    char character;
    ssize_t count;

    while (1) {
        count = read(STDIN_FILENO, &character, 1);

        if (count < 0 && errno == EINTR)
            continue;
        if (count < 0)
            return -1;
        if (count == 0 || character == '\n')
            break;
        if (length == BUFFER_SIZE - 1)
            return -1;

        command[length++] = character;
    }

    command[length] = '\0';
    return count == 0 && length == 0 ? 0 : 1; // Distinguish EOF from an empty line
}

int execute_command(const char *command, int *status)
{
    pid_t child = fork();

    if (child < 0)
        return -1;

    if (child == 0) {
        if (signal(SIGINT, SIG_DFL) == SIG_ERR) // Let Ctrl C stop the child
            _exit(EXIT_FAILURE);

        execlp(command, command, (char *)NULL);

        if (display(STDERR_FILENO, "Cannot execute command\n") < 0)
            _exit(EXIT_FAILURE);

        _exit(EXEC_ERROR);
    }

    while (waitpid(child, status, 0) < 0) { // Collect the child's termination status
        if (errno != EINTR)
            return -1;
    }

    return 0;
}

int main(void)
{
    char command[BUFFER_SIZE];
    int status = NO_STATUS;

    if (signal(SIGINT, SIG_IGN) == SIG_ERR) // Keep the shell alive after Ctr C
        return EXIT_FAILURE;

    if (display(STDOUT_FILENO,
                "Bienvenue dans le Shell ENSEA.\n"
                "Pour quitter, tapez 'exit'.\n") < 0)
        return EXIT_FAILURE;

    while (1) {
        if (display_prompt(status) < 0)
            return EXIT_FAILURE;

        int result = read_command(command);

        if (result < 0) {
            if (display(STDERR_FILENO,
                        "Input error or command too long\n") < 0)
                return EXIT_FAILURE;

            return EXIT_FAILURE;
        }

        if (result == 0 ||
            strncmp(command, "exit", sizeof("exit")) == 0)
            break;

        if (command[0] == '\0')
            continue;

        if (execute_command(command, &status) < 0) {
            if (display(STDERR_FILENO, "Process error\n") < 0)
                return EXIT_FAILURE;

            return EXIT_FAILURE;
        }
    }

    if (display(STDOUT_FILENO, "Bye bye...\n") < 0)
        return EXIT_FAILURE;

    return EXIT_SUCCESS;
}
