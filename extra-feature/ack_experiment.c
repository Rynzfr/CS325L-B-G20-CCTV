/*
 * ack_experiment.c - extra feature experiment (emergency mode), both members.
 *
 * Question: how long does it take until every worker has acknowledged an
 * emergency broadcast, for 1..8 workers, when the dashboard
 *   (a) sends SIGURG to each worker separately with kill(), or
 *   (b) sends SIGURG once to the whole worker group with killpg()?
 *
 * The workers are small child processes in one dedicated process group (the
 * first child creates it, the others join, like the real workers). Each one
 * answers SIGURG by writing one byte into a pipe. The parent measures the time
 * from sending the signal(s) until it has read one byte from every worker.
 * Each point is the mean of 1000 rounds. Output: a CSV file.
 *
 *   b20_ack_experiment [output.csv]   default: graphs/emergency_ack_time.csv
 */
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#define MAX_WORKERS 8
#define ROUNDS      1000

static volatile sig_atomic_t got_signal = 0;

static void on_sigurg(int sig)
{
    (void)sig;
    got_signal = 1;   /* the handler only sets a flag */
}

static double now_ms(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return ts.tv_sec * 1000.0 + ts.tv_nsec / 1000000.0;
}

/* Worker: say "ready", then acknowledge every SIGURG with one byte. */
static void worker(int ack_fd)
{
    struct sigaction sa;
    memset(&sa, 0, sizeof sa);
    sa.sa_handler = on_sigurg;
    sigemptyset(&sa.sa_mask);
    sigaction(SIGURG, &sa, NULL);

    /* Keep SIGURG blocked except inside sigsuspend(), so no signal can
       arrive between checking the flag and going to sleep. */
    sigset_t block, wait_mask;
    sigemptyset(&block);
    sigaddset(&block, SIGURG);
    sigprocmask(SIG_BLOCK, &block, &wait_mask);

    write(ack_fd, "r", 1);              /* ready */
    for (;;) {
        while (!got_signal)
            sigsuspend(&wait_mask);     /* sleep until a signal arrives */
        got_signal = 0;
        write(ack_fd, "a", 1);          /* acknowledge */
    }
}

/* Read exactly n bytes from fd. */
static void read_bytes(int fd, int n)
{
    char buf[MAX_WORKERS];
    while (n > 0) {
        ssize_t got = read(fd, buf, n);
        if (got <= 0) {
            perror("read");
            exit(1);
        }
        n -= got;
    }
}

int main(int argc, char *argv[])
{
    const char *path = argc > 1 ? argv[1] : "graphs/emergency_ack_time.csv";
    FILE *out = fopen(path, "w");
    if (out == NULL) {
        perror(path);
        return 1;
    }
    fprintf(out, "workers,kill_each_ms,killpg_ms\n");
    printf("%-9s %-22s %-18s\n", "workers", "kill() each (ms)", "killpg() (ms)");

    for (int n = 1; n <= MAX_WORKERS; n++) {
        int fds[2];
        pipe(fds);
        pid_t pids[MAX_WORKERS];
        pid_t group = 0;

        for (int i = 0; i < n; i++) {
            pids[i] = fork();
            if (pids[i] == 0) {
                close(fds[0]);
                setpgid(0, group);              /* first creates, others join */
                worker(fds[1]);
            }
            setpgid(pids[i], group == 0 ? pids[i] : group);
            if (group == 0)
                group = pids[i];
        }
        read_bytes(fds[0], n);                  /* wait until all are ready */

        double total_each = 0, total_group = 0;
        for (int round = 0; round < ROUNDS; round++) {
            double start = now_ms();
            for (int i = 0; i < n; i++)         /* (a) one kill() per worker */
                kill(pids[i], SIGURG);
            read_bytes(fds[0], n);
            total_each += now_ms() - start;

            start = now_ms();
            killpg(group, SIGURG);              /* (b) one killpg() for all */
            read_bytes(fds[0], n);
            total_group += now_ms() - start;
        }

        killpg(group, SIGKILL);                 /* end the workers and reap them */
        for (int i = 0; i < n; i++)
            waitpid(pids[i], NULL, 0);
        close(fds[0]);
        close(fds[1]);

        fprintf(out, "%d,%.4f,%.4f\n", n, total_each / ROUNDS, total_group / ROUNDS);
        printf("%-9d %-22.4f %-18.4f\n", n, total_each / ROUNDS, total_group / ROUNDS);
    }
    fclose(out);
    printf("saved %s\n", path);
    return 0;
}
