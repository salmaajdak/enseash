#include "shell.h"

/*
 * Display the welcome message and first prompt
 * Input: no parameters
 * Output: welcome message and prompt on standard output
 * Return: EXIT_SUCCESS on success, EXIT_FAILURE if writing fails
 */
int main(void)
{
    const char welcome[] =
        "Bienvenue dans le Shell ENSEA.\n"
        "Pour quitter, tapez 'exit'.\n";

    if (display(STDOUT_FILENO, welcome) < 0) {
        /* Stop if the welcome message cannot be written */
        return EXIT_FAILURE;
    }

    if (display(STDOUT_FILENO, "enseash % ") < 0) {
        /* Stop if the first prompt cannot be written */
        return EXIT_FAILURE;
    }

    return EXIT_SUCCESS;
}
