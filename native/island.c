#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <poll.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <time.h>
#include <unistd.h>

#include <X11/Xlib.h>
#include <wayland-client.h>

#include "island.h"
#include "wlr-layer-shell-unstable-v1-client-protocol.h"

/* Referenced by generated layer-shell code for get_popup(), which we do not use. */
const struct wl_interface xdg_popup_interface = {
    "xdg_popup", 0, 0, NULL, 0, NULL
};

#define CANVAS_W ISLAND_CANVAS_W
#define CANVAS_H ISLAND_CANVAS_H
#define BUFFER_BYTES ((size_t)CANVAS_W * CANVAS_H * 4)

struct rect {
    int x, y, w, h;
    int valid;
};

struct buffer {
    struct wl_buffer *wl;
    uint8_t *data;
    int busy;
    struct rect last;
};

struct output_info {
    struct wl_output *wl;
    int x, y, w, h;
};

struct app {
    struct wl_display *display;
    struct wl_registry *registry;
    struct wl_compositor *compositor;
    struct wl_shm *shm;
    struct wl_seat *seat;
    struct wl_output *output;
    struct output_info outputs[8];
    int output_count;
    Display *xdisplay;
    struct wl_pointer *pointer;
    struct wl_surface *surface;
    struct zwlr_layer_shell_v1 *layer_shell;
    struct zwlr_layer_surface_v1 *layer_surface;
    struct buffer buffers[2];
    int configured;
    int running;
    int displayed;
    struct rect display_rect;
    int fifo;
    int last_x, last_y;
    int pointer_entered;
    struct island_shared *shared;
    uint8_t *tmp;
    uint32_t last_seq;
    int has_seq;
};

static int pid_alive(int32_t pid) {
    if (pid <= 0) return 0;
    if (kill((pid_t)pid, 0) != 0 && errno != EPERM) return 0;
    char path[64];
    snprintf(path, sizeof(path), "/proc/%d/stat", (int)pid);
    FILE *f = fopen(path, "r");
    if (!f) return 0;
    char buf[512];
    int alive = 1;
    if (fgets(buf, sizeof(buf), f)) {
        char *p = strrchr(buf, ')');
        if (p && p[1] == ' ' && p[2] == 'Z') alive = 0;
    }
    fclose(f);
    return alive;
}

static void send_event(struct app *a, int type, int x, int y, int data) {
    if (a->fifo < 0) return;
    struct island_event ev = { type, x, y, data };
    ssize_t n = write(a->fifo, &ev, sizeof(ev));
    (void)n;
}

static void damage_rect(struct app *a, struct rect r) {
    if (!r.valid || r.w <= 0 || r.h <= 0) return;
    wl_surface_damage_buffer(a->surface, r.x, r.y, r.w, r.h);
}

static void clear_rect_in_buffer(struct buffer *b, struct rect r) {
    if (!r.valid || r.w <= 0 || r.h <= 0) return;
    for (int row = 0; row < r.h; row++) {
        uint8_t *p = b->data + ((size_t)(r.y + row) * CANVAS_W + (size_t)r.x) * 4;
        memset(p, 0, (size_t)r.w * 4);
    }
}

static struct buffer *free_buffer(struct app *a) {
    for (int i = 0; i < 2; i++) {
        if (!a->buffers[i].busy) return &a->buffers[i];
    }
    return NULL;
}

static void set_input_rect(struct app *a, struct rect r) {
    struct wl_region *region = wl_compositor_create_region(a->compositor);
    if (!region) return;
    if (r.valid && r.w > 0 && r.h > 0) {
        wl_region_add(region, r.x, r.y, r.w, r.h);
    }
    wl_surface_set_input_region(a->surface, region);
    wl_region_destroy(region);
}

static int query_cursor(struct app *a, int *root_x, int *root_y);
static struct output_info *output_info_for_cursor(struct app *a, int root_x, int root_y);

