/*
 * motion_worker.c - Motion Detector worker process (Member 2, Reyan).
 *
 * The dashboard starts this program with fork + exec.
 *   stdin  (fd 0) = command pipe from the controller
 *   fd 3          = result pipe to the controller
 *
 * It reads frames from the frames FIFO and detects motion by frame
 * differencing: the share of pixels that changed since the previous
 * frame of the same camera. Each motion frame is sent as an event to
 * the archive worker through the events FIFO.
 *
 * Threads:
 *   reader thread     (1 MiB stack) reads frames from the FIFO into a queue
 *   dispatcher thread takes frames from the queue and analyses them
 * The queue is bounded: semaphore 'slots' counts free places, semaphore
 * 'items' counts waiting frames, and a mutex protects head/tail/count.
 *
 * Signals (the handlers only set flags):
 *   SIGUSR1  command lines are waiting on stdin, e.g. "THRESHOLD 3.5"
 *   SIGURG   emergency broadcast to the worker group (killpg): a line
 *            "MODE EMERGENCY" or "MODE NORMAL" is waiting on stdin
 *   SIGINT   shut down cleanly
 * Only the reader thread receives these signals, so its blocking
 * open()/read() returns EINTR and it can check the stop flag at once.
 */
#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <semaphore.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>
#include "common.h"

#define MAX_CAMERAS  8
#define QUEUE_SIZE   16           /* the detection queue holds at most 16 frames */
#define END_OF_INPUT 0xFFFFFFFFu  /* camera_id of the frame that means "stop" */
#define READ_COMMANDS 0xFFFFFFFEu /* camera_id of the frame that means "read stdin" */
#define PIXEL_CHANGE 25    /* a pixel "changed" if it moved by more than this */

static float threshold = 2.0f;         /* motion if more than this % of pixels changed */
static float normal_threshold = 2.0f;  /* the threshold set by the GUI */
static int emergency = 0;              /* emergency mode: threshold is halved */

static uint8_t previous[MAX_CAMERAS][B20_FRAME_PIXELS];
static int has_previous[MAX_CAMERAS];
static int in_motion[MAX_CAMERAS];
static uint32_t event_of[MAX_CAMERAS];   /* current event ID per camera */
static uint32_t next_event_id = 1;

static int events_fd = -1;      /* write end of the events FIFO, -1 = not open */
static int events_sent = 0;

/* ---- Bounded detection queue shared by the two threads ---- */
static struct b20_frame queue[QUEUE_SIZE];
static int head = 0, tail = 0, count = 0, max_depth = 0;
static sem_t slots;   /* free places in the queue */
static sem_t items;   /* frames waiting in the queue */
static pthread_mutex_t queue_lock = PTHREAD_MUTEX_INITIALIZER;

static int frames_read = 0;      /* only the reader thread changes this */
static int frames_analysed = 0;  /* only the dispatcher thread changes this */

/* ---- Signal flags (atomic: set in a handler, read by other threads) ---- */
static atomic_int stop_requested = 0;
static atomic_int commands_waiting = 0;

static void on_sigint(int sig)
{
    (void)sig;
    atomic_store(&stop_requested, 1);
}

/* SIGUSR1 and SIGURG: a command line is waiting on stdin. */
static void on_command_signal(int sig)
{
    (void)sig;
    atomic_store(&commands_waiting, 1);
}

/* The signals that are routed to the reader thread. */
static void worker_signals(sigset_t *set)
{
    sigemptyset(set);
    sigaddset(set, SIGINT);
    sigaddset(set, B20_SIG_THRESHOLD);
    sigaddset(set, B20_SIG_EMERGENCY);
}

static uint64_t now_ms(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000 + ts.tv_nsec / 1000000;
}

static void check_commands(void);

/* Read exactly 'size' bytes. Returns 1 on success, 0 on end of file. */
static int read_full(int fd, void *buf, size_t size)
{
    size_t done = 0;
    while (done < size) {
        ssize_t n = read(fd, (char *)buf + done, size - done);
        if (n == 0)
            return 0;
        if (n < 0) {
            if (errno == EINTR && !stop_requested) {
                check_commands();       /* SIGUSR1/SIGURG arrived: keep reading */
                continue;
            }
            return 0;                   /* error, or SIGINT: stop reading */
        }
        done += n;
    }
    return 1;
}

/* sem_wait() that tries again when a signal interrupts it (EINTR). */
static void wait_sem(sem_t *sem)
{
    while (sem_wait(sem) != 0 && errno == EINTR)
        ;
}

