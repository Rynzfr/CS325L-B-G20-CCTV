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
 * A camera's clip is closed when that camera starts a new event, and when
 * the motion worker closes the events FIFO. After each clip, a b20_status
 * message goes to the camera module through the status FIFO.
 */
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#include "common.h"

#define MAX_CAMERAS 8

/* One open clip per camera. */
struct clip {
    int open;
    int failed;          /* a write to the clip file failed */
    uint32_t event_id;
    uint32_t camera_id;
    uint64_t start_ms;
    int frames;
    FILE *file;
    char name[64];
};

static struct clip clips[MAX_CAMERAS];
static int status_fd = -1;           /* write end of the status FIFO, -1 = not open */
static int clips_saved = 0;
static volatile sig_atomic_t stop_requested = 0;

static void on_sigint(int sig)
{
    (void)sig;
    stop_requested = 1;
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
            if (errno == EINTR && !stop_requested)
                continue;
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

static void open_clip(struct clip *c, const struct b20_event *event)
{
    c->open = 1;
    c->failed = 0;
    c->event_id = event->event_id;
    c->camera_id = event->camera_id;
    c->start_ms = event->timestamp_ms;
    c->frames = 0;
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

    if (!c->failed) {
        FILE *index = fopen(B20_CLIP_INDEX, "a");
        if (index == NULL || fprintf(index, "%u %u %llu %d %d %s\n", c->event_id,
                                     c->camera_id, (unsigned long long)c->start_ms,
                                     c->frames, 0, c->name) < 0)
            c->failed = 1;
        if (index != NULL && fclose(index) != 0)
            c->failed = 1;
    }

    uint64_t used = folder_usage();
    if (c->failed) {
        dprintf(B20_RESULT_FD, "ERR clip for event %u could not be saved\n", c->event_id);
        send_status(c->event_id, B20_STATUS_WRITE_FAILED, used);
    } else {
        clips_saved++;
        dprintf(B20_RESULT_FD, "SAVED %u %d %llu\n", c->event_id, c->frames,
                (unsigned long long)used);
        send_status(c->event_id, B20_STATUS_SAVED, used);
    }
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

    if (c->file != NULL &&
        fwrite(event->pixels, 1, B20_FRAME_PIXELS, c->file) != B20_FRAME_PIXELS)
        c->failed = 1;
    c->frames++;
}

int main(void)
{
    struct sigaction sa;
    memset(&sa, 0, sizeof sa);
    sigemptyset(&sa.sa_mask);
    sa.sa_flags = 0;                 /* no SA_RESTART: a blocked read() returns EINTR */
    sa.sa_handler = on_sigint;
    sigaction(SIGINT, &sa, NULL);
    signal(SIGPIPE, SIG_IGN);        /* a closed status FIFO gives EPIPE, not death */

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

    /* Serve one motion worker after another until SIGINT. */
    while (!stop_requested) {
        int fd = open(B20_EVENTS_FIFO, O_RDONLY); /* blocks until motion opens */
        if (fd < 0) {
            if (errno == EINTR)
                continue;                 /* the loop checks stop_requested */
            dprintf(B20_RESULT_FD, "ERR open %s\n", strerror(errno));
            break;
        }

        struct b20_event event;
        while (!stop_requested && read_full(fd, &event, sizeof event))
            store_event(&event);

        close(fd);           /* motion worker closed the FIFO, or SIGINT */
        close_all_clips();
    }

    if (status_fd >= 0)
        close(status_fd);
    dprintf(B20_RESULT_FD, "STOPPED %d clips saved\n", clips_saved);
    return 0;
}
