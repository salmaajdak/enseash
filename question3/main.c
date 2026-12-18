#include "shell.h"

/*
 * Execute simple commands until exit or EOF
 * Input: commands entered through standard input
 * Output: welcome message, prompts, command results and goodbye message
 * Return: EXIT_SUCCESS on normal exit, EXIT_FAILURE on a shell error
 */
int main(void)
{
    char command[BUFFER_SIZE];

    if (display(STDOUT_FILENO,
                "Bienvenue dans le Shell ENSEA.\n"
                "Pour quitter, tapez 'exit'.\n") < 0) {
        /* Stop if the welcome message cannot be written */
        return EXIT_FAILURE;
    }

    while (1) { /* Repeat until the user enters exit or reaches EOF */
        if (display(STDOUT_FILENO, "enseash % ") < 0) {
            /* Stop if the prompt cannot be written */
            return EXIT_FAILURE;
        }

        int result = read_command(command);

        if (result < 0) { /* Reject unreadable or oversized command lines */
            if (display(STDERR_FILENO,
                        "Input error or command too long\n") < 0) {
                /* Stop if the error message cannot be written */
                return EXIT_FAILURE;
            }

            return EXIT_FAILURE;
        }

        if (result == 0) { /* Leave the loop when Ctrl+D produces EOF */
            break;
        }

        if (command[0] == '\0') { /* Ignore empty lines */
            continue;
        }

        if (strncmp(command, "exit", sizeof("exit")) == 0) {
            /* Match the complete exit command including its null terminator */
            break;
        }

        if (execute_command(command) < 0) {
            /* Report failures to create or wait for the child process */
            if (display(STDERR_FILENO, "Process error\n") < 0) {
                /* Stop if the error message cannot be written */
                return EXIT_FAILURE;
            }

            return EXIT_FAILURE;
        }
    }

    if (display(STDOUT_FILENO, "Bye bye...\n") < 0) {
        /* Check the goodbye message before returning success */
        return EXIT_FAILURE;
    }

    return EXIT_SUCCESS;
}
