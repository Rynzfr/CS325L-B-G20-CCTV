/*
 * archive_worker.c - Archive back end worker (Member 2, Reyan).
 * This part of the Recorder & Archive module moved to Member 2.
 *
 * The dashboard starts this program with fork + exec.
 *   stdin  (fd 0) = command pipe from the controller
 *   fd 3          = result pipe to the controller
 *
 * It reads motion events from the events FIFO and stores them as clips:
 *   /tmp/b20_clips/clip_<start_ms>_cam<camera>.raw  frames back to back,
 *                                                    3072 bytes per frame
 *   /tmp/b20_clips/index.txt  one line per saved clip:
 *       event_id camera_id start_ms frame_count emergency filename
 *
 * A camera's clip is closed when that camera starts a new event, when the
 * motion worker closes the events FIFO, and on SIGUSR2 (flush). After each
 * clip, a b20_status message goes to the camera module (status FIFO).
 * Only the newest 20 normal clips are kept. Emergency clips are never
 * deleted by this rule. B20_QUOTA_BYTES (environment) limits the folder
 * size, to simulate a full disk.
 *
 * Threads:
 *   reader thread     (1 MiB stack) reads events from the FIFO into a queue
 *   storage dispatcher takes events from the queue and writes the clips
 * The write queue is bounded: semaphore 'slots' counts free places,
 * semaphore 'items' counts waiting events, a mutex protects head/tail/count.
 *
 * Signals (the handlers only set flags; only the reader thread gets them):
 *   SIGINT   shut down cleanly
 *   SIGUSR2  flush: save all open clips now
 *   SIGURG   emergency broadcast to the worker group (killpg): a line
 *            "MODE EMERGENCY" or "MODE NORMAL" is waiting on stdin.
 *            Clips recorded in emergency mode get emergency = 1.
 */
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <semaphore.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#include "common.h"

#define MAX_CAMERAS     8
#define QUEUE_SIZE      16
#define MAX_INDEX_LINES 1000
#define SAVE_ALL_CLIPS  0xFFFFFFFEu  /* camera_id of the marker "save all clips" */
#define READ_COMMANDS   0xFFFFFFFDu  /* camera_id of the marker "read stdin" */
#define END_OF_INPUT    0xFFFFFFFFu  /* camera_id of the marker "stop" */

/* One open clip per camera. Only the storage dispatcher uses these. */
struct clip {
    int open;
    int failed;          /* a write to the clip file failed */
    uint32_t event_id;
    uint32_t camera_id;
    uint64_t start_ms;
    int frames;
    int emergency;       /* 1 if any frame was recorded in emergency mode */
    FILE *file;
    char name[64];
};

static struct clip clips[MAX_CAMERAS];
static int status_fd = -1;           /* write end of the status FIFO, -1 = not open */
static int clips_saved = 0;
static uint64_t used_bytes = 0;      /* size of the clips folder */
static uint64_t quota = B20_DEFAULT_QUOTA_BYTES;
static int emergency_mode = 0;       /* only the dispatcher uses this */

/* ---- Bounded write queue shared by the two threads ---- */
static struct b20_event queue[QUEUE_SIZE];
static int head = 0, tail = 0, count = 0;
static sem_t slots;   /* free places in the queue */
static sem_t items;   /* events waiting in the queue */
static pthread_mutex_t queue_lock = PTHREAD_MUTEX_INITIALIZER;

/* ---- Signal flags (atomic: set in a handler, read by other threads) ---- */
static atomic_int stop_requested = 0;
static atomic_int flush_requested = 0;
static atomic_int commands_waiting = 0;

static void on_sigint(int sig)
{
    (void)sig;
    atomic_store(&stop_requested, 1);
}

static void on_sigusr2(int sig)
{
    (void)sig;
    atomic_store(&flush_requested, 1);
}

static void on_sigurg(int sig)
{
    (void)sig;
    atomic_store(&commands_waiting, 1);
}

/* The signals that are routed to the reader thread. */
static void worker_signals(sigset_t *set)
{
    sigemptyset(set);
    sigaddset(set, SIGINT);
    sigaddset(set, B20_SIG_FLUSH);
    sigaddset(set, B20_SIG_EMERGENCY);
}

