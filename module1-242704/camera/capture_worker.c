/*
 * capture_worker.c - Camera Feeds worker process (Member 1, Sarim).
 *
 * The dashboard starts this program with fork + exec:
 *   b20_capture_worker <number of cameras>
 *   stdin  (fd 0) = command pipe from the controller
 *   fd 3          = result pipe to the controller
 *
 * It simulates the cameras: every camera makes FPS frames per second of
 * 64 x 48 grey pixels with a white square that moves for 2 seconds and then
 * stays still for 2 seconds. Each frame is written as one struct b20_frame
 * into the frames FIFO, where the motion worker reads it.
 *
 * Threads:
 *   capture reader thread (1 MiB stack) makes the camera frames and puts
 *                         them into the frame queue
 *   dispatcher thread     takes frames from the queue, sends them to the
 *                         frames FIFO and sends previews to the GUI
 *   status thread         reads the archive's "clip saved" messages from
 *                         the status FIFO
 *   main thread           reports FPS and queue depth once a second, and
 *                         handles the signals
 * The frame queue is bounded: semaphore 'slots' counts free places,
 * semaphore 'items' counts waiting frames, a mutex protects head/tail/count.
 *
 * Signals (the handlers only set flags; only the main thread receives them):
 *   SIGINT  stop
 *   SIGURG  emergency broadcast to the worker group (killpg): a line
 *           "MODE EMERGENCY" or "MODE NORMAL" is waiting on stdin.
 *           Emergency mode doubles the frame rate (10 -> 20 per camera).
 *
 * Lines sent to the controller:
 *   READY <pid> with <n> cameras
 *   PREVIEW <camera> <6144 hex digits>   the newest frame, twice a second
 *   STAT <fps per camera> <queue depth> <frames sent>   once a second
 *   STATUS <event id> <saved|failed> <bytes used>      from the archive
 *   ACK EMERGENCY fps 20 / ACK NORMAL fps 10           mode applied
 *   STOPPED ...
 */
#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <semaphore.h>
#include <signal.h>
#include <stdarg.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>
#include "common.h"

#define MAX_CAMERAS  8
#define QUEUE_SIZE   16           /* the frame queue holds at most 16 frames */
#define END_OF_INPUT 0xFFFFFFFFu  /* camera_id of the frame that means "stop" */

static int cameras = 3;
static atomic_int fps = 10;           /* frames per second per camera */
static int frames_fd = -1;            /* write end of the frames FIFO (dispatcher only) */

static atomic_long frames_captured = 0;
static atomic_long frames_sent = 0;
static atomic_int stop_requested = 0;
static atomic_int commands_waiting = 0;

/* ---- Bounded frame queue shared by the capture and dispatcher threads ---- */
static struct b20_frame queue[QUEUE_SIZE];
static int head = 0, tail = 0, count = 0;
static sem_t slots;   /* free places in the queue */
static sem_t items;   /* frames waiting in the queue */
static pthread_mutex_t queue_lock = PTHREAD_MUTEX_INITIALIZER;

/* Several threads write lines to fd 3; this lock keeps each line whole. */
static pthread_mutex_t report_lock = PTHREAD_MUTEX_INITIALIZER;

static void report(const char *format, ...)
{
    va_list args;
    va_start(args, format);
    pthread_mutex_lock(&report_lock);
    vdprintf(B20_RESULT_FD, format, args);
    pthread_mutex_unlock(&report_lock);
    va_end(args);
}

static void on_sigint(int sig)
{
    (void)sig;
    atomic_store(&stop_requested, 1);
}

static void on_sigurg(int sig)
{
    (void)sig;
    atomic_store(&commands_waiting, 1);
}

/* Read every command line waiting on stdin (stdin is non-blocking). */
static void read_commands(void)
{
    char line[B20_LINE_MAX];
    while (fgets(line, sizeof line, stdin) != NULL) {
        if (strncmp(line, "MODE EMERGENCY", 14) == 0) {
            atomic_store(&fps, 20);             /* extra feature: sample faster */
            report("ACK EMERGENCY fps 20\n");
        } else if (strncmp(line, "MODE NORMAL", 11) == 0) {
            atomic_store(&fps, 10);
            report("ACK NORMAL fps 10\n");
        }
    }
    clearerr(stdin); /* no more lines for now */
}