/* Producer side: wait for a free place, then add the frame. */
static void queue_push(const struct b20_frame *frame)
{
    wait_sem(&slots);
    pthread_mutex_lock(&queue_lock);
    queue[tail] = *frame;
    tail = (tail + 1) % QUEUE_SIZE;
    count++;
    if (count > max_depth)
        max_depth = count;
    pthread_mutex_unlock(&queue_lock);
    sem_post(&items);
}

/* Consumer side: wait for a frame, then take it out. */
static void queue_pop(struct b20_frame *frame)
{
    wait_sem(&items);
    pthread_mutex_lock(&queue_lock);
    *frame = queue[head];
    head = (head + 1) % QUEUE_SIZE;
    count--;
    pthread_mutex_unlock(&queue_lock);
    sem_post(&slots);
}

/* Reader side of SIGUSR1/SIGURG: ask the dispatcher to read the commands. */
static void check_commands(void)
{
    if (atomic_exchange(&commands_waiting, 0)) {
        struct b20_frame marker;
        memset(&marker, 0, sizeof marker);
        marker.camera_id = READ_COMMANDS;
        queue_push(&marker);
    }
}

/* Send one motion event to the archive worker, if it is running. */
static void send_event(const struct b20_frame *frame, uint32_t event_id, float score)
{
    if (events_fd < 0) {
        /* O_NONBLOCK: fail at once (ENXIO) when no archive is reading, instead of waiting */
        events_fd = open(B20_EVENTS_FIFO, O_WRONLY | O_NONBLOCK);
        if (events_fd < 0)
            return;                         /* archive not running: skip this event */
        fcntl(events_fd, F_SETFL, 0);       /* normal (blocking) writes from now on */
    }

    struct b20_event event;
    event.camera_id = frame->camera_id;
    event.event_id = event_id;
    event.frame_id = frame->frame_id;
    event.score = score;
    event.timestamp_ms = frame->timestamp_ms;
    memcpy(event.pixels, frame->pixels, B20_FRAME_PIXELS);

    if (write(events_fd, &event, sizeof event) != sizeof event) {
        close(events_fd);                   /* archive has gone (EPIPE): try again later */
        events_fd = -1;
        return;
    }
    events_sent++;
}

/* Read every command line waiting on stdin (stdin is non-blocking). */
static void read_commands(void)
{
    char line[B20_LINE_MAX];
    float value;
    while (fgets(line, sizeof line, stdin) != NULL) {
        if (sscanf(line, "THRESHOLD %f", &value) == 1) {
            normal_threshold = value;
            threshold = emergency ? normal_threshold / 2 : normal_threshold;
            dprintf(B20_RESULT_FD, "THRESHOLD now %.1f\n", threshold);
        } else if (strncmp(line, "MODE EMERGENCY", 14) == 0) {
            emergency = 1;                        /* extra feature: lower the threshold */
            threshold = normal_threshold / 2;
            dprintf(B20_RESULT_FD, "ACK EMERGENCY threshold %.1f\n", threshold);
        } else if (strncmp(line, "MODE NORMAL", 11) == 0) {
            emergency = 0;
            threshold = normal_threshold;
            dprintf(B20_RESULT_FD, "ACK NORMAL threshold %.1f\n", threshold);
        }
    }
    clearerr(stdin); /* no more lines for now */
}

/* Percentage of pixels that changed between two frames. */
static float motion_score(const uint8_t *a, const uint8_t *b)
{
    int changed = 0;
    for (int i = 0; i < B20_FRAME_PIXELS; i++)
        if (abs(a[i] - b[i]) > PIXEL_CHANGE)
            changed++;
    return 100.0f * changed / B20_FRAME_PIXELS;
}

static void analyse(const struct b20_frame *frame)
{
    uint32_t cam = frame->camera_id;
    if (cam >= MAX_CAMERAS)
        return;

    if (has_previous[cam]) {
        float score = motion_score(previous[cam], frame->pixels);
        if (score > threshold) {
            if (!in_motion[cam]) {            /* motion starts: new event */
                in_motion[cam] = 1;
                event_of[cam] = next_event_id++;
            }
            uint64_t latency = now_ms() - frame->timestamp_ms;
            dprintf(B20_RESULT_FD, "ALERT %u %u %.1f %llu\n", event_of[cam], cam,
                    score, (unsigned long long)latency);
            send_event(frame, event_of[cam], score);
        } else {
            in_motion[cam] = 0;               /* still frame ends the event */
        }
    }
    memcpy(previous[cam], frame->pixels, B20_FRAME_PIXELS);
    has_previous[cam] = 1;
}

