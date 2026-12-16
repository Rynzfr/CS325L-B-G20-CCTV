/*
 * common.h - shared contract for the B20 CCTV Surveillance System.
 *
 * Every module includes this file, so the camera, motion and archive
 * modules always agree on FIFO paths, message layouts and signals.
 * Change it only when both members agree.
 */
#ifndef B20_COMMON_H
#define B20_COMMON_H

#include <stdint.h>
#include <signal.h>
#include <assert.h>

/* ---- Named pipes (FIFOs) between modules ---- */
#define B20_FRAMES_FIFO "/tmp/b20_frames" /* camera  -> motion  */
#define B20_EVENTS_FIFO "/tmp/b20_events" /* motion  -> archive */
#define B20_STATUS_FIFO "/tmp/b20_status" /* archive -> camera  */

/* ---- Clip storage written by the archive worker ---- */
#define B20_CLIPS_DIR   "/tmp/b20_clips"
#define B20_CLIP_INDEX  "/tmp/b20_clips/index.txt"
#define B20_DEFAULT_QUOTA_BYTES (50L * 1024 * 1024) /* 50 MB */
#define B20_KEEP_NORMAL_CLIPS 20

/* ---- Frames: 64 x 48 pixels, 8-bit grayscale ---- */
#define B20_FRAME_W      64
#define B20_FRAME_H      48
#define B20_FRAME_PIXELS (B20_FRAME_W * B20_FRAME_H) /* 3072 bytes */

/* ---- Worker <-> controller pipes ---- */
#define B20_RESULT_FD 3          /* worker writes text result lines here */
#define B20_LINE_MAX  256        /* longest text line on a pipe          */

/* ---- Threads ---- */
#define B20_READER_STACK (1024 * 1024) /* 1 MiB reader thread stack */

/* ---- Signals ---- */
#define B20_SIG_THRESHOLD SIGUSR1 /* motion: reload threshold     */
#define B20_SIG_FLUSH     SIGUSR2 /* archive: flush the open clip */
#define B20_SIG_EMERGENCY SIGURG  /* whole worker group: mode     */

/* ---- Status codes sent on the status FIFO ---- */
#define B20_STATUS_SAVED        0
#define B20_STATUS_WRITE_FAILED 1

/* Camera -> Motion, on B20_FRAMES_FIFO (3088 bytes) */
struct b20_frame {
    uint32_t camera_id;
    uint32_t frame_id;
    uint64_t timestamp_ms;
    uint8_t  pixels[B20_FRAME_PIXELS];
};

/* Motion -> Archive, on B20_EVENTS_FIFO (3096 bytes) */
struct b20_event {
    uint32_t camera_id;
    uint32_t event_id;
    uint32_t frame_id;
    float    score;
    uint64_t timestamp_ms;
    uint8_t  pixels[B20_FRAME_PIXELS];
};

/* Archive -> Camera, on B20_STATUS_FIFO (16 bytes) */
struct b20_status {
    uint32_t event_id;
    int32_t  status;     /* B20_STATUS_SAVED or B20_STATUS_WRITE_FAILED */
    uint64_t used_bytes; /* bytes used in B20_CLIPS_DIR                 */
};

/*
 * Each message must be smaller than PIPE_BUF (4096 bytes on Linux),
 * so one write() on a FIFO is never split or mixed with another write.
 */
static_assert(sizeof(struct b20_frame)  == 3088, "b20_frame size changed");
static_assert(sizeof(struct b20_event)  == 3096, "b20_event size changed");
static_assert(sizeof(struct b20_status) == 16,   "b20_status size changed");

#endif /* B20_COMMON_H */
