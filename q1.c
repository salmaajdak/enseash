#include <unistd.h>
#include <string.h>
#include <errno.h>
#include <stdlib.h>

#define BUFFER_SIZE 1024

int display(int fd, const char *message)
{
    size_t length = strnlen(message, BUFFER_SIZE);

    while (length > 0) {
        ssize_t count = write(fd, message, length); // Write the remaining characters

        if (count < 0 && errno == EINTR)
            continue; // Retry if a signal interrupted write
        if (count <= 0)
            return -1;

        message += count; // Continue after a partial write
        length -= (size_t)count;
    }

    return 0;
}

int main(void)
{
    const char welcome[] =
        "Bienvenue dans le Shell ENSEA.\n"
        "Pour quitter, tapez 'exit'.\n";

    if (display(STDOUT_FILENO, welcome) < 0) // Display the welcome message
        return EXIT_FAILURE;

    if (display(STDOUT_FILENO, "enseash % ") < 0) // Display the first prompt
        return EXIT_FAILURE;

    return EXIT_SUCCESS;
}
