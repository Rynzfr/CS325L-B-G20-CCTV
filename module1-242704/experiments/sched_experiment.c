/*
 * sched_experiment.c - M6 experiment for Camera Feeds (Member 1, Sarim).
 *
 * Compares two schedulers for frame jobs on one dispatcher:
 *   FCFS         frames are handled in arrival order, each one to the end
 *   Round Robin  each waiting frame gets a time slice of 4 ms in turn; an
 *                unfinished frame goes to the back of the queue
 *
 * Every camera sends 10 frames per second (one every 100 ms, with a random
 * start and +-5 ms jitter). Handling one frame takes 4..16 ms. For 1 to 8
 * cameras it simulates 10 seconds, 20 times with different random seeds, and
 * records the mean frame waiting time (finish - arrival - handling time).
 *
 *   b20_camera_sched [output.csv]     default: graphs/camera_fcfs_vs_rr.csv
 */
#include <stdio.h>
#include <stdlib.h>

#define MAX_JOBS  1000
#define RUNS      20
#define QUANTUM   4.0    /* Round Robin time slice, ms */

struct job {
    double arrival;      /* ms */
    double burst;        /* handling time, ms */
    double remaining;    /* Round Robin: time still needed */
};

static struct job jobs[MAX_JOBS];
static int njobs;

static double random01(void)
{
    return rand() / ((double)RAND_MAX + 1.0);
}

static int by_arrival(const void *a, const void *b)
{
    const struct job *x = a, *y = b;
    return (x->arrival > y->arrival) - (x->arrival < y->arrival);
}

/* 'cameras' cameras, 100 frames each (10 seconds at 10 frames per second). */
static void make_jobs(int cameras)
{
    njobs = 0;
    for (int cam = 0; cam < cameras; cam++) {
        double start = 100 * random01();
        for (int k = 0; k < 100; k++) {
            double arrival = start + 100 * k + (10 * random01() - 5);
            jobs[njobs].arrival = arrival < 0 ? 0 : arrival;
            jobs[njobs].burst = 4 + 12 * random01();          /* 4..16 ms */
            njobs++;
        }
    }
    qsort(jobs, njobs, sizeof jobs[0], by_arrival);
}

/* FCFS: run the frames in arrival order. Returns mean waiting time in ms. */
static double fcfs(void)
{
    double time = 0, total_wait = 0;
    for (int i = 0; i < njobs; i++) {
        if (time < jobs[i].arrival)
            time = jobs[i].arrival;                 /* idle until it arrives */
        total_wait += time - jobs[i].arrival;
        time += jobs[i].burst;
    }
    return total_wait / njobs;
}

/* Round Robin with a 4 ms time slice. Returns mean waiting time in ms. */
static double round_robin(void)
{
    static int queue[MAX_JOBS + 1];   /* circular ready queue of job numbers */
    int qhead = 0, qtail = 0, qcount = 0;
    int next = 0;                     /* next job that has not arrived yet */
    int finished = 0;
    double time = 0, total_wait = 0;

    for (int i = 0; i < njobs; i++)
        jobs[i].remaining = jobs[i].burst;

    while (finished < njobs) {
        /* every job that has arrived by now joins the back of the queue */
        while (next < njobs && jobs[next].arrival <= time) {
            queue[qtail] = next++;
            qtail = (qtail + 1) % (MAX_JOBS + 1);
            qcount++;
        }
        if (qcount == 0) {            /* nothing waiting: jump to next arrival */
            time = jobs[next].arrival;
            continue;
        }

        int j = queue[qhead];
        qhead = (qhead + 1) % (MAX_JOBS + 1);
        qcount--;

        double run = jobs[j].remaining < QUANTUM ? jobs[j].remaining : QUANTUM;
        time += run;
        jobs[j].remaining -= run;

        /* jobs that arrived during this slice go before the preempted one */
        while (next < njobs && jobs[next].arrival <= time) {
            queue[qtail] = next++;
            qtail = (qtail + 1) % (MAX_JOBS + 1);
            qcount++;
        }
        if (jobs[j].remaining > 0) {  /* not finished: back of the queue */
            queue[qtail] = j;
            qtail = (qtail + 1) % (MAX_JOBS + 1);
            qcount++;
        } else {
            total_wait += time - jobs[j].arrival - jobs[j].burst;
            finished++;
        }
    }
    return total_wait / njobs;
}

int main(int argc, char *argv[])
{
    const char *path = argc > 1 ? argv[1] : "graphs/camera_fcfs_vs_rr.csv";
    FILE *out = fopen(path, "w");
    if (out == NULL) {
        perror(path);
        return 1;
    }
    fprintf(out, "cameras,fcfs_mean_wait_ms,rr_mean_wait_ms\n");
    printf("%-10s %-16s %-16s\n", "cameras", "FCFS wait (ms)", "RR wait (ms)");

    for (int cameras = 1; cameras <= 8; cameras++) {
        double f = 0, r = 0;
        for (int run = 0; run < RUNS; run++) {
            srand(100 * cameras + run);   /* fixed seeds: same results every time */
            make_jobs(cameras);
            f += fcfs();
            r += round_robin();
        }
        f /= RUNS;
        r /= RUNS;
        fprintf(out, "%d,%.2f,%.2f\n", cameras, f, r);
        printf("%-10d %-16.2f %-16.2f\n", cameras, f, r);
    }
    fclose(out);
    printf("saved %s\n", path);
    return 0;
}
