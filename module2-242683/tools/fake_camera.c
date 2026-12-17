/*
 * fake_camera.c - test tool for Member 2 (Reyan). NOT the Camera Feeds module.
 *
 * Writes simulated frames into the frames FIFO, so the motion worker can be
 * tested before the real camera module exists.
 *
 *   b20_fake_camera moving [cameras] [frames] [delay_ms]   a bright square moves
 *   b20_fake_camera static [cameras] [frames] [delay_ms]   the picture never changes
 *   b20_fake_camera bursts [cameras] [frames] [delay_ms]   3 moving frames, then 2
 *                                                         still ones: a new motion
 *                                                         event every 5 frames
 *
 * delay_ms is the pause between frames (default 100 = 10 frames per second,
 * 0 = as fast as possible, to fill the motion worker's queue).
 */
#include <errno.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>
#include <fcntl.h>
#include "common.h"

static uint64_t now_ms(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000 + ts.tv_nsec / 1000000;
}

int main(int argc, char *argv[])
{
    if (argc < 2 || (strcmp(argv[1], "moving") != 0 && strcmp(argv[1], "static") != 0 &&
                     strcmp(argv[1], "bursts") != 0)) {
        fprintf(stderr, "usage: %s moving|static|bursts [cameras] [frames] [delay_ms]\n", argv[0]);
        return 1;
    }
    int moving  = strcmp(argv[1], "moving") == 0;
    int bursts  = strcmp(argv[1], "bursts") == 0;
    int cameras = argc > 2 ? atoi(argv[2]) : 1;
    int frames  = argc > 3 ? atoi(argv[3]) : 100;
    int delay   = argc > 4 ? atoi(argv[4]) : 100;

    signal(SIGPIPE, SIG_IGN); /* if the reader quits, write() fails with EPIPE */

    if (mkfifo(B20_FRAMES_FIFO, 0666) < 0 && errno != EEXIST) {
        perror("mkfifo");
        return 1;
    }
    printf("waiting for the motion worker to open %s ...\n", B20_FRAMES_FIFO);
    int fd = open(B20_FRAMES_FIFO, O_WRONLY); /* blocks until a reader opens */
    if (fd < 0) {
        perror("open");
        return 1;
    }

    struct b20_frame frame;
    int step = 0;  /* how far the square has moved */
    for (int n = 0; n < frames; n++) {
        if (moving || (bursts && n % 5 < 3))
            step++;
        for (int cam = 0; cam < cameras; cam++) {
            frame.camera_id = cam;
            frame.frame_id = n;
            memset(frame.pixels, 50, sizeof frame.pixels);  /* grey background */
            if (moving || bursts) {
                /* a white 8x8 square, 8 pixels further right at each step */
                int x0 = (step * 8) % (B20_FRAME_W - 8);
                for (int y = 20; y < 28; y++)
                    for (int x = x0; x < x0 + 8; x++)
                        frame.pixels[y * B20_FRAME_W + x] = 255;
            }
            frame.timestamp_ms = now_ms();
            if (write(fd, &frame, sizeof frame) != sizeof frame) {
                perror("write");
                close(fd);
                return 1;
            }
        }
        usleep(delay * 1000); /* default 100 ms = 10 frames per second */
    }

    printf("sent %d frames per camera, closing the FIFO\n", frames);
    close(fd);
    return 0;
}