/* sem_wait() that tries again when a signal interrupts it (EINTR). */
static void wait_sem(sem_t *sem)
{
    while (sem_wait(sem) != 0 && errno == EINTR)
        ;
}

/* Producer side: wait for a free place, then add the event. */
static void queue_push(const struct b20_event *event)
{
    wait_sem(&slots);
    pthread_mutex_lock(&queue_lock);
    queue[tail] = *event;
    tail = (tail + 1) % QUEUE_SIZE;
    count++;
    pthread_mutex_unlock(&queue_lock);
    sem_post(&items);
}

/* Consumer side: wait for an event, then take it out. */
static void queue_pop(struct b20_event *event)
{
    wait_sem(&items);
    pthread_mutex_lock(&queue_lock);
    *event = queue[head];
    head = (head + 1) % QUEUE_SIZE;
    count--;
    pthread_mutex_unlock(&queue_lock);
    sem_post(&slots);
}

/* Put a marker (not a real event) in the queue for the dispatcher. */
static void push_marker(uint32_t marker)
{
    struct b20_event event;
    memset(&event, 0, sizeof event);
    event.camera_id = marker;
    queue_push(&event);
}

/* Reader side of the signals: pass SIGUSR2 and SIGURG on as markers. */
static void check_signals(void)
{
    if (atomic_exchange(&flush_requested, 0)) {
        dprintf(B20_RESULT_FD, "FLUSH requested\n");
        push_marker(SAVE_ALL_CLIPS);
    }
    if (atomic_exchange(&commands_waiting, 0))
        push_marker(READ_COMMANDS);
}

/* Read every command line waiting on stdin (stdin is non-blocking). */
static void read_commands(void)
{
    char line[B20_LINE_MAX];
    while (fgets(line, sizeof line, stdin) != NULL) {
        if (strncmp(line, "MODE EMERGENCY", 14) == 0) {
            emergency_mode = 1;
            dprintf(B20_RESULT_FD, "ACK EMERGENCY clips are kept\n");
        } else if (strncmp(line, "MODE NORMAL", 11) == 0) {
            emergency_mode = 0;
            dprintf(B20_RESULT_FD, "ACK NORMAL\n");
        }
    }
    clearerr(stdin); /* no more lines for now */
}

/* Read exactly 'size' bytes. Returns 1 on success, 0 on end of file or stop. */
static int read_full(int fd, void *buf, size_t size)
{
    size_t done = 0;
    while (done < size) {
        ssize_t n = read(fd, (char *)buf + done, size - done);
        if (n == 0)
            return 0;
        if (n < 0) {
            if (errno == EINTR && !stop_requested) {
                check_signals();            /* SIGUSR2 arrived: flush, keep reading */
                continue;
            }
            return 0;
        }
        done += n;
    }
    return 1;
}

/* Total size in bytes of all files in the clips folder. */
static uint64_t folder_usage(void)
{
    uint64_t total = 0;
    DIR *dir = opendir(B20_CLIPS_DIR);
    if (dir == NULL)
        return 0;
    struct dirent *entry;
    char path[512];
    struct stat st;
    while ((entry = readdir(dir)) != NULL) {
        snprintf(path, sizeof path, "%s/%s", B20_CLIPS_DIR, entry->d_name);
        if (stat(path, &st) == 0 && S_ISREG(st.st_mode))
            total += st.st_size;
    }
    closedir(dir);
    return total;
}

/* Tell the camera module about a clip, if it is listening. */
static void send_status(uint32_t event_id, int32_t status, uint64_t used)
{
    if (status_fd < 0) {
        /* O_NONBLOCK: fail at once (ENXIO) when the camera is not reading */
        status_fd = open(B20_STATUS_FIFO, O_WRONLY | O_NONBLOCK);
        if (status_fd < 0)
            return;
    }
    struct b20_status msg;
    msg.event_id = event_id;
    msg.status = status;
    msg.used_bytes = used;
    if (write(status_fd, &msg, sizeof msg) != sizeof msg) {
        close(status_fd);                 /* camera has gone: try again later */
        status_fd = -1;
    }
}

/* Keep only the newest B20_KEEP_NORMAL_CLIPS normal clips.
   Emergency clips (emergency = 1) are never deleted here. */
