// frameprtest: user test for setframeprio (syscall 23, Member 1, Sarim).
//
// Four normal tasks start first and keep every CPU busy. Then two tasks
// tagged with priority 3 start. The scheduler must prefer the tagged tasks,
// so they finish first even though they started last.
#include "kernel/types.h"
#include "user/user.h"

#define NORMAL 4
#define TAGGED 2
#define WORK   300000000

// The same amount of CPU work for every task.
static void
work(void)
{
  for (volatile int i = 0; i < WORK; i++)
    ;
}

// Fork one task; when its work is done it writes its name into the pipe.
static void
start_task(int fd, char name)
{
  int pid = fork();
  if (pid < 0) {
    printf("frameprtest: fork failed\n");
    exit(1);
  }
  if (pid == 0) {
    work();
    write(fd, &name, 1);
    exit(0);
  }
}

int
main(void)
{
  int failed = 0;

  printf("test 1: priority is bounded to 0..3\n");
  if (setframeprio(4) == -1 && setframeprio(-1) == -1 && setframeprio(2) == 0) {
    printf("  setframeprio(4) = -1, setframeprio(-1) = -1, setframeprio(2) = 0  PASS\n");
  } else {
    printf("  FAIL\n");
    failed++;
  }
  setframeprio(0);

  printf("test 2: %d normal tasks (N) start first, then %d tagged tasks (T, priority 3)\n",
         NORMAL, TAGGED);
  int fds[2];
  pipe(fds);
  for (int i = 0; i < NORMAL; i++)
    start_task(fds[1], 'N');
  pause(2);                       // let the normal tasks take all the CPUs
  setframeprio(3);                // children inherit the tag from the parent
  for (int i = 0; i < TAGGED; i++)
    start_task(fds[1], 'T');
  setframeprio(0);
  close(fds[1]);

  char order[NORMAL + TAGGED + 1];
  int n = 0;
  char c;
  while (n < NORMAL + TAGGED && read(fds[0], &c, 1) == 1)
    order[n++] = c;
  order[n] = 0;
  for (int i = 0; i < NORMAL + TAGGED; i++)
    wait(0);

  printf("  finish order: %s\n", order);
  if (order[0] == 'T' && order[1] == 'T') {
    printf("  tagged tasks finished first  PASS\n");
  } else {
    printf("  FAIL\n");
    failed++;
  }

  if (failed == 0)
    printf("frameprtest: all tests passed\n");
  else
    printf("frameprtest: %d test(s) failed\n", failed);
  exit(failed);
}