static int snapshot_header(struct app *a, struct rect *r, int *visible, uint32_t *seq) {
    struct island_shared *s = a->shared;
    uint32_t s1 = __atomic_load_n(&s->seq, __ATOMIC_ACQUIRE);
    if (s1 & 1u) return 0;
    if (s->magic != ISLAND_SHM_MAGIC) return -1;
    int vis = s->visible ? 1 : 0;
    int x = s->frame_x;
    int y = s->frame_y;
    int w = (int)s->frame_w;
    int h = (int)s->frame_h;
    __atomic_thread_fence(__ATOMIC_ACQUIRE);
    uint32_t s2 = __atomic_load_n(&s->seq, __ATOMIC_ACQUIRE);
    if (s1 != s2) return 0;

    r->x = x; r->y = y; r->w = w; r->h = h;
    r->valid = vis && x >= 0 && y >= 0 && w > 0 && h > 0 &&
               x + w <= CANVAS_W && y + h <= CANVAS_H;
    *visible = vis;
    *seq = s1;
    return 1;
}

static int copy_pixels(struct app *a, struct rect r, uint32_t seq) {
    struct island_shared *s = a->shared;
    uint32_t s1 = __atomic_load_n(&s->seq, __ATOMIC_ACQUIRE);
    if (s1 != seq || (s1 & 1u)) return 0;
    __atomic_thread_fence(__ATOMIC_ACQUIRE);
    size_t row_bytes = (size_t)r.w * 4;
    for (int row = 0; row < r.h; row++) {
        const uint8_t *src = s->pixels +
            ((size_t)(r.y + row) * CANVAS_W + (size_t)r.x) * 4;
        memcpy(a->tmp + (size_t)row * row_bytes, src, row_bytes);
    }
    __atomic_thread_fence(__ATOMIC_ACQUIRE);
    uint32_t s2 = __atomic_load_n(&s->seq, __ATOMIC_ACQUIRE);
    return s1 == s2;
}

static int show_frame(struct app *a, struct rect r, uint32_t seq) {
    struct buffer *b = free_buffer(a);
    if (!b) return 0;
    if (!copy_pixels(a, r, seq)) return -1;

    /* Replace the last displayed buffer completely where the island used to be. */
    clear_rect_in_buffer(b, a->display_rect);
    clear_rect_in_buffer(b, b->last);
    size_t row_bytes = (size_t)r.w * 4;
    for (int row = 0; row < r.h; row++) {
        uint8_t *dst = b->data +
            ((size_t)(r.y + row) * CANVAS_W + (size_t)r.x) * 4;
        memcpy(dst, a->tmp + (size_t)row * row_bytes, row_bytes);
    }
    b->last = r;
    b->busy = 1;

    wl_surface_attach(a->surface, b->wl, 0, 0);
    if (a->displayed) damage_rect(a, a->display_rect);
    damage_rect(a, r);
    set_input_rect(a, r);
    wl_surface_commit(a->surface);
    a->displayed = 1;
    a->display_rect = r;
    return 1;
}

static int hide_frame(struct app *a) {
    if (!a->displayed) {
        set_input_rect(a, (struct rect){0, 0, 0, 0, 0});
        return 1;
    }
    struct buffer *b = free_buffer(a);
    if (!b) return 0;
    clear_rect_in_buffer(b, a->display_rect);
    clear_rect_in_buffer(b, b->last);
    b->last = (struct rect){0, 0, 0, 0, 0};
    b->busy = 1;
    wl_surface_attach(a->surface, b->wl, 0, 0);
    damage_rect(a, a->display_rect);
    set_input_rect(a, (struct rect){0, 0, 0, 0, 0});
    wl_surface_commit(a->surface);
    a->displayed = 0;
    a->display_rect = (struct rect){0, 0, 0, 0, 0};
    return 1;
}

/* ---------------- wayland listeners ---------------- */