static void apply_retention(void)
{
    static char lines[MAX_INDEX_LINES][128];
    static int emergency[MAX_INDEX_LINES];
    static char names[MAX_INDEX_LINES][64];
    int n = 0, normal = 0;

    FILE *index = fopen(B20_CLIP_INDEX, "r");
    if (index == NULL)
        return;
    while (n < MAX_INDEX_LINES && fgets(lines[n], sizeof lines[n], index) != NULL) {
        unsigned event, camera, frames;
        unsigned long long start;
        if (sscanf(lines[n], "%u %u %llu %u %d %63s", &event, &camera, &start,
                   &frames, &emergency[n], names[n]) != 6)
            continue;                     /* skip a broken line */
        if (emergency[n] == 0)
            normal++;
        n++;
    }
    fclose(index);

    int to_delete = normal - B20_KEEP_NORMAL_CLIPS;
    if (to_delete <= 0)
        return;

    /* Write the lines we keep into a new file, then replace index.txt. */
    FILE *out = fopen(B20_CLIP_INDEX ".tmp", "w");
    if (out == NULL)
        return;
    for (int i = 0; i < n; i++) {
        if (emergency[i] == 0 && to_delete > 0) {   /* oldest normal clips first */
            char path[512];
            snprintf(path, sizeof path, "%s/%.63s", B20_CLIPS_DIR, names[i]);
            unlink(path);
            dprintf(B20_RESULT_FD, "DELETED %s (keeping newest %d)\n", names[i],
                    B20_KEEP_NORMAL_CLIPS);
            to_delete--;
        } else {
            fputs(lines[i], out);
        }
    }
    fclose(out);
    rename(B20_CLIP_INDEX ".tmp", B20_CLIP_INDEX);
}

static void open_clip(struct clip *c, const struct b20_event *event)
{
    c->open = 1;
    c->failed = 0;
    c->event_id = event->event_id;
    c->camera_id = event->camera_id;
    c->start_ms = event->timestamp_ms;
    c->frames = 0;
    c->emergency = 0;
    snprintf(c->name, sizeof c->name, "clip_%llu_cam%u.raw",
             (unsigned long long)c->start_ms, c->camera_id);

    char path[512];
    snprintf(path, sizeof path, "%s/%s", B20_CLIPS_DIR, c->name);
    c->file = fopen(path, "wb");
    if (c->file == NULL)
        c->failed = 1;
}

/* Finish a clip: add it to index.txt and report it. */
static void close_clip(struct clip *c)
{
    if (!c->open)
        return;
    if (c->file != NULL && fclose(c->file) != 0)
        c->failed = 1;
    c->file = NULL;
    c->open = 0;

    char path[512];
    snprintf(path, sizeof path, "%s/%s", B20_CLIPS_DIR, c->name);

    if (!c->failed) {
        FILE *index = fopen(B20_CLIP_INDEX, "a");
        if (index == NULL || fprintf(index, "%u %u %llu %d %d %s\n", c->event_id,
                                     c->camera_id, (unsigned long long)c->start_ms,
                                     c->frames, c->emergency, c->name) < 0)
            c->failed = 1;
        if (index != NULL && fclose(index) != 0)
            c->failed = 1;
    }

    if (c->failed) {
        unlink(path);                     /* do not keep half a clip */
        used_bytes = folder_usage();
        dprintf(B20_RESULT_FD, "ERR clip for event %u was not saved\n", c->event_id);
        send_status(c->event_id, B20_STATUS_WRITE_FAILED, used_bytes);
        return;
    }

    clips_saved++;
    apply_retention();
    used_bytes = folder_usage();
    dprintf(B20_RESULT_FD, "SAVED %u %d %llu\n", c->event_id, c->frames,
            (unsigned long long)used_bytes);
    send_status(c->event_id, B20_STATUS_SAVED, used_bytes);
}

static void close_all_clips(void)
{
    for (int i = 0; i < MAX_CAMERAS; i++)
        close_clip(&clips[i]);
}

