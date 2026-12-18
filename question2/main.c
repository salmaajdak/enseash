#include "shell.h"

/*
 * Read and execute simple commands in a loop
 * Input: commands entered through standard input
 * Output: welcome message, prompts and command results
 * Return: EXIT_SUCCESS on EOF, EXIT_FAILURE on a shell error
 */
int main(void)
{
    char command[BUFFER_SIZE];

    if (display(STDOUT_FILENO,
                "Bienvenue dans le Shell ENSEA.\n") < 0) {
        /* Stop if the welcome message cannot be written */
        return EXIT_FAILURE;
    }

    while (1) { /* Repeat the read-execute cycle until EOF */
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

        if (result == 0) { /* Leave the loop when standard input reaches EOF */
            break;
        }

        if (command[0] == '\0') { /* Ignore empty lines */
            continue;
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

    return EXIT_SUCCESS;
}