static void buffer_release(void *data, struct wl_buffer *wl_buffer) {
    (void)wl_buffer;
    ((struct buffer *)data)->busy = 0;
}

static const struct wl_buffer_listener buffer_listener = {
    .release = buffer_release,
};

static void layer_surface_configure(void *data,
                                    struct zwlr_layer_surface_v1 *surface,
                                    uint32_t serial, uint32_t width, uint32_t height) {
    struct app *a = data;
    (void)width; (void)height;
    zwlr_layer_surface_v1_ack_configure(surface, serial);
    a->configured = 1;
}

static void layer_surface_closed(void *data, struct zwlr_layer_surface_v1 *surface) {
    (void)surface;
    ((struct app *)data)->running = 0;
}

static const struct zwlr_layer_surface_v1_listener layer_listener = {
    .configure = layer_surface_configure,
    .closed = layer_surface_closed,
};

static void pointer_enter(void *data, struct wl_pointer *pointer, uint32_t serial,
                          struct wl_surface *surface, wl_fixed_t sx, wl_fixed_t sy) {
    (void)pointer; (void)serial; (void)surface;
    struct app *a = data;
    a->last_x = wl_fixed_to_int(sx);
    a->last_y = wl_fixed_to_int(sy);
    a->pointer_entered = 1;
    send_event(a, ISLAND_EV_MOVE, a->last_x, a->last_y, 0);
}

static void pointer_leave(void *data, struct wl_pointer *pointer, uint32_t serial,
                          struct wl_surface *surface) {
    (void)pointer; (void)serial; (void)surface;
    struct app *a = data;
    a->pointer_entered = 0;
    int x = a->last_x;
    int y = a->last_y;
    int root_x, root_y;
    struct output_info *output = NULL;
    if (query_cursor(a, &root_x, &root_y)) {
        output = output_info_for_cursor(a, root_x, root_y);
    }
    if (output && output->wl == a->output) {
        x = root_x - output->x;
        y = root_y - output->y;
    } else if (output) {
        x = -1;
        y = -1;
    }
    send_event(a, ISLAND_EV_LEAVE, x, y, 0);
}

static void pointer_motion(void *data, struct wl_pointer *pointer, uint32_t time,
                           wl_fixed_t sx, wl_fixed_t sy) {
    (void)pointer; (void)time;
    struct app *a = data;
    a->last_x = wl_fixed_to_int(sx);
    a->last_y = wl_fixed_to_int(sy);
    send_event(a, ISLAND_EV_MOVE, a->last_x, a->last_y, 0);
}

static void pointer_button(void *data, struct wl_pointer *pointer, uint32_t serial,
                           uint32_t time, uint32_t button, uint32_t state) {
    (void)pointer; (void)serial; (void)time;
    struct app *a = data;
    int pressed = (state == WL_POINTER_BUTTON_STATE_PRESSED);
    if (button == 0x110) {
        send_event(a, pressed ? ISLAND_EV_LEFT_DOWN : ISLAND_EV_LEFT_UP,
                   a->last_x, a->last_y, 0);
    } else if (button == 0x111) {
        send_event(a, pressed ? ISLAND_EV_RIGHT_DOWN : ISLAND_EV_RIGHT_UP,
                   a->last_x, a->last_y, 0);
    }
}

static void pointer_axis(void *data, struct wl_pointer *pointer, uint32_t time,
                         uint32_t axis, wl_fixed_t value) {
    (void)pointer; (void)time;
    if (axis != WL_POINTER_AXIS_VERTICAL_SCROLL) return;
    struct app *a = data;
    double v = wl_fixed_to_double(value);
    if (v == 0.0) return;
    int delta = (v < 0.0) ? 120 : -120;
    send_event(a, ISLAND_EV_WHEEL, a->last_x, a->last_y, delta);
}

