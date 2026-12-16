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
 */
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>
#include "common.h"

#define MAX_CAMERAS  8
#define PIXEL_CHANGE 25    /* a pixel "changed" if it moved by more than this */

static float threshold = 2.0f;  /* motion if more than 2 % of pixels changed */

static uint8_t previous[MAX_CAMERAS][B20_FRAME_PIXELS];
static int has_previous[MAX_CAMERAS];
static int in_motion[MAX_CAMERAS];
static uint32_t event_of[MAX_CAMERAS];   /* current event ID per camera */
static uint32_t next_event_id = 1;

static int events_fd = -1;      /* write end of the events FIFO, -1 = not open */
static int events_sent = 0;

static uint64_t now_ms(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000 + ts.tv_nsec / 1000000;
}

/* Read exactly 'size' bytes. Returns 1 on success, 0 on end of file. */
static int read_full(int fd, void *buf, size_t size)
{
    size_t done = 0;
    while (done < size) {
        ssize_t n = read(fd, (char *)buf + done, size - done);
        if (n == 0)
            return 0;
        if (n < 0) {
            if (errno == EINTR)
                continue;
            return 0;
        }
        done += n;
    }
    return 1;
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

int main(void)
{
    signal(SIGPIPE, SIG_IGN); /* a closed events FIFO gives EPIPE, not death */
    dprintf(B20_RESULT_FD, "READY %d\n", getpid());

    if ((mkfifo(B20_FRAMES_FIFO, 0666) < 0 && errno != EEXIST) ||
        (mkfifo(B20_EVENTS_FIFO, 0666) < 0 && errno != EEXIST)) {
        dprintf(B20_RESULT_FD, "ERR mkfifo %s\n", strerror(errno));
        return 1;
    }
    int fd = open(B20_FRAMES_FIFO, O_RDONLY); /* blocks until a camera opens */
    if (fd < 0) {
        dprintf(B20_RESULT_FD, "ERR open %s\n", strerror(errno));
        return 1;
    }

    struct b20_frame frame;
    int count = 0;
    while (read_full(fd, &frame, sizeof frame)) {
        analyse(&frame);
        count++;
    }

    /* read_full() returned 0: the camera closed the FIFO (end of file). */
    close(fd);
    if (events_fd >= 0)
        close(events_fd);
    dprintf(B20_RESULT_FD, "STOPPED after %d frames, %d events sent\n", count, events_sent);
    return 0;
}
