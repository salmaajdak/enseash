#include <unistd.h>

int main(void)
{
    const char welcome[] =
        "Bienvenue dans le Shell ENSEA.\n"
        "Pour quitter, tapez 'exit'.\n";
    const char prompt[] = "enseash % ";

    write(STDOUT_FILENO, welcome, sizeof(welcome) - 1);
    write(STDOUT_FILENO, prompt, sizeof(prompt) - 1);

    return 0;
}
