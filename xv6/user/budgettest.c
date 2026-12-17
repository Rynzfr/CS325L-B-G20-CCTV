// budgettest: user test for setmotionbudget (syscall 24, Member 2, Reyan).
//
// The kernel counts a process's timer ticks in usertrap(). When a process
// uses more ticks than its budget, the kernel kills it (forced exit).
#include "kernel/types.h"
#include "user/user.h"

// Keep the CPU busy for about 'n' timer ticks, mostly in user mode.
static void
spin(int n)
{
  int start = uptime();
  while (uptime() - start < n) {
    for (volatile int i = 0; i < 100000; i++)
      ;
  }
}

// Fork a child that sets 'budget' and then spins for 'work' ticks.
// Returns the child's exit status as seen by wait().
static int
run_child(int budget, int work)
{
  int pid = fork();
  if (pid < 0) {
    printf("budgettest: fork failed\n");
    exit(1);
  }
  if (pid == 0) {
    setmotionbudget(budget);
    spin(work);
    exit(0);                 // only reached if the budget was enough
  }
  int status;
  wait(&status);
  return status;
}

int
main(void)
{
  int failed = 0;

  printf("test 1: negative budget is rejected\n");
  if (setmotionbudget(-1) == -1) {
    printf("  setmotionbudget(-1) = -1  PASS\n");
  } else {
    printf("  FAIL\n");
    failed++;
  }

  printf("test 2: child with budget 5 ticks spins for 50 ticks\n");
  int status = run_child(5, 50);
  if (status == -1) {
    printf("  child was killed, exit status %d  PASS (forced exit)\n", status);
  } else {
    printf("  child exit status %d  FAIL\n", status);
    failed++;
  }

  printf("test 3: child with budget 100 ticks spins for 5 ticks\n");
  status = run_child(100, 5);
  if (status == 0) {
    printf("  child finished, exit status %d  PASS\n", status);
  } else {
    printf("  child exit status %d  FAIL\n", status);
    failed++;
  }

  if (failed == 0)
    printf("budgettest: all tests passed\n");
  else
    printf("budgettest: %d test(s) failed\n", failed);
  exit(failed);
}