static void pointer_frame(void *data, struct wl_pointer *pointer) {
    (void)data; (void)pointer;
}
static void pointer_axis_source(void *data, struct wl_pointer *pointer, uint32_t axis_source) {
    (void)data; (void)pointer; (void)axis_source;
}
static void pointer_axis_stop(void *data, struct wl_pointer *pointer, uint32_t time, uint32_t axis) {
    (void)data; (void)pointer; (void)time; (void)axis;
}
static void pointer_axis_discrete(void *data, struct wl_pointer *pointer, uint32_t axis, int32_t discrete) {
    (void)data; (void)pointer; (void)axis; (void)discrete;
}
static void pointer_axis_value120(void *data, struct wl_pointer *pointer, uint32_t axis, int32_t value120) {
    (void)data; (void)pointer; (void)axis; (void)value120;
}
static void pointer_axis_relative_direction(void *data, struct wl_pointer *pointer, uint32_t axis, uint32_t direction) {
    (void)data; (void)pointer; (void)axis; (void)direction;
}
static void pointer_warp(void *data, struct wl_pointer *pointer, wl_fixed_t sx, wl_fixed_t sy) {
    (void)data; (void)pointer; (void)sx; (void)sy;
}

static const struct wl_pointer_listener pointer_listener = {
    .enter = pointer_enter,
    .leave = pointer_leave,
    .motion = pointer_motion,
    .button = pointer_button,
    .axis = pointer_axis,
    .frame = pointer_frame,
    .axis_source = pointer_axis_source,
    .axis_stop = pointer_axis_stop,
    .axis_discrete = pointer_axis_discrete,
    .axis_value120 = pointer_axis_value120,
    .axis_relative_direction = pointer_axis_relative_direction,
    .warp = pointer_warp,
};

static void seat_capabilities(void *data, struct wl_seat *seat, uint32_t caps) {
    struct app *a = data;
    if ((caps & WL_SEAT_CAPABILITY_POINTER) && !a->pointer) {
        a->pointer = wl_seat_get_pointer(seat);
        if (a->pointer) wl_pointer_add_listener(a->pointer, &pointer_listener, a);
    } else if (!(caps & WL_SEAT_CAPABILITY_POINTER) && a->pointer) {
        wl_pointer_destroy(a->pointer);
        a->pointer = NULL;
    }
}

static void seat_name(void *data, struct wl_seat *seat, const char *name) {
    (void)data; (void)seat; (void)name;
}

static void output_geometry(void *data, struct wl_output *output, int32_t x, int32_t y,
                            int32_t physical_width, int32_t physical_height,
                            int32_t subpixel, const char *make, const char *model,
                            int32_t transform) {
    struct app *a = data;
    for (int i = 0; i < a->output_count; i++) {
        if (a->outputs[i].wl == output) {
            a->outputs[i].x = x;
            a->outputs[i].y = y;
            break;
        }
    }
    if (x == 0 && y == 0) a->output = output;
    (void)physical_width; (void)physical_height; (void)subpixel;
    (void)make; (void)model; (void)transform;
}
static void output_mode(void *data, struct wl_output *output, uint32_t flags,
                        int32_t width, int32_t height, int32_t refresh) {
    (void)flags; (void)refresh;
    struct app *a = data;
    for (int i = 0; i < a->output_count; i++) {
        if (a->outputs[i].wl == output) {
            a->outputs[i].w = width;
            a->outputs[i].h = height;
            break;
        }
    }
}
static void output_done(void *data, struct wl_output *output) {
    (void)data; (void)output;
}
static void output_scale(void *data, struct wl_output *output, int32_t factor) {
    (void)data; (void)output; (void)factor;
}
static void output_name(void *data, struct wl_output *output, const char *name) {
    (void)data; (void)output; (void)name;
}
static void output_description(void *data, struct wl_output *output, const char *description) {
    (void)data; (void)output; (void)description;
}

static const struct wl_output_listener output_listener = {
    .geometry = output_geometry,
    .mode = output_mode,
    .done = output_done,
    .scale = output_scale,
    .name = output_name,
    .description = output_description,
};