static uint64_t now_ms(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000 + ts.tv_nsec / 1000000;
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

static int queue_depth(void)
{
    pthread_mutex_lock(&queue_lock);
    int depth = count;
    pthread_mutex_unlock(&queue_lock);
    return depth;
}

/* Draw frame number n of one camera.
   Each camera moves its square for 2 seconds, then keeps it still for
   2 seconds; the cameras start at different seconds. */
static void make_frame(struct b20_frame *frame, int cam, uint32_t n)
{
    static int step[MAX_CAMERAS];           /* how far each square has moved */

    frame->camera_id = cam;
    frame->frame_id = n;
    memset(frame->pixels, 40 + 20 * cam, B20_FRAME_PIXELS);   /* background */

    int second = n / fps;
    int moving = (second + cam) % 4 < 2;
    if (moving)
        step[cam]++;

    int x0 = (step[cam] * 8) % (B20_FRAME_W - 8);              /* 8 pixels per step */
    int y0 = 8 + 12 * (cam % 3);
    for (int y = y0; y < y0 + 8; y++)
        for (int x = x0; x < x0 + 8; x++)
            frame->pixels[y * B20_FRAME_W + x] = 255;

    frame->timestamp_ms = now_ms();
}

/* Send one frame to the motion worker, if it is running. */
static void send_frame(const struct b20_frame *frame)
{
    if (frames_fd < 0) {
        /* O_NONBLOCK: fail at once (ENXIO) when no motion worker is reading */
        frames_fd = open(B20_FRAMES_FIFO, O_WRONLY | O_NONBLOCK);
        if (frames_fd < 0)
            return;                      /* nobody reading: drop this frame */
        fcntl(frames_fd, F_SETFL, 0);    /* normal (blocking) writes from now on */
    }
    if (write(frames_fd, frame, sizeof *frame) != sizeof *frame) {
        close(frames_fd);                /* motion worker has gone (EPIPE) */
        frames_fd = -1;
        return;
    }
    atomic_fetch_add(&frames_sent, 1);
}

/* PREVIEW <camera> <pixels as hex>: the GUI draws it. */
static void send_preview(const struct b20_frame *frame)
{
    static char hex[2 * B20_FRAME_PIXELS + 1];
    for (int i = 0; i < B20_FRAME_PIXELS; i++)
        sprintf(hex + 2 * i, "%02x", frame->pixels[i]);
    report("PREVIEW %u %s\n", frame->camera_id, hex);
}

/* Read exactly 'size' bytes. Returns 1 on success, 0 on end of file. */
static int read_full(int fd, void *buf, size_t size)
{
    size_t done = 0;
    while (done < size) {
        ssize_t n = read(fd, (char *)buf + done, size - done);
        if (n <= 0)
            return 0;
        done += n;
    }
    return 1;
}

/* Status thread: status FIFO -> STATUS lines for the GUI.
   Serves one archive worker after another. */
static void *status_thread(void *arg)
{
    (void)arg;
    for (;;) {
        int fd = open(B20_STATUS_FIFO, O_RDONLY); /* waits until the archive writes */
        if (fd < 0)
            return NULL;
        struct b20_status msg;
        while (read_full(fd, &msg, sizeof msg))
            report("STATUS %u %s %llu\n", msg.event_id,
                   msg.status == B20_STATUS_SAVED ? "saved" : "failed",
                   (unsigned long long)msg.used_bytes);
        close(fd);                                /* archive closed it: wait again */
    }
}

/* Capture reader thread: cameras -> queue. Runs on a 1 MiB stack. */
static void *capture_thread(void *arg)
{
    (void)arg;
    struct b20_frame frame;
    uint32_t n = 0;                      /* frame number */
    while (!stop_requested) {
        for (int cam = 0; cam < cameras; cam++) {
            make_frame(&frame, cam, n);
            queue_push(&frame);          /* waits here when the queue is full */
            atomic_fetch_add(&frames_captured, 1);
        }
        n++;
        usleep(1000000 / fps);
    }

    memset(&frame, 0, sizeof frame);
    frame.camera_id = END_OF_INPUT;      /* tells the dispatcher to stop */
    queue_push(&frame);
    return NULL;
}

/* Dispatcher thread: queue -> frames FIFO, and previews to the GUI. */
static void *dispatcher_thread(void *arg)
{
    (void)arg;
    struct b20_frame frame;
    uint64_t last_preview[MAX_CAMERAS] = {0};
    for (;;) {
        queue_pop(&frame);
        if (frame.camera_id == END_OF_INPUT)
            break;
        send_frame(&frame);

        uint64_t now = now_ms();
        if (now - last_preview[frame.camera_id] >= 500) {   /* twice a second */
            send_preview(&frame);
            last_preview[frame.camera_id] = now;
        }
    }
    return NULL;
}

int main(int argc, char *argv[])
{
    cameras = argc > 1 ? atoi(argv[1]) : 3;
    if (cameras < 1)
        cameras = 1;
    if (cameras > MAX_CAMERAS)
        cameras = MAX_CAMERAS;

    /* SIGINT: the handler only sets the stop flag. */
    struct sigaction sa;
    memset(&sa, 0, sizeof sa);
    sigemptyset(&sa.sa_mask);
    sa.sa_flags = SA_RESTART;
    sa.sa_handler = on_sigint;
    sigaction(SIGINT, &sa, NULL);
    sa.sa_handler = on_sigurg;
    sigaction(B20_SIG_EMERGENCY, &sa, NULL);
    signal(SIGPIPE, SIG_IGN);  /* a closed frames FIFO gives EPIPE, not death */

    fcntl(STDIN_FILENO, F_SETFL, O_NONBLOCK); /* read_commands() never waits */

    /* Block SIGINT and SIGURG while the threads are created: they inherit
       this, so only the main thread (unblocked below) receives them. */
    sigset_t signals;
    sigemptyset(&signals);
    sigaddset(&signals, SIGINT);
    sigaddset(&signals, B20_SIG_EMERGENCY);
    pthread_sigmask(SIG_BLOCK, &signals, NULL);

    report("READY %d with %d cameras\n", getpid(), cameras);

    if ((mkfifo(B20_FRAMES_FIFO, 0666) < 0 && errno != EEXIST) ||
        (mkfifo(B20_STATUS_FIFO, 0666) < 0 && errno != EEXIST)) {
        report("ERR mkfifo %s\n", strerror(errno));
        return 1;
    }

    sem_init(&slots, 0, QUEUE_SIZE);  /* all places free at the start */
    sem_init(&items, 0, 0);           /* no frames waiting at the start */

    /* The capture reader thread gets a 1 MiB stack, set through attributes. */
    pthread_attr_t attr;
    pthread_attr_init(&attr);
    pthread_attr_setstacksize(&attr, B20_READER_STACK);

    pthread_t capture, dispatcher;
    if (pthread_create(&capture, &attr, capture_thread, NULL) != 0 ||
        pthread_create(&dispatcher, NULL, dispatcher_thread, NULL) != 0) {
        report("ERR pthread_create\n");
        return 1;
    }
    pthread_attr_destroy(&attr);

    /* The status thread may wait for the archive forever, so it is detached:
       nobody joins it, and it ends when the process exits. */
    pthread_t status;
    if (pthread_create(&status, NULL, status_thread, NULL) == 0)
        pthread_detach(status);

    pthread_sigmask(SIG_UNBLOCK, &signals, NULL);  /* main thread gets the signals */

    /* Main thread: handle commands at once, report FPS and queue depth
       once a second. */
    long last_captured = 0;
    uint64_t last_stat = now_ms();
    while (!stop_requested) {
        sleep(1);                        /* a signal wakes it up early */
        if (atomic_exchange(&commands_waiting, 0))
            read_commands();             /* SIGURG: apply the new mode */

        uint64_t now = now_ms();
        if (now - last_stat >= 1000) {
            long captured = atomic_load(&frames_captured);
            report("STAT %ld %d %ld\n", (captured - last_captured) / cameras,
                   queue_depth(), atomic_load(&frames_sent));
            last_captured = captured;
            last_stat = now;
        }
    }

    pthread_join(capture, NULL);
    pthread_join(dispatcher, NULL);
    if (frames_fd >= 0)
        close(frames_fd);
    sem_destroy(&slots);
    sem_destroy(&items);
    report("STOPPED by SIGINT, %ld frames captured, %ld sent\n",
           atomic_load(&frames_captured), atomic_load(&frames_sent));
    return 0;
}
