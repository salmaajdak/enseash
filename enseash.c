#include <unistd.h>
#include <sys/wait.h>
#include <errno.h>

#define BUFFER_SIZE 1024

int main(void)
{
    const char welcome[] =
        "Bienvenue dans le Shell ENSEA.\n"
        "Pour quitter, tapez 'exit'.\n";
    const char prompt[] = "enseash % ";
    const char error[] = "Impossible d'executer la commande.\n";
    char command[BUFFER_SIZE];

    write(STDOUT_FILENO, welcome, sizeof(welcome) - 1);

    while (1) {
        write(STDOUT_FILENO, prompt, sizeof(prompt) - 1);

        ssize_t length = read(STDIN_FILENO, command,
                              sizeof(command) - 1);
        if (length == 0)
            break;
        if (length < 0) {
            if (errno == EINTR)
                continue;
            return 1;
        }

        command[length] = '\0';
        if (command[length - 1] == '\n')
            command[length - 1] = '\0';
        if (command[0] == '\0')
            continue;

        pid_t child = fork();

        if (child == 0) {
            execlp(command, command, (char *)NULL);
            write(STDERR_FILENO, error, sizeof(error) - 1);
            _exit(127);
        }
        if (child < 0) {
            write(STDERR_FILENO, "fork failed\n",
                  sizeof("fork failed\n") - 1);
            continue;
        }

        while (waitpid(child, NULL, 0) < 0) {
            if (errno != EINTR)
                break;
        }
    }

    return 0;
}
