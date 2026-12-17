/*
 * sched_experiment.c - M6 experiment for the Motion Detector (Member 2, Reyan).
 *
 * Compares two non-preemptive schedulers for motion detection jobs:
 *   SJF       the waiting job with the shortest analysis time runs next
 *   Priority  the waiting job with the highest priority runs next
 *             (camera 0 = priority 1 = highest, camera 2 = priority 3)
 *
 * For each job arrival rate it simulates 2000 jobs, 5 times with different
 * random seeds, and records the mean waiting time (start - arrival).
 * Jobs: exponential gaps between arrivals, analysis time 5..45 ms,
 * random camera 0..2. Output: CSV file (rate, SJF ms, Priority ms).
 *
 *   b20_motion_sched [output.csv]     default: graphs/motion_sjf_vs_priority.csv
 */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>

#define JOBS  2000
#define RUNS  5

struct job {
    double arrival;   /* ms */
    double burst;     /* analysis time, ms */
    int priority;     /* 1 = highest */
    int done;
};

static struct job jobs[JOBS];

static double random01(void)
{
    return (rand() + 0.5) / ((double)RAND_MAX + 1.0);
}

/* Make JOBS jobs that arrive at 'rate' jobs per second on average. */
static void make_jobs(double rate)
{
    double time = 0;
    for (int i = 0; i < JOBS; i++) {
        time += -log(random01()) * 1000.0 / rate;   /* exponential gap, ms */
        jobs[i].arrival = time;
        jobs[i].burst = 5 + 40 * random01();        /* 5..45 ms */
        jobs[i].priority = 1 + rand() % 3;          /* camera 0..2 */
    }
}

/* Is job a a better choice than job b? */
static int better(int a, int b, int use_sjf)
{
    if (use_sjf) {
        if (jobs[a].burst != jobs[b].burst)
            return jobs[a].burst < jobs[b].burst;
    } else {
        if (jobs[a].priority != jobs[b].priority)
            return jobs[a].priority < jobs[b].priority;
    }
    return jobs[a].arrival < jobs[b].arrival;       /* tie: first come first */
}

/* Run the jobs on one dispatcher; return the mean waiting time in ms. */
static double simulate(int use_sjf)
{
    for (int i = 0; i < JOBS; i++)
        jobs[i].done = 0;

    double time = 0, total_wait = 0;
    int finished = 0;
    while (finished < JOBS) {
        int pick = -1;
        for (int i = 0; i < JOBS && jobs[i].arrival <= time; i++)
            if (!jobs[i].done && (pick < 0 || better(i, pick, use_sjf)))
                pick = i;

        if (pick < 0) {                 /* nothing waiting: jump to next arrival */
            for (int i = 0; i < JOBS; i++)
                if (!jobs[i].done) {
                    time = jobs[i].arrival;
                    break;
                }
            continue;
        }
        total_wait += time - jobs[pick].arrival;
        time += jobs[pick].burst;       /* non-preemptive: run to the end */
        jobs[pick].done = 1;
        finished++;
    }
    return total_wait / JOBS;
}

int main(int argc, char *argv[])
{
    const char *path = argc > 1 ? argv[1] : "graphs/motion_sjf_vs_priority.csv";
    FILE *out = fopen(path, "w");
    if (out == NULL) {
        perror(path);
        return 1;
    }
    fprintf(out, "arrival_rate_per_s,sjf_mean_wait_ms,priority_mean_wait_ms\n");
    printf("%-22s %-18s %-18s\n", "arrival rate (jobs/s)", "SJF wait (ms)", "Priority wait (ms)");

    for (int rate = 5; rate <= 35; rate += 5) {
        double sjf = 0, prio = 0;
        for (int run = 0; run < RUNS; run++) {
            srand(1000 * rate + run);   /* fixed seeds: same results every time */
            make_jobs(rate);
            sjf += simulate(1);
            prio += simulate(0);
        }
        sjf /= RUNS;
        prio /= RUNS;
        fprintf(out, "%d,%.2f,%.2f\n", rate, sjf, prio);
        printf("%-22d %-18.2f %-18.2f\n", rate, sjf, prio);
    }
    fclose(out);
    printf("saved %s\n", path);
    return 0;
}