static const struct wl_seat_listener seat_listener = {
    .capabilities = seat_capabilities,
    .name = seat_name,
};

static void registry_global(void *data, struct wl_registry *registry, uint32_t name,
                            const char *interface, uint32_t version) {
    struct app *a = data;
    if (strcmp(interface, wl_compositor_interface.name) == 0) {
        uint32_t v = version < 4 ? version : 4;
        a->compositor = wl_registry_bind(registry, name, &wl_compositor_interface, v);
    } else if (strcmp(interface, wl_shm_interface.name) == 0) {
        a->shm = wl_registry_bind(registry, name, &wl_shm_interface, 1);
    } else if (strcmp(interface, wl_seat_interface.name) == 0) {
        uint32_t v = version < 5 ? version : 5;
        a->seat = wl_registry_bind(registry, name, &wl_seat_interface, v);
        wl_seat_add_listener(a->seat, &seat_listener, a);
    } else if (strcmp(interface, wl_output_interface.name) == 0 && a->output_count < 8) {
        uint32_t v = version < 4 ? version : 4;
        struct wl_output *output = wl_registry_bind(registry, name, &wl_output_interface, v);
        a->outputs[a->output_count++].wl = output;
        if (!a->output) a->output = output;
        wl_output_add_listener(output, &output_listener, a);
    } else if (strcmp(interface, zwlr_layer_shell_v1_interface.name) == 0) {
        uint32_t v = version < 4 ? version : 4;
        a->layer_shell = wl_registry_bind(registry, name,
                                          &zwlr_layer_shell_v1_interface, v);
    }
}

static void registry_global_remove(void *data, struct wl_registry *registry, uint32_t name) {
    (void)data; (void)registry; (void)name;
}

static const struct wl_registry_listener registry_listener = {
    .global = registry_global,
    .global_remove = registry_global_remove,
};

static int query_cursor(struct app *a, int *root_x, int *root_y) {
    const char *sig = getenv("HYPRLAND_INSTANCE_SIGNATURE");
    const char *runtime = getenv("XDG_RUNTIME_DIR");
    if (sig && *sig && runtime && *runtime) {
        char path[PATH_MAX];
        snprintf(path, sizeof(path), "%s/hypr/%s/.socket.sock", runtime, sig);
        int fd = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
        if (fd >= 0) {
            struct sockaddr_un addr;
            memset(&addr, 0, sizeof(addr));
            addr.sun_family = AF_UNIX;
            int path_len = snprintf(addr.sun_path, sizeof(addr.sun_path), "%s", path);
            int ok = path_len > 0 && path_len < (int)sizeof(addr.sun_path) &&
                     connect(fd, (struct sockaddr *)&addr, sizeof(addr)) == 0;
            const char request[] = "j/cursorpos";
            char response[128];
            ssize_t n = ok ? send(fd, request, sizeof(request) - 1, MSG_NOSIGNAL) : -1;
            if (n == (ssize_t)(sizeof(request) - 1)) {
                n = recv(fd, response, sizeof(response) - 1, 0);
                if (n > 0) {
                    response[n] = 0;
                    int x, y;
                    char *x_field = strstr(response, "\"x\"");
                    char *y_field = strstr(response, "\"y\"");
                    if (x_field && y_field &&
                        sscanf(x_field + 3, " : %d", &x) == 1 &&
                        sscanf(y_field + 3, " : %d", &y) == 1) {
                        close(fd);
                        *root_x = x;
                        *root_y = y;
                        return 1;
                    }
                }
            }
            close(fd);
        }
    }

    if (!a->xdisplay) return 0;
    Window root = DefaultRootWindow(a->xdisplay);
    Window child;
    int win_x, win_y;
    unsigned mask;
    if (!XQueryPointer(a->xdisplay, root, &root, &child,
                       root_x, root_y, &win_x, &win_y, &mask)) return 0;
    return 1;
}

