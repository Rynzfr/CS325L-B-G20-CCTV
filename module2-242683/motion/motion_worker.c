/*
 * motion_worker.c - Motion Detector worker process (Member 2, Reyan).
 *
 * The dashboard starts this program with fork + exec.
 *   stdin  (fd 0) = command pipe from the controller
 *   fd 3          = result pipe to the controller
 */
#include <stdio.h>
#include <unistd.h>
#include "common.h"
int main(void)
{
    /* Tell the controller we are running. */
    dprintf(B20_RESULT_FD, "READY %d\n", getpid());

    /* Wait for commands until the controller closes the command pipe. */
    char line[B20_LINE_MAX];
    while (fgets(line, sizeof line, stdin) != NULL) {
        /* commands are added in later steps */
    }

    dprintf(B20_RESULT_FD, "STOPPED\n");
    return 0;
}
