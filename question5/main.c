#include "shell.h"

/*
 * Execute commands and display their termination result and duration
 * Input: commands entered through standard input
 * Output: welcome message, prompts, command results and goodbye message
 * Return: EXIT_SUCCESS on normal exit, EXIT_FAILURE on a shell error
 */
int main(void)
{
    char command[BUFFER_SIZE];
    int status = NO_STATUS;
    unsigned long long elapsed_ms = 0;

    if (signal(SIGINT, SIG_IGN) == SIG_ERR) {
        /* Keep the parent shell alive when Ctrl+C is pressed */
        return EXIT_FAILURE;
    }

    if (display(STDOUT_FILENO,
                "Bienvenue dans le Shell ENSEA.\n"
                "Pour quitter, tapez 'exit'.\n") < 0) {
        /* Stop if the welcome message cannot be written */
        return EXIT_FAILURE;
    }

    while (1) { /* Repeat until exit or the end of standard input */
        if (display_prompt(status, elapsed_ms) < 0) {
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

        if (result == 0) { /* Leave the loop when standard input reaches EOF */
            break;
        }

        if (command[0] == '\0') { /* Ignore empty lines */
            continue;
        }

        if (strncmp(command, "exit", sizeof("exit")) == 0) {
            /* Handle the complete exit command in the parent */
            break;
        }

        if (execute_command(command, &status, &elapsed_ms) < 0) {
            /* Report parent-side execution or timing failures */
            if (display(STDERR_FILENO, "Execution or timing error\n") < 0) {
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
