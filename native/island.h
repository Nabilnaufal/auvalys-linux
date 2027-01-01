#ifndef AUVALYS_ISLAND_H
#define AUVALYS_ISLAND_H

#include <stdint.h>

/* Canvas matches the fake Win32 monitor reported by the shim (1920x1080). */
#define ISLAND_CANVAS_W 1920
#define ISLAND_CANVAS_H 1080
#define ISLAND_SHM_MAGIC 0x41564c49u /* "AVLI" */

enum island_event_type {
    ISLAND_EV_MOVE = 1,
    ISLAND_EV_LEFT_DOWN,
    ISLAND_EV_LEFT_UP,
    ISLAND_EV_RIGHT_DOWN,
    ISLAND_EV_RIGHT_UP,
    ISLAND_EV_LEAVE,
    ISLAND_EV_WHEEL,
};

struct island_event {
    int32_t type;
    int32_t x;
    int32_t y;
    int32_t data;
};

struct island_shared {
    volatile uint32_t seq;
    uint32_t magic;
    volatile int32_t app_pid;
    volatile int32_t client_pid;
    volatile uint32_t visible;
    int32_t frame_x;
    int32_t frame_y;
    uint32_t frame_w;
    uint32_t frame_h;
    /* Top-down 32-bit BGRA, premultiplied alpha (layered-window DIB format). */
    uint8_t pixels[ISLAND_CANVAS_W * ISLAND_CANVAS_H * 4];
};

#endif
