#include "shell.h"

/*
 * Run the shell with arguments, redirections, pipes and background jobs
 * Input: command lines on standard input; no function parameters
 * Output: prompts, job identifiers, completion messages and command output
 * Return: EXIT_SUCCESS on exit or EOF, EXIT_FAILURE on a shell error
 */
int main(void)
{
    struct shell shell = {.next_id = 1, .status = NO_STATUS};
    struct command commands[MAX_COMMANDS];
    char line[BUFFER_SIZE];
    char original[BUFFER_SIZE];

    if (signal(SIGINT, SIG_IGN) == SIG_ERR) {
        /* Keep terminal Ctrl+C from terminating the shell */
        return EXIT_FAILURE;
    }

    if (display(STDOUT_FILENO,
                "Bienvenue dans le Shell ENSEA.\n"
                "Pour quitter, tapez 'exit'.\n") < 0) {
        /* Check welcome output */
        return EXIT_FAILURE;
    }

    while (1) { /* Read and launch one command line at a time */
        if (check_jobs(&shell) < 0 || show_prompt(&shell) < 0) {
            /* Announce completed jobs before prompting */
            return EXIT_FAILURE;
        }

        int result = read_command(line, &shell);

        if (result < 0) {
            /* Report input failures without executing a partial line */
            display(STDERR_FILENO, "Input or background monitoring error\n");
            return EXIT_FAILURE;
        }

        if (result == 0) { /* Exit on EOF without waiting for background jobs */
            break;
        }

        size_t length = strnlen(line, BUFFER_SIZE);

        for (size_t i = 0; i <= length; i++) {
            /* Save the original text before parsers modify it */
            original[i] = line[i];
        }

        int background = parse_background(line);
        int count = background < 0 ? -1 : parse_pipeline(line, commands);

        if (count < 0 || (background && count == 0)) {
            /* Reject invalid operators, redirections and empty jobs */
            if (display(STDERR_FILENO,
                        "Invalid command or too many arguments/stages\n") < 0) {
                /* Check diagnostic output */
                return EXIT_FAILURE;
            }

            continue;
        }

        if (count == 0) { /* Ignore empty lines */
            continue;
        }

        if (!background && count == 1 && commands[0].arguments[1] == NULL &&
            commands[0].input_file == NULL && commands[0].output_file == NULL &&
            strncmp(commands[0].arguments[0], "exit", sizeof("exit")) == 0) {
            /* Handle standalone exit in the parent */
            break;
        }

        struct job foreground = {0};
        struct job *job = &foreground;

        if (background) { /* Reserve a free entry before starting children */
            job = NULL;

            for (int i = 0; i < MAX_JOBS; i++) {
                /* Find the first reusable background job slot */
                if (!shell.jobs[i].active) {
                    /* Reuse entries only after their children were collected */
                    job = &shell.jobs[i];
                    break;
                }
            }

            if (job == NULL) { /* Refuse jobs when the bounded table is full */
                if (display(STDERR_FILENO, "Too many background jobs\n") < 0) {
                    /* Check diagnostic output */
                    return EXIT_FAILURE;
                }

                continue;
            }
        }

        if (start_pipeline(commands, count, background, job) < 0) {
            /* Stop if creating the pipeline fails */
            display(STDERR_FILENO, "Cannot start pipeline\n");
            return EXIT_FAILURE;
        }

        if (background) { /* Register the job and return to the prompt */
            job->id = shell.next_id++;

            for (size_t i = 0; i <= length; i++) {
                /* Keep the text after the next input overwrites its buffer */
                job->text[i] = original[i];
            }

            if (display(STDOUT_FILENO, "[") < 0 ||
                display_number(job->id) < 0 ||
                display(STDOUT_FILENO, "] ") < 0 ||
                display_number((unsigned long long)
                               job->children[count - 1]) < 0 ||
                display(STDOUT_FILENO, "\n") < 0) {
                /* Show the job number and final stage PID */
                return EXIT_FAILURE;
            }
        } else { /* Wait for foreground commands while monitoring other jobs */
            if (wait_foreground(&shell, job) < 0) {
                /* Report wait or notification failures */
                return EXIT_FAILURE;
            }
        }
    }

    if (display(STDOUT_FILENO, "Bye bye...\n") < 0) {
        /* Leave running background jobs detached when the shell exits */
        return EXIT_FAILURE;
    }

    return EXIT_SUCCESS;
}