/* Reader thread: FIFO -> queue. Runs on a 1 MiB stack. */
static void *reader_thread(void *arg)
{
    (void)arg;
    sigset_t set;
    worker_signals(&set);
    pthread_sigmask(SIG_UNBLOCK, &set, NULL); /* this thread receives the signals */

    int fd;
    for (;;) {
        fd = open(B20_FRAMES_FIFO, O_RDONLY); /* blocks until a camera opens */
        if (fd >= 0 || errno != EINTR || stop_requested)
            break;
        check_commands();                     /* a signal interrupted open() */
    }

    if (fd < 0) {
        if (!stop_requested)
            dprintf(B20_RESULT_FD, "ERR open %s\n", strerror(errno));
    } else {
        struct b20_frame frame;
        while (!stop_requested && read_full(fd, &frame, sizeof frame)) {
            queue_push(&frame);
            frames_read++;
            check_commands();
        }
        close(fd);  /* end of file: the camera closed the FIFO */
    }

    struct b20_frame end;
    memset(&end, 0, sizeof end);
    end.camera_id = END_OF_INPUT;  /* tells the dispatcher to stop */
    queue_push(&end);
    return NULL;
}

/* Analysis dispatcher thread: queue -> motion detection. */
static void *dispatcher_thread(void *arg)
{
    (void)arg;
    struct b20_frame frame;
    for (;;) {
        queue_pop(&frame);
        if (frame.camera_id == END_OF_INPUT)
            break;
        if (frame.camera_id == READ_COMMANDS) {   /* marker from the reader */
            read_commands();
            continue;
        }
        analyse(&frame);
        frames_analysed++;
    }
    return NULL;
}

int main(void)
{
    /* Install the handlers before telling the controller we are ready. */
    struct sigaction sa;
    memset(&sa, 0, sizeof sa);
    sigemptyset(&sa.sa_mask);
    sa.sa_flags = 0;                 /* no SA_RESTART: blocking calls return EINTR */
    sa.sa_handler = on_sigint;
    sigaction(SIGINT, &sa, NULL);
    sa.sa_handler = on_command_signal;
    sigaction(B20_SIG_THRESHOLD, &sa, NULL);
    sigaction(B20_SIG_EMERGENCY, &sa, NULL);
    signal(SIGPIPE, SIG_IGN);        /* a closed events FIFO gives EPIPE, not death */

    fcntl(STDIN_FILENO, F_SETFL, O_NONBLOCK); /* read_commands() never waits */
    dprintf(B20_RESULT_FD, "READY %d\n", getpid());

    if ((mkfifo(B20_FRAMES_FIFO, 0666) < 0 && errno != EEXIST) ||
        (mkfifo(B20_EVENTS_FIFO, 0666) < 0 && errno != EEXIST)) {
        dprintf(B20_RESULT_FD, "ERR mkfifo %s\n", strerror(errno));
        return 1;
    }

    sem_init(&slots, 0, QUEUE_SIZE);  /* all places free at the start */
    sem_init(&items, 0, 0);           /* no frames waiting at the start */

    /* Block the signals here; new threads inherit this, and only the
       reader thread unblocks them again. */
    sigset_t set;
    worker_signals(&set);
    pthread_sigmask(SIG_BLOCK, &set, NULL);

    /* The reader thread gets a 1 MiB stack, set through thread attributes. */
    pthread_attr_t attr;
    pthread_attr_init(&attr);
    pthread_attr_setstacksize(&attr, B20_READER_STACK);

    pthread_t reader, dispatcher;
    if (pthread_create(&reader, &attr, reader_thread, NULL) != 0 ||
        pthread_create(&dispatcher, NULL, dispatcher_thread, NULL) != 0) {
        dprintf(B20_RESULT_FD, "ERR pthread_create\n");
        return 1;
    }
    pthread_attr_destroy(&attr);

    pthread_join(reader, NULL);
    pthread_join(dispatcher, NULL);

    if (events_fd >= 0)
        close(events_fd);
    sem_destroy(&slots);
    sem_destroy(&items);
    dprintf(B20_RESULT_FD, "STOPPED%s read %d frames, analysed %d, %d events sent, max queue depth %d/%d\n",
            stop_requested ? " by SIGINT," : "", frames_read, frames_analysed,
            events_sent, max_depth, QUEUE_SIZE);
    return 0;
}