static struct wl_output *output_at_cursor(struct app *a) {
    int root_x, root_y;
    if (!query_cursor(a, &root_x, &root_y)) return a->output;
    for (int i = 0; i < a->output_count; i++) {
        struct output_info *info = &a->outputs[i];
        if (info->w > 0 && info->h > 0 &&
            root_x >= info->x && root_y >= info->y &&
            root_x < info->x + info->w && root_y < info->y + info->h) {
            return info->wl;
        }
    }
    return a->output;
}

static struct output_info *output_info_for_cursor(struct app *a, int root_x, int root_y) {
    for (int i = 0; i < a->output_count; i++) {
        struct output_info *info = &a->outputs[i];
        if (info->w > 0 && info->h > 0 &&
            root_x >= info->x && root_y >= info->y &&
            root_x < info->x + info->w && root_y < info->y + info->h) {
            return info;
        }
    }
    return NULL;
}

static void poll_x11_pointer(struct app *a) {
    if (!a->shared) return;

    int root_x, root_y;
    if (!query_cursor(a, &root_x, &root_y)) return;

    struct output_info *output = output_info_for_cursor(a, root_x, root_y);
    if (!output || output->wl != a->output) return;

    int x = root_x - output->x;
    int y = root_y - output->y;
    int frame_x = a->shared->frame_x;
    int frame_y = a->shared->frame_y;
    int frame_w = (int)a->shared->frame_w;
    int frame_h = (int)a->shared->frame_h;
    int inside = a->shared->visible && frame_w > 0 && frame_h > 0 &&
                 x >= frame_x && y >= frame_y &&
                 x < frame_x + frame_w && y < frame_y + frame_h;
    int moved = x != a->last_x || y != a->last_y;

    if (inside && (!a->pointer_entered || moved)) {
        send_event(a, ISLAND_EV_MOVE, x, y, 0);
        a->pointer_entered = 1;
    } else if (!inside && a->pointer_entered) {
        send_event(a, ISLAND_EV_LEAVE, x, y, 0);
        a->pointer_entered = 0;
    }

    a->last_x = x;
    a->last_y = y;
}

/* ---------------- setup ---------------- */

