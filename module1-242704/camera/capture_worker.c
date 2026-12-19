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
 * Lines sent to the controller:
 *   READY <pid> with <n> cameras
 *   PREVIEW <camera> <6144 hex digits>   the newest frame, twice a second
 *   STAT <fps per camera> <queue depth> <frames sent>   once a second
 */
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>
#include "common.h"

#define MAX_CAMERAS 8

static int fps = 10;                  /* frames per second per camera */
static int frames_fd = -1;            /* write end of the frames FIFO, -1 = not open */
static long frames_sent = 0;

static uint64_t now_ms(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000 + ts.tv_nsec / 1000000;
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
    frames_sent++;
}

/* PREVIEW <camera> <pixels as hex>: the GUI draws it. */
static void send_preview(const struct b20_frame *frame)
{
    static char hex[2 * B20_FRAME_PIXELS + 1];
    for (int i = 0; i < B20_FRAME_PIXELS; i++)
        sprintf(hex + 2 * i, "%02x", frame->pixels[i]);
    dprintf(B20_RESULT_FD, "PREVIEW %u %s\n", frame->camera_id, hex);
}

int main(int argc, char *argv[])
{
    int cameras = argc > 1 ? atoi(argv[1]) : 3;
    if (cameras < 1)
        cameras = 1;
    if (cameras > MAX_CAMERAS)
        cameras = MAX_CAMERAS;

    signal(SIGPIPE, SIG_IGN);  /* a closed frames FIFO gives EPIPE, not death */
    dprintf(B20_RESULT_FD, "READY %d with %d cameras\n", getpid(), cameras);

    if (mkfifo(B20_FRAMES_FIFO, 0666) < 0 && errno != EEXIST) {
        dprintf(B20_RESULT_FD, "ERR mkfifo %s\n", strerror(errno));
        return 1;
    }

    struct b20_frame frame;
    uint32_t n = 0;                      /* frame number */
    uint64_t last_stat = now_ms(), last_preview = now_ms();
    int frames_this_second = 0;

    for (;;) {
        uint64_t now = now_ms();
        int preview_now = now - last_preview >= 500;

        for (int cam = 0; cam < cameras; cam++) {
            make_frame(&frame, cam, n);
            send_frame(&frame);
            if (preview_now)
                send_preview(&frame);
        }
        frames_this_second++;
        n++;
        if (preview_now)
            last_preview = now;

        if (now - last_stat >= 1000) {
            dprintf(B20_RESULT_FD, "STAT %d %d %ld\n", frames_this_second, 0, frames_sent);
            frames_this_second = 0;
            last_stat = now;
        }
        usleep(1000000 / fps);
    }
    return 0;
}
