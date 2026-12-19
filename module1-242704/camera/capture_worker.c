/*
 * capture_worker.c - Camera Feeds worker process (Member 1, Sarim).
 *
 * The dashboard starts this program with fork + exec:
 *   b20_capture_worker <number of cameras>
 *   stdin  (fd 0) = command pipe from the controller
 *   fd 3          = result pipe to the controller
 */
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include "common.h"

int main(int argc, char *argv[])
{
    int cameras = argc > 1 ? atoi(argv[1]) : 3;

    /* Tell the controller we are running. */
    dprintf(B20_RESULT_FD, "READY %d with %d cameras\n", getpid(), cameras);

    /* Wait for commands until the controller closes the command pipe. */
    char line[B20_LINE_MAX];
    while (fgets(line, sizeof line, stdin) != NULL) {
        /* commands are added in later steps */
    }

    dprintf(B20_RESULT_FD, "STOPPED\n");
    return 0;
}
