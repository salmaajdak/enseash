#include "shell.h"

/*
 * Execute commands connected by pipes until exit or EOF
 * Input: command lines entered through standard input
 * Output: prompts, command results, diagnostics and the goodbye message
 * Return: EXIT_SUCCESS on normal exit, EXIT_FAILURE on a shell error
 */
int main(void)
{
    char line[BUFFER_SIZE];
    struct command commands[MAX_COMMANDS];
    int status = NO_STATUS;
    unsigned long long elapsed_ms = 0;

    if (signal(SIGINT, SIG_IGN) == SIG_ERR) {
        /* Keep the parent shell alive when Ctrl+C is pressed */
        return EXIT_FAILURE;
    }

    if (display(STDOUT_FILENO,
                "Bienvenue dans le Shell ENSEA.\n"
                "Pour quitter, tapez 'exit'.\n") < 0) {
        /* Verify the initial output */
        return EXIT_FAILURE;
    }

    while (1) { /* Repeat the read, parse and execute cycle */
        if (display_prompt(status, elapsed_ms) < 0) {
            /* Stop if the prompt cannot be written */
            return EXIT_FAILURE;
        }

        int result = read_command(line);

        if (result < 0) { /* Reject unreadable or oversized command lines */
            if (display(STDERR_FILENO,
                        "Input error or command too long\n") < 0) {
                /* Check diagnostic output */
                return EXIT_FAILURE;
            }

            return EXIT_FAILURE;
        }

        if (result == 0) { /* Leave at the end of standard input */
            break;
        }

        int count = parse_pipeline(line, commands);

        if (count < 0) {
            /* Reject empty stages, invalid redirections and excessive arguments */
            if (display(STDERR_FILENO,
                        "Invalid command or too many arguments/stages\n") < 0) {
                /* Check diagnostic output */
                return EXIT_FAILURE;
            }

            continue;
        }

        if (count == 0) { /* Ignore empty lines and whitespace */
            continue;
        }

        if (count == 1 && commands[0].arguments[1] == NULL &&
            commands[0].input_file == NULL && commands[0].output_file == NULL &&
            strncmp(commands[0].arguments[0], "exit", sizeof("exit")) == 0) {
            /* Handle standalone exit directly in the parent shell */
            break;
        }

        if (execute_pipeline(commands, count, &status, &elapsed_ms) < 0) {
            /* Stop on parent-side execution or timing failures */
            if (display(STDERR_FILENO, "Execution or timing error\n") < 0) {
                /* Check diagnostic output */
                return EXIT_FAILURE;
            }

            return EXIT_FAILURE;
        }
    }

    if (display(STDOUT_FILENO, "Bye bye...\n") < 0) {
        /* Check the final output */
        return EXIT_FAILURE;
    }

    return EXIT_SUCCESS;
}
