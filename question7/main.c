#include "shell.h"

/*
 * Execute commands with arguments and file redirections
 * Input: command lines entered through standard input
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
        /* Stop if the welcome message cannot be written */
        return EXIT_FAILURE;
    }

    while (1) { /* Repeat the read, parse and execute cycle */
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
            /* Handle standalone exit in the parent shell */
            break;
        }

        if (execute_command(&parsed, &status, &elapsed_ms) < 0) {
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