static struct island_shared *open_shared(void) {
    const char *rt = getenv("XDG_RUNTIME_DIR");
    if (!rt || !*rt) rt = "/tmp";
    char path[PATH_MAX];
    snprintf(path, sizeof(path), "%s/auvalys-island-%d.shm", rt, (int)getuid());
    int fd = open(path, O_RDWR | O_CLOEXEC);
    if (fd < 0) return NULL;
    struct stat st;
    if (fstat(fd, &st) != 0 ||
        (size_t)st.st_size < sizeof(struct island_shared)) {
        close(fd);
        return NULL;
    }
    void *m = mmap(NULL, sizeof(struct island_shared),
                   PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    close(fd);
    if (m == MAP_FAILED) return NULL;
    return m;
}

static int open_fifo(void) {
    const char *rt = getenv("XDG_RUNTIME_DIR");
    if (!rt || !*rt) rt = "/tmp";
    char path[PATH_MAX];
    snprintf(path, sizeof(path), "%s/auvalys-island-%d.in", rt, (int)getuid());
    return open(path, O_WRONLY | O_NONBLOCK | O_CLOEXEC);
}

static int create_buffers(struct app *a) {
    int fd = memfd_create("auvalys-island", MFD_CLOEXEC);
    if (fd < 0) return -1;
    if (ftruncate(fd, (off_t)(BUFFER_BYTES * 2)) != 0) {
        close(fd);
        return -1;
    }
    uint8_t *map = mmap(NULL, BUFFER_BYTES * 2, PROT_READ | PROT_WRITE,
                        MAP_SHARED, fd, 0);
    if (map == MAP_FAILED) {
        close(fd);
        return -1;
    }
    memset(map, 0, BUFFER_BYTES * 2);
    struct wl_shm_pool *pool = wl_shm_create_pool(a->shm, fd, (int)(BUFFER_BYTES * 2));
    if (!pool) {
        munmap(map, BUFFER_BYTES * 2);
        close(fd);
        return -1;
    }
    for (int i = 0; i < 2; i++) {
        a->buffers[i].data = map + BUFFER_BYTES * (size_t)i;
        a->buffers[i].wl = wl_shm_pool_create_buffer(
            pool, (int)(BUFFER_BYTES * (size_t)i),
            CANVAS_W, CANVAS_H, CANVAS_W * 4, WL_SHM_FORMAT_ARGB8888);
        if (!a->buffers[i].wl) {
            wl_shm_pool_destroy(pool);
            close(fd);
            return -1;
        }
        wl_buffer_add_listener(a->buffers[i].wl, &buffer_listener, &a->buffers[i]);
    }
    wl_shm_pool_destroy(pool);
    close(fd);
    return 0;
}

static int bind_layer_surface(struct app *a, struct wl_output *output) {
    if (a->layer_surface) zwlr_layer_surface_v1_destroy(a->layer_surface);
    if (a->surface) wl_surface_destroy(a->surface);
    if (a->layer_surface || a->surface) wl_display_roundtrip(a->display);
    a->layer_surface = NULL;
    a->surface = NULL;
    a->configured = 0;
    a->displayed = 0;
    a->display_rect = (struct rect){0, 0, 0, 0, 0};
    a->has_seq = 0;
    a->pointer_entered = 0;
    for (int i = 0; i < 2; i++) {
        a->buffers[i].busy = 0;
        a->buffers[i].last = (struct rect){0, 0, 0, 0, 0};
    }

    a->surface = wl_compositor_create_surface(a->compositor);
    if (!a->surface) return -1;
    a->layer_surface = zwlr_layer_shell_v1_get_layer_surface(
        a->layer_shell, a->surface, output,
        ZWLR_LAYER_SHELL_V1_LAYER_OVERLAY, "auvalys-island");
    if (!a->layer_surface) return -1;
    zwlr_layer_surface_v1_add_listener(a->layer_surface, &layer_listener, a);
    zwlr_layer_surface_v1_set_size(a->layer_surface, CANVAS_W, CANVAS_H);
    zwlr_layer_surface_v1_set_anchor(a->layer_surface,
        ZWLR_LAYER_SURFACE_V1_ANCHOR_TOP | ZWLR_LAYER_SURFACE_V1_ANCHOR_LEFT);
    zwlr_layer_surface_v1_set_exclusive_zone(a->layer_surface, -1);
    zwlr_layer_surface_v1_set_keyboard_interactivity(
        a->layer_surface, ZWLR_LAYER_SURFACE_V1_KEYBOARD_INTERACTIVITY_NONE);
    wl_surface_commit(a->surface);
    if (wl_display_roundtrip(a->display) < 0 || !a->configured) return -1;
    a->output = output;
    return 0;
}

static int setup_wayland(struct app *a) {
    a->display = wl_display_connect(NULL);
    if (!a->display) return -1;
    a->xdisplay = XOpenDisplay(NULL);
    a->registry = wl_display_get_registry(a->display);
    wl_registry_add_listener(a->registry, &registry_listener, a);
    if (wl_display_roundtrip(a->display) < 0) return -1;
    if (!a->compositor || !a->shm || !a->layer_shell) return -1;

    if (bind_layer_surface(a, output_at_cursor(a)) != 0) return -1;
    if (create_buffers(a) != 0) return -1;
    return 0;
}

static int dispatch_events(struct app *a, int timeout_ms) {
    struct wl_display *d = a->display;
    while (wl_display_prepare_read(d) != 0) {
        if (wl_display_dispatch_pending(d) < 0) return -1;
    }
    if (wl_display_flush(d) < 0 && errno != EAGAIN) {
        wl_display_cancel_read(d);
        return -1;
    }
    struct pollfd pfd = { .fd = wl_display_get_fd(d), .events = POLLIN };
    int r = poll(&pfd, 1, timeout_ms);
    if (r > 0 && (pfd.revents & POLLIN)) {
        if (wl_display_read_events(d) < 0) return -1;
    } else {
        wl_display_cancel_read(d);
        if (r < 0 && errno != EINTR) return -1;
    }
    if (wl_display_dispatch_pending(d) < 0) return -1;
    if (r > 0 && (pfd.revents & (POLLERR | POLLHUP))) return -1;
    return 0;
}

int main(void) {
    signal(SIGPIPE, SIG_IGN);
    struct app a;
    memset(&a, 0, sizeof(a));
    a.running = 1;
    a.fifo = -1;
    a.shared = open_shared();
    if (!a.shared) return 1;
    if (a.shared->magic != ISLAND_SHM_MAGIC) return 1;
    a.shared->client_pid = (int32_t)getpid();

    a.tmp = malloc(BUFFER_BYTES);
    if (!a.tmp) return 1;
    a.fifo = open_fifo();
    if (setup_wayland(&a) != 0) {
        if (a.shared->client_pid == (int32_t)getpid()) a.shared->client_pid = 0;
        return 1;
    }

    int32_t app_pid = a.shared->app_pid;
    long last_check = 0;
    while (a.running) {
        if (dispatch_events(&a, 8) < 0) break;

        struct wl_output *cursor_output = output_at_cursor(&a);
        if (cursor_output && cursor_output != a.output) {
            if (bind_layer_surface(&a, cursor_output) != 0) break;
        }
        poll_x11_pointer(&a);

        struct rect r;
        int visible = 0;
        uint32_t seq = 0;
        int snap = snapshot_header(&a, &r, &visible, &seq);
        if (snap < 0) break;
        if (snap > 0 && (!a.has_seq || seq != a.last_seq)) {
            int done = 0;
            if (!visible) {
                done = hide_frame(&a);
            } else if (r.valid) {
                int res = show_frame(&a, r, seq);
                if (res < 0) {
                    /* Writer changed mid-copy; retry on next tick. */
                    done = 0;
                } else {
                    done = res;
                }
            } else {
                done = hide_frame(&a);
            }
            if (done) {
                a.last_seq = seq;
                a.has_seq = 1;
            }
            if (wl_display_flush(a.display) < 0 && errno != EAGAIN) break;
        }

        struct timespec ts;
        clock_gettime(CLOCK_MONOTONIC, &ts);
        long now = ts.tv_sec * 1000 + ts.tv_nsec / 1000000;
        if (now - last_check >= 150) {
            last_check = now;
            int32_t pid = a.shared->app_pid;
            if (pid != app_pid) app_pid = pid;
            if (!pid_alive(app_pid)) break;
        }
    }

    if (a.shared->client_pid == (int32_t)getpid()) a.shared->client_pid = 0;
    if (a.pointer) wl_pointer_destroy(a.pointer);
    if (a.seat) wl_seat_destroy(a.seat);
    if (a.layer_surface) zwlr_layer_surface_v1_destroy(a.layer_surface);
    if (a.surface) wl_surface_destroy(a.surface);
    if (a.layer_shell) zwlr_layer_shell_v1_destroy(a.layer_shell);
    for (int i = 0; i < a.output_count; i++) {
        if (a.outputs[i].wl) wl_output_destroy(a.outputs[i].wl);
    }
    if (a.shm) wl_shm_destroy(a.shm);
    if (a.compositor) wl_compositor_destroy(a.compositor);
    if (a.registry) wl_registry_destroy(a.registry);
    if (a.display) wl_display_disconnect(a.display);
    if (a.xdisplay) XCloseDisplay(a.xdisplay);
    if (a.fifo >= 0) close(a.fifo);
    free(a.tmp);
    return 0;
}
