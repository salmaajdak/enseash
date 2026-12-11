#include <unistd.h>
#include <sys/wait.h>
#include <string.h>
#include <errno.h>
#include <stdlib.h>

#define BUFFER_SIZE 1024
#define EXEC_ERROR 127

int display(int fd, const char *message)
{
    size_t length = strnlen(message, BUFFER_SIZE);

    while (length > 0) {
        ssize_t count = write(fd, message, length); // Write the remaining characters.

        if (count < 0 && errno == EINTR)
            continue;
        if (count <= 0)
            return -1;

        message += count;
        length -= (size_t)count;
    }

    return 0;
}

int read_command(char *command)
{
    size_t length = 0;
    char character;
    ssize_t count;

    while (1) {
        count = read(STDIN_FILENO, &character, 1); // Read one character.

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

    command[length] = '\0'; // Mark the end of the string.
    return count == 0 && length == 0 ? 0 : 1;
}

int execute_command(const char *command)
{
    pid_t child = fork(); // Create a child process.

    if (child < 0)
        return -1;

    if (child == 0) {
        execlp(command, command, (char *)NULL); // Execute the command in the child.

        if (display(STDERR_FILENO, "Cannot execute command\n") < 0)
            _exit(EXIT_FAILURE);

        _exit(EXEC_ERROR); // Reached only if execution failed.
    }

    while (waitpid(child, NULL, 0) < 0) { // Wait for the child to finish.
        if (errno != EINTR)
            return -1;
    }

    return 0;
}

int main(void)
{
    char command[BUFFER_SIZE];

    if (display(STDOUT_FILENO,
                "Bienvenue dans le Shell ENSEA.\n"
                "Pour quitter, tapez 'exit'.\n") < 0)
        return EXIT_FAILURE;

    while (1) {
        if (display(STDOUT_FILENO, "enseash % ") < 0)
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
            break; // Stop on Ctrl+D or exit.

        if (command[0] == '\0')
            continue; // Ignore empty lines.

        if (execute_command(command) < 0) {
            if (display(STDERR_FILENO, "Process error\n") < 0)
                return EXIT_FAILURE;

            return EXIT_FAILURE;
        }
    }

    if (display(STDOUT_FILENO, "Bye bye...\n") < 0)
        return EXIT_FAILURE;

    return EXIT_SUCCESS;
}
