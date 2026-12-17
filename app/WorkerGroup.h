#ifndef WORKERGROUP_H
#define WORKERGROUP_H

#include <sys/types.h>

// Extra feature (emergency mode): the dedicated process group of all
// workers. The first worker started creates the group (the camera worker,
// which is started first); every later worker joins it. 0 = no group yet.
// The dashboard sends one killpg(workerGroup, SIGURG) to reach them all.
inline pid_t workerGroup = 0;

#endif // WORKERGROUP_H