/* Add one event (one frame) to its camera's clip. */
static void store_event(const struct b20_event *event)
{
    if (event->camera_id >= MAX_CAMERAS)
        return;
    struct clip *c = &clips[event->camera_id];

    if (c->open && c->event_id != event->event_id)
        close_clip(c);                    /* this camera started a new event */
    if (!c->open)
        open_clip(c, event);
    if (emergency_mode)
        c->emergency = 1;                 /* extra feature: keep this clip */
    if (c->failed)
        return;

    /* Simulated full disk: refuse to grow the folder past the quota. */
    if (used_bytes + B20_FRAME_PIXELS > quota) {
        c->failed = 1;
        dprintf(B20_RESULT_FD, "ERR DISK_FULL quota %llu bytes reached\n",
                (unsigned long long)quota);
        return;
    }
    if (fwrite(event->pixels, 1, B20_FRAME_PIXELS, c->file) != B20_FRAME_PIXELS) {
        c->failed = 1;
        dprintf(B20_RESULT_FD, "ERR write failed: %s\n", strerror(errno));
        return;
    }
    used_bytes += B20_FRAME_PIXELS;
    c->frames++;
}

/* Reader thread: events FIFO -> queue. Runs on a 1 MiB stack. */
static void *reader_thread(void *arg)
{
    (void)arg;
    sigset_t set;
    worker_signals(&set);
    pthread_sigmask(SIG_UNBLOCK, &set, NULL); /* this thread receives the signals */

    /* Serve one motion worker after another until SIGINT. */
    while (!stop_requested) {
        int fd = open(B20_EVENTS_FIFO, O_RDONLY); /* blocks until motion opens */
        if (fd < 0) {
            if (errno == EINTR) {
                check_signals();
                continue;                 /* the loop checks stop_requested */
            }
            dprintf(B20_RESULT_FD, "ERR open %s\n", strerror(errno));
            break;
        }

        struct b20_event event;
        while (!stop_requested && read_full(fd, &event, sizeof event)) {
            queue_push(&event);
            check_signals();
        }

        close(fd);                        /* motion worker closed the FIFO */
        push_marker(SAVE_ALL_CLIPS);
    }

    push_marker(END_OF_INPUT);            /* tells the dispatcher to stop */
    return NULL;
}

/* Storage dispatcher thread: queue -> clip files. */
static void *dispatcher_thread(void *arg)
{
    (void)arg;
    struct b20_event event;
    for (;;) {
        queue_pop(&event);
        if (event.camera_id == END_OF_INPUT) {
            close_all_clips();
            break;
        }
        if (event.camera_id == SAVE_ALL_CLIPS) {
            close_all_clips();
            continue;
        }
        if (event.camera_id == READ_COMMANDS) {
            read_commands();
            continue;
        }
        store_event(&event);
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
    sa.sa_handler = on_sigusr2;
    sigaction(B20_SIG_FLUSH, &sa, NULL);
    sa.sa_handler = on_sigurg;
    sigaction(B20_SIG_EMERGENCY, &sa, NULL);
    signal(SIGPIPE, SIG_IGN);        /* a closed status FIFO gives EPIPE, not death */

    fcntl(STDIN_FILENO, F_SETFL, O_NONBLOCK); /* read_commands() never waits */

    const char *q = getenv("B20_QUOTA_BYTES");
    if (q != NULL)
        quota = strtoull(q, NULL, 10);

    dprintf(B20_RESULT_FD, "READY %d\n", getpid());

    if (mkdir(B20_CLIPS_DIR, 0777) < 0 && errno != EEXIST) {
        dprintf(B20_RESULT_FD, "ERR mkdir %s\n", strerror(errno));
        return 1;
    }
    if ((mkfifo(B20_EVENTS_FIFO, 0666) < 0 && errno != EEXIST) ||
        (mkfifo(B20_STATUS_FIFO, 0666) < 0 && errno != EEXIST)) {
        dprintf(B20_RESULT_FD, "ERR mkfifo %s\n", strerror(errno));
        return 1;
    }
    used_bytes = folder_usage();
    dprintf(B20_RESULT_FD, "QUOTA %llu bytes, %llu used\n",
            (unsigned long long)quota, (unsigned long long)used_bytes);

    sem_init(&slots, 0, QUEUE_SIZE);
    sem_init(&items, 0, 0);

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

    if (status_fd >= 0)
        close(status_fd);
    sem_destroy(&slots);
    sem_destroy(&items);
    dprintf(B20_RESULT_FD, "STOPPED %d clips saved\n", clips_saved);
    return 0;
}
