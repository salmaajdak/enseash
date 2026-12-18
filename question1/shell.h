#ifndef Q1_SHELL_H
#define Q1_SHELL_H

#define _POSIX_C_SOURCE 200809L

#include <unistd.h>
#include <string.h>
#include <errno.h>
#include <stdlib.h>

#define BUFFER_SIZE 1024

/* Declare the function implemented in shell.c */
int display(int fd, const char *message);

#endif
