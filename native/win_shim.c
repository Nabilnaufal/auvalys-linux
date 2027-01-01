#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>
#include <strings.h>
#include <ctype.h>
#include <unistd.h>
#include <errno.h>
#include <pthread.h>
#include <time.h>
#include <sys/time.h>
#include <sys/stat.h>
#include <sys/file.h>
#include <sys/sysinfo.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <fcntl.h>
#include <signal.h>
#include <dirent.h>
#include <wchar.h>
#include <dlfcn.h>
#include <limits.h>
#include <sys/mman.h>

#include "island.h"

typedef uint32_t DWORD;
typedef int32_t LONG;
typedef uint32_t ULONG;
typedef uint16_t WORD;
typedef uint8_t BYTE;
typedef uint32_t UINT;
typedef int BOOL;
typedef void *HANDLE;
typedef void *HWND;
typedef void *HDC;
typedef void *HGDIOBJ;
typedef void *HMODULE;
typedef void *HKEY;
typedef void *LPVOID;
typedef const wchar_t *LPCWSTR;
typedef wchar_t *LPWSTR;

#define GDI_DC_MAGIC 0x47444331u
#define GDI_DIB_MAGIC 0x47444942u
struct gdi_dib {
    uint32_t magic;
    uint8_t *bits;
    int width;
    int height;
    int stride;
    struct gdi_dib *next;
};
struct gdi_dc {
    uint32_t magic;
    struct gdi_dib *bmp;
    struct gdi_dc *next;
};
static pthread_mutex_t gdi_mu = PTHREAD_MUTEX_INITIALIZER;
static struct gdi_dc *gdi_dcs = NULL;
static struct gdi_dib *gdi_dibs = NULL;

#define TRUE 1
#define FALSE 0
#define WAIT_OBJECT_0 0
#define WAIT_TIMEOUT 0x102
#define WAIT_FAILED 0xffffffff
#define INFINITE 0xffffffff
#define ERROR_SUCCESS 0
#define ERROR_FILE_NOT_FOUND 2
#define ERROR_MORE_DATA 234
#define E_NOTIMPL 0x80004001
#define E_FAIL 0x80004005

static const char *auvalys_home(void) {
    const char *h = getenv("AUVALYS_HOME");
    if (h && *h) return h;
    h = getenv("XDG_DATA_HOME");
    if (h && *h) return h;
    return NULL;
}

static size_t wlen(const wchar_t *s) { return s ? wcslen(s) : 0; }

static char *w2u8(const wchar_t *w) {
    if (!w) return strdup("");
    size_t n = wcslen(w);
    char *out = malloc(n * 4 + 1);
    if (!out) return strdup("");
    size_t j = 0;
    for (size_t i = 0; i < n; i++) {
        uint32_t c = (uint32_t)w[i];
        if (c < 0x80) out[j++] = (char)c;
        else if (c < 0x800) {
            out[j++] = (char)(0xC0 | (c >> 6));
            out[j++] = (char)(0x80 | (c & 0x3F));
        } else {
            out[j++] = (char)(0xE0 | (c >> 12));
            out[j++] = (char)(0x80 | ((c >> 6) & 0x3F));
            out[j++] = (char)(0x80 | (c & 0x3F));
        }
    }
    out[j] = 0;
    return out;
}

/* ---------------- Linux island bridge (shared memory + input FIFO) ---------------- */

static pthread_mutex_t island_lock = PTHREAD_MUTEX_INITIALIZER;
static struct island_shared *island_shm = NULL;
static int island_fifo = -1;
static int island_ready = 0;
static int island_spawn_tried = 0;
static long island_last_spawn_ms = 0;
static int island_has_frame = 0;
static uint8_t *island_compact_bits = NULL;
static uint32_t island_compact_w = 0, island_compact_h = 0;
static int island_compact_x = 0, island_compact_y = 0;
static uint8_t *island_expanded_bits = NULL;
static uint32_t island_expanded_w = 0, island_expanded_h = 0;
static int island_expanded_x = 0, island_expanded_y = 0;
static int island_force_compact = 0;
static int island_rehover_snapshot = 0;
static void *island_window = NULL;
static void *island_wndproc = NULL;
static volatile int32_t island_cursor_x = 960;
static volatile int32_t island_cursor_y = 540;

struct island_qmsg {
    void *hwnd;
    uint32_t msg;
    uintptr_t wp;
    intptr_t lp;
};
#define ISLAND_QMAX 1024
static struct island_qmsg island_q[ISLAND_QMAX];
static int island_qh = 0, island_qt = 0;
static pthread_mutex_t island_qmu = PTHREAD_MUTEX_INITIALIZER;

struct island_wclass {
    char name[160];
    void *proc;
};
static struct island_wclass island_classes[16];
static int island_nclasses = 0;

static void *island_find_class(const char *name) {
    for (int i = 0; i < island_nclasses; i++) {
        if (strcmp(island_classes[i].name, name) == 0) return island_classes[i].proc;
    }
    return NULL;
}

static void island_paths(char *shm_path, size_t ns, char *fifo_path, size_t nf) {
    const char *rt = getenv("XDG_RUNTIME_DIR");
    if (!rt || !*rt) rt = "/tmp";
    snprintf(shm_path, ns, "%s/auvalys-island-%d.shm", rt, (int)getuid());
    if (fifo_path) snprintf(fifo_path, nf, "%s/auvalys-island-%d.in", rt, (int)getuid());
}

static int island_pid_alive(int32_t pid) {
    if (pid <= 0) return 0;
    if (kill(pid, 0) != 0 && errno != EPERM) return 0;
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

static void island_spawn_client_locked(void) {
    if (!island_shm) return;

    int32_t cp = island_shm->client_pid;
    if (island_pid_alive(cp)) return;

    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    long now = ts.tv_sec * 1000 + ts.tv_nsec / 1000000;
    if (island_spawn_tried && now - island_last_spawn_ms < 2000) return;
    island_spawn_tried = 1;
    island_last_spawn_ms = now;

    if (!getenv("WAYLAND_DISPLAY") && !getenv("WAYLAND_SOCKET")) return;

    char exe[PATH_MAX];
    const char *env = getenv("AUVALYS_ISLAND");
    if (env && *env) {
        snprintf(exe, sizeof(exe), "%s", env);
    } else {
        Dl_info info;
        if (dladdr((void *)&island_spawn_client_locked, &info) && info.dli_fname) {
            char src[PATH_MAX];
            snprintf(src, sizeof(src), "%s", info.dli_fname);
            char *slash = strrchr(src, '/');
            if (slash) *slash = 0;
            snprintf(exe, sizeof(exe), "%s/auvalys-island", src);
        } else {
            snprintf(exe, sizeof(exe), "auvalys-island");
        }
    }
    if (access(exe, X_OK) != 0) return;

    pid_t pid = fork();
    if (pid == 0) {
        int dn = open("/dev/null", O_RDWR);
        if (dn >= 0) {
            dup2(dn, STDIN_FILENO);
            dup2(dn, STDOUT_FILENO);
            dup2(dn, STDERR_FILENO);
            if (dn > 2) close(dn);
        }
        char *argv[] = {exe, NULL};
        execv(exe, argv);
        _exit(127);
    }
}

static void island_ensure_init_locked(void) {
    if (island_ready) return;
    island_ready = 1;

    char shm_path[PATH_MAX], fifo_path[PATH_MAX];
    island_paths(shm_path, sizeof(shm_path), fifo_path, sizeof(fifo_path));

    int fd = open(shm_path, O_CREAT | O_RDWR | O_CLOEXEC, 0600);
    if (fd >= 0) {
        if (ftruncate(fd, (off_t)sizeof(struct island_shared)) == 0) {
            void *m = mmap(NULL, sizeof(struct island_shared),
                           PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
            if (m != MAP_FAILED) {
                island_shm = m;
                struct island_shared *s = island_shm;
                int32_t old_client = (s->magic == ISLAND_SHM_MAGIC) ? s->client_pid : 0;
                s->seq = 0;
                s->magic = ISLAND_SHM_MAGIC;
                s->app_pid = (int32_t)getpid();
                s->client_pid = old_client;
                s->visible = 0;
                s->frame_x = 0;
                s->frame_y = 0;
                s->frame_w = 0;
                s->frame_h = 0;
            }
        }
        close(fd);
    }

    mkfifo(fifo_path, 0600);
    island_fifo = open(fifo_path, O_RDWR | O_NONBLOCK | O_CLOEXEC);
}

static void island_publish_frame(int x, int y, uint32_t w, uint32_t h,
                                 const uint8_t *bits, int stride) {
    if (!bits || !w || !h) return;
    if (island_force_compact && (w > 300 || h > 60)) return;
    if (island_rehover_snapshot && w <= 300 && h <= 60) return;
    pthread_mutex_lock(&island_lock);
    island_ensure_init_locked();
    island_spawn_client_locked();
    if (!island_shm) {
        pthread_mutex_unlock(&island_lock);
        return;
    }

    int sx = 0, sy = 0;
    int dx = x, dy = y;
    if (dx < 0) {
        sx = -dx;
        if ((uint32_t)sx >= w) {
            pthread_mutex_unlock(&island_lock);
            return;
        }
        w -= (uint32_t)sx;
        dx = 0;
    }
    if (dy < 0) {
        sy = -dy;
        if ((uint32_t)sy >= h) {
            pthread_mutex_unlock(&island_lock);
            return;
        }
        h -= (uint32_t)sy;
        dy = 0;
    }
    if ((uint32_t)dx >= ISLAND_CANVAS_W || (uint32_t)dy >= ISLAND_CANVAS_H ||
        w == 0 || h == 0) {
        pthread_mutex_unlock(&island_lock);
        return;
    }
    if ((uint32_t)dx + w > ISLAND_CANVAS_W) w = ISLAND_CANVAS_W - (uint32_t)dx;
    if ((uint32_t)dy + h > ISLAND_CANVAS_H) h = ISLAND_CANVAS_H - (uint32_t)dy;

    if (w <= 300 && h <= 60) {
        size_t bytes = (size_t)w * h * 4;
        uint8_t *copy = realloc(island_compact_bits, bytes);
        if (copy) {
            island_compact_bits = copy;
            for (uint32_t row = 0; row < h; row++) {
                memcpy(copy + (size_t)row * w * 4,
                       bits + (size_t)(sy + (int)row) * (size_t)stride + (size_t)sx * 4,
                       (size_t)w * 4);
            }
            island_compact_w = w;
            island_compact_h = h;
            island_compact_x = dx;
            island_compact_y = dy;
        }
    } else {
        size_t bytes = (size_t)w * h * 4;
        uint8_t *copy = realloc(island_expanded_bits, bytes);
        if (copy) {
            island_expanded_bits = copy;
            for (uint32_t row = 0; row < h; row++) {
                memcpy(copy + (size_t)row * w * 4,
                       bits + (size_t)(sy + (int)row) * (size_t)stride + (size_t)sx * 4,
                       (size_t)w * 4);
            }
            island_expanded_w = w;
            island_expanded_h = h;
            island_expanded_x = dx;
            island_expanded_y = dy;
        }
    }

    struct island_shared *s = island_shm;
    uint32_t seq = s->seq;
    s->seq = seq + 1;
    __sync_synchronize();
    s->frame_x = dx;
    s->frame_y = dy;
    s->frame_w = w;
    s->frame_h = h;
    s->app_pid = (int32_t)getpid();
    s->visible = 1;
    for (uint32_t row = 0; row < h; row++) {
        const uint8_t *src = bits + (size_t)(sy + (int)row) * (size_t)stride +
                             (size_t)sx * 4;
        uint8_t *dst = s->pixels +
                       ((size_t)(dy + (int)row) * ISLAND_CANVAS_W + (size_t)dx) * 4;
        memcpy(dst, src, (size_t)w * 4);
    }
    __sync_synchronize();
    s->seq = seq + 2;
    island_has_frame = 1;
    pthread_mutex_unlock(&island_lock);
}

static void island_restore_compact(void) {
    if (!island_compact_bits || !island_compact_w || !island_compact_h) return;
    pthread_mutex_lock(&island_lock);
    island_ensure_init_locked();
    if (island_shm) {
        struct island_shared *s = island_shm;
        uint32_t seq = s->seq;
        s->seq = seq + 1;
        __sync_synchronize();
        s->frame_x = island_compact_x;
        s->frame_y = island_compact_y;
        s->frame_w = island_compact_w;
        s->frame_h = island_compact_h;
        s->visible = 1;
        for (uint32_t row = 0; row < island_compact_h; row++) {
            memcpy(s->pixels + ((size_t)(island_compact_y + (int)row) * ISLAND_CANVAS_W +
                                (size_t)island_compact_x) * 4,
                   island_compact_bits + (size_t)row * island_compact_w * 4,
                   (size_t)island_compact_w * 4);
        }
        __sync_synchronize();
        s->seq = seq + 2;
    }
    pthread_mutex_unlock(&island_lock);
}

static void island_restore_expanded(void) {
    if (!island_expanded_bits || !island_expanded_w || !island_expanded_h) return;
    pthread_mutex_lock(&island_lock);
    island_ensure_init_locked();
    if (island_shm) {
        struct island_shared *s = island_shm;
        uint32_t seq = s->seq;
        s->seq = seq + 1;
        __sync_synchronize();
        s->frame_x = island_expanded_x;
        s->frame_y = island_expanded_y;
        s->frame_w = island_expanded_w;
        s->frame_h = island_expanded_h;
        s->visible = 1;
        for (uint32_t row = 0; row < island_expanded_h; row++) {
            memcpy(s->pixels + ((size_t)(island_expanded_y + (int)row) * ISLAND_CANVAS_W +
                                (size_t)island_expanded_x) * 4,
                   island_expanded_bits + (size_t)row * island_expanded_w * 4,
                   (size_t)island_expanded_w * 4);
        }
        __sync_synchronize();
        s->seq = seq + 2;
    }
    pthread_mutex_unlock(&island_lock);
}

static void island_queue_message(uint32_t msg, uintptr_t wp, intptr_t lp) {
    if (!island_window) return;
    pthread_mutex_lock(&island_qmu);
    int next = (island_qt + 1) % ISLAND_QMAX;
    if (next != island_qh) {
        island_q[island_qt].hwnd = island_window;
        island_q[island_qt].msg = msg;
        island_q[island_qt].wp = wp;
        island_q[island_qt].lp = lp;
        island_qt = next;
    }
    pthread_mutex_unlock(&island_qmu);
}

static void island_dispatch_queued(void) {
    struct island_qmsg in;
    pthread_mutex_lock(&island_qmu);
    if (island_qh == island_qt) {
        pthread_mutex_unlock(&island_qmu);
        return;
    }
    in = island_q[island_qh];
    island_qh = (island_qh + 1) % ISLAND_QMAX;
    pthread_mutex_unlock(&island_qmu);

    if (!island_wndproc) return;
    typedef long (*wndproc_fn)(void *, uint32_t, uintptr_t, intptr_t);
    ((wndproc_fn)island_wndproc)(in.hwnd ? in.hwnd : island_window,
                                 in.msg, in.wp, in.lp);
}

static void island_drain_input(void) {
    if (island_fifo < 0) return;
    struct island_event evs[64];
    for (;;) {
        ssize_t n = read(island_fifo, evs, sizeof(evs));
        if (n <= 0) break;
        ssize_t count = n / (ssize_t)sizeof(struct island_event);
        for (ssize_t i = 0; i < count; i++) {
            struct island_event *ev = &evs[i];
            if (ev->x >= 0 && ev->y >= 0) {
                island_cursor_x = ev->x;
                island_cursor_y = ev->y;
            }
            int client_x = ev->x;
            int client_y = ev->y;
            if (island_shm) {
                client_x -= island_shm->frame_x;
                client_y -= island_shm->frame_y;
            }
            long lp = ((long)(client_y & 0xffff) << 16) | (long)(client_x & 0xffff);
            switch (ev->type) {
            case ISLAND_EV_MOVE:
                if (island_force_compact) {
                    island_restore_expanded();
                    island_rehover_snapshot = 1;
                }
                island_force_compact = 0;
                island_queue_message(0x0200, 0, lp);
                island_dispatch_queued();
                break;
            case ISLAND_EV_LEFT_DOWN:
                island_queue_message(0x0201, 0x0001, lp);
                island_dispatch_queued();
                break;
            case ISLAND_EV_LEFT_UP:
                island_queue_message(0x0202, 0, lp);
                island_dispatch_queued();
                break;
            case ISLAND_EV_RIGHT_DOWN:
                island_queue_message(0x0204, 0x0002, lp);
                island_dispatch_queued();
                break;
            case ISLAND_EV_RIGHT_UP:
                island_queue_message(0x0205, 0, lp);
                island_dispatch_queued();
                break;
            case ISLAND_EV_LEAVE:
                island_rehover_snapshot = 0;
                island_force_compact = 1;
                island_restore_compact();
                break;
            case ISLAND_EV_WHEEL: {
                uint32_t delta = (uint32_t)(ev->data & 0xffff);
                island_queue_message(0x020A, (uintptr_t)(delta << 16), lp);
                island_dispatch_queued();
                break;
            }
            default:
                break;
            }
        }
        if ((size_t)n < sizeof(evs)) break;
    }
}

/* ---------------- named events / handles ---------------- */

typedef struct Event {
    char name[512];
    int manual;
    int signaled;
    int cross;
    int lock_fd;
    pthread_mutex_t m;
    pthread_cond_t c;
} Event;

static pthread_mutex_t ev_lock = PTHREAD_MUTEX_INITIALIZER;
static Event *events[128];
static int event_count = 0;

#define MAX_HANDLES 512
static void *handles[MAX_HANDLES];

static int handle_register(void *p) {
    pthread_mutex_lock(&ev_lock);
    for (int i = 0; i < MAX_HANDLES; i++) {
        if (!handles[i]) { handles[i] = p; pthread_mutex_unlock(&ev_lock); return i; }
    }
    pthread_mutex_unlock(&ev_lock);
    return -1;
}

static int handle_index(void *p) {
    for (int i = 0; i < MAX_HANDLES; i++) if (handles[i] == p) return i;
    return -1;
}

static void event_dir(char *buf, size_t n) {
    const char *base = getenv("AUVALYS_TMP");
    if (!base || !*base) base = "/tmp";
    snprintf(buf, n, "%s/auvalys-ipc-%d", base, (int)getuid());
}

static unsigned long name_hash(const char *s) {
    unsigned long h = 5381;
    for (; *s; s++) h = h * 33 + (unsigned char)*s;
    return h;
}

static Event *event_get(const char *name) {
    for (int i = 0; i < event_count; i++)
        if (strcmp(events[i]->name, name) == 0) return events[i];
    return NULL;
}

/* creates (or opens) in-process event */
static Event *event_inproc(const char *name, int manual, int initial) {
    pthread_mutex_lock(&ev_lock);
    Event *e = event_get(name);
    if (!e) {
        e = calloc(1, sizeof(Event));
        snprintf(e->name, sizeof(e->name), "%s", name);
        e->manual = manual;
        e->signaled = initial;
        e->lock_fd = -1;
        pthread_mutex_init(&e->m, NULL);
        pthread_cond_init(&e->c, NULL);
        if (event_count < 128) events[event_count++] = e;
    } else if (initial) {
        e->signaled = 1;
    }
    pthread_mutex_unlock(&ev_lock);
    return e;
}

static void *event_new_handle(const char *name, int manual, int initial) {
    Event *e = event_inproc(name, manual, initial);
    if (!e) return NULL;
    handle_register(e);
    return e;
}

/* cross-process presence marker: lock file held for process lifetime */
static int event_lock_file(const char *name, int create) {
    char dir[PATH_MAX], path[PATH_MAX];
    event_dir(dir, sizeof(dir));
    mkdir(dir, 0700);
    char *u = strdup(name);
    snprintf(path, sizeof(path), "%s/%lx.lock", dir, name_hash(u));
    free(u);
    int fd = open(path, O_CREAT | O_RDWR, 0600);
    if (fd < 0) return -1;
    if (flock(fd, LOCK_EX | LOCK_NB) == 0) {
        if (!create) { flock(fd, LOCK_UN); close(fd); return 0; }
        return fd; /* keep locked forever (leaked on purpose) */
    }
    close(fd);
    if (create) return -2; /* already exists */
    return -3; /* exists elsewhere */
}

__attribute__((visibility("default")))
void *OpenEventW(DWORD access, BOOL inherit, LPCWSTR name) {
    (void)access; (void)inherit;
    char *u = w2u8(name);
    pthread_mutex_lock(&ev_lock);
    Event *existing = event_get(u);
    pthread_mutex_unlock(&ev_lock);
    if (existing) return existing;
    int r = event_lock_file(u, 0);
    if (r == -3) {
        Event *e = event_inproc(u, 1, 0);
        e->cross = 1;
        free(u);
        return e;
    }
    free(u);
    return NULL;
}

__attribute__((visibility("default")))
void *CreateEventW(void *attr, BOOL manual, BOOL initial, LPCWSTR name) {
    (void)attr;
    if (!name) return event_new_handle("", manual, initial);
    char *u = w2u8(name);
    int fd = event_lock_file(u, 1);
    Event *e = event_new_handle(u, manual, initial);
    if (e && fd >= 0) e->lock_fd = fd;
    free(u);
    return e;
}

__attribute__((visibility("default")))
BOOL SetEvent(void *h) {
    Event *e = (Event *)h;
    if (!e) return FALSE;
    if (e->cross) {
        char dir[PATH_MAX], path[PATH_MAX];
        event_dir(dir, sizeof(dir));
        mkdir(dir, 0700);
        snprintf(path, sizeof(path), "%s/%lx.sig", dir, name_hash(e->name));
        int fd = open(path, O_CREAT | O_WRONLY | O_TRUNC, 0600);
        if (fd >= 0) { if (write(fd, "1", 1) < 0) {} close(fd); }
        return TRUE;
    }
    pthread_mutex_lock(&e->m);
    e->signaled = 1;
    pthread_cond_broadcast(&e->c);
    pthread_mutex_unlock(&e->m);
    return TRUE;
}

__attribute__((visibility("default")))
BOOL ResetEvent(void *h) {
    Event *e = (Event *)h;
    if (!e) return FALSE;
    pthread_mutex_lock(&e->m);
    e->signaled = 0;
    pthread_mutex_unlock(&e->m);
    return TRUE;
}

static int sig_file_ready(const char *name) {
    char dir[PATH_MAX], path[PATH_MAX];
    event_dir(dir, sizeof(dir));
    snprintf(path, sizeof(path), "%s/%lx.sig", dir, name_hash(name));
    return access(path, F_OK) == 0;
}

static void sig_file_consume(const char *name) {
    char dir[PATH_MAX], path[PATH_MAX];
    event_dir(dir, sizeof(dir));
    snprintf(path, sizeof(path), "%s/%lx.sig", dir, name_hash(name));
    unlink(path);
}

__attribute__((visibility("default")))
DWORD WaitForSingleObject(void *h, DWORD ms) {
    Event *e = (Event *)h;
    if (!e) return WAIT_FAILED;
    if (e->cross) return WAIT_TIMEOUT;
    struct timespec deadline;
    clock_gettime(CLOCK_REALTIME, &deadline);
    if (ms != INFINITE) {
        deadline.tv_sec += ms / 1000;
        deadline.tv_nsec += (long)(ms % 1000) * 1000000L;
        if (deadline.tv_nsec >= 1000000000L) { deadline.tv_sec++; deadline.tv_nsec -= 1000000000L; }
    }
    pthread_mutex_lock(&e->m);
    while (1) {
        if (e->signaled) {
            if (!e->manual) e->signaled = 0;
            pthread_mutex_unlock(&e->m);
            return WAIT_OBJECT_0;
        }
        if (sig_file_ready(e->name)) {
            sig_file_consume(e->name);
            if (e->manual) e->signaled = 1;
            else { pthread_mutex_unlock(&e->m); return WAIT_OBJECT_0; }
        }
        if (ms == INFINITE) {
            struct timespec tick;
            clock_gettime(CLOCK_REALTIME, &tick);
            tick.tv_nsec += 100000000L;
            if (tick.tv_nsec >= 1000000000L) { tick.tv_sec++; tick.tv_nsec -= 1000000000L; }
            pthread_cond_timedwait(&e->c, &e->m, &tick);
        } else {
            int r = pthread_cond_timedwait(&e->c, &e->m, &deadline);
            if (r == ETIMEDOUT) {
                if (sig_file_ready(e->name)) {
                    sig_file_consume(e->name);
                    pthread_mutex_unlock(&e->m);
                    return WAIT_OBJECT_0;
                }
                pthread_mutex_unlock(&e->m);
                return WAIT_TIMEOUT;
            }
        }
    }
}

__attribute__((visibility("default")))
DWORD WaitForMultipleObjects(DWORD count, const void **hs, BOOL waitAll, DWORD ms) {
    (void)waitAll;
    if (count == 0) return WAIT_FAILED;
    for (DWORD i = 0; i < count; i++) {
        DWORD r = WaitForSingleObject((void *)hs[i], 0);
        if (r == WAIT_OBJECT_0) return i;
    }
    if (ms == 0) return WAIT_TIMEOUT;
    usleep((ms == INFINITE ? 100 : ms) * 1000);
    return WAIT_TIMEOUT;
}

__attribute__((visibility("default")))
BOOL CloseHandle(void *h) {
    if (!h) return FALSE;
    if ((intptr_t)h == -1) return TRUE;
    int idx = handle_index(h);
    if (idx >= 0) handles[idx] = NULL;
    return TRUE;
}

__attribute__((visibility("default")))
void *LocalFree(void *p) { free(p); return NULL; }

__attribute__((visibility("default")))
void *GetCurrentProcess(void) { return (void *)(intptr_t)-1; }

__attribute__((visibility("default")))
DWORD GetCurrentProcessId(void) { return (DWORD)getpid(); }

__attribute__((visibility("default")))
DWORD GetCurrentThreadId(void) { return (DWORD)(uintptr_t)pthread_self(); }

__attribute__((visibility("default")))
void *GetCurrentThread(void) { return (void *)(intptr_t)-2; }

__attribute__((visibility("default")))
int SetProcessWorkingSetSize(void *proc, size_t min, size_t max) {
    (void)proc; (void)min; (void)max; return 1;
}

static uint64_t mono_ms(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000ULL + ts.tv_nsec / 1000000ULL;
}

__attribute__((visibility("default")))
DWORD GetTickCount(void) { return (DWORD)mono_ms(); }
__attribute__((visibility("default")))
uint64_t GetTickCount64(void) { return mono_ms(); }

__attribute__((visibility("default")))
BOOL QueryPerformanceCounter(int64_t *out) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    if (out) *out = (int64_t)ts.tv_sec * 1000000000LL + ts.tv_nsec;
    return 1;
}
__attribute__((visibility("default")))
BOOL QueryPerformanceFrequency(int64_t *out) {
    if (out) *out = 1000000000LL;
    return 1;
}

__attribute__((visibility("default")))
BOOL GlobalMemoryStatusEx(void *m) {
    if (!m) return FALSE;
    struct sysinfo si;
    memset(&si, 0, sizeof(si));
    sysinfo(&si);
    uint64_t total = (uint64_t)si.totalram * si.mem_unit;
    uint64_t freeb = (uint64_t)si.freeram * si.mem_unit;
    uint64_t avail = (uint64_t)si.freeram * si.mem_unit + (uint64_t)si.bufferram * si.mem_unit;
    BYTE *b = m;
    *(DWORD *)(b + 0) = 64;
    *(DWORD *)(b + 4) = total ? (DWORD)((total - avail) * 100 / total) : 0;
    *(uint64_t *)(b + 8) = total;
    *(uint64_t *)(b + 16) = avail;
    uint64_t swap_total = (uint64_t)si.totalswap * si.mem_unit;
    uint64_t swap_free = (uint64_t)si.freeswap * si.mem_unit;
    *(uint64_t *)(b + 24) = total + swap_total;
    *(uint64_t *)(b + 32) = avail + swap_free;
    *(uint64_t *)(b + 40) = (uint64_t)1 << 43;
    *(uint64_t *)(b + 48) = (uint64_t)1 << 42;
    *(uint64_t *)(b + 56) = 0;
    return TRUE;
}

__attribute__((visibility("default")))
BOOL GetSystemPowerStatus(void *s) {
    if (!s) return FALSE;
    BYTE *b = s;
    memset(b, 0, 12);
    b[0] = 1;    /* AC line online */
    b[1] = 128;  /* no system battery */
    b[2] = 100;  /* battery percent */
    b[3] = 1;    /* high performance? */
    return TRUE;
}

__attribute__((visibility("default")))
void *CreateWaitableTimerExW(void *attr, LPCWSTR name, DWORD flags, DWORD access) {
    (void)attr; (void)name; (void)flags; (void)access;
    return NULL; /* callers fall back to Java sleep */
}
__attribute__((visibility("default")))
BOOL SetWaitableTimer(void *h, void *due, LONG period, void *cb, void *arg, BOOL resume) {
    (void)h; (void)due; (void)period; (void)cb; (void)arg; (void)resume;
    return FALSE;
}

__attribute__((visibility("default")))
void *GetModuleHandleW(LPCWSTR name) {
    (void)name;
    static int fake = 1;
    return &fake;
}

__attribute__((visibility("default")))
void *GetModuleHandleA(const char *name) { (void)name; return GetModuleHandleW(NULL); }

__attribute__((visibility("default")))
DWORD GetModuleFileNameW(void *mod, LPWSTR buf, DWORD size) {
    (void)mod;
    if (!buf || !size) return 0;
    char exe[PATH_MAX];
    ssize_t n = readlink("/proc/self/exe", exe, sizeof(exe) - 1);
    if (n <= 0) return 0;
    exe[n] = 0;
    DWORD i = 0;
    for (; exe[i] && i + 1 < size; i++) buf[i] = (wchar_t)(unsigned char)exe[i];
    buf[i] = 0;
    return i;
}

__attribute__((visibility("default")))
DWORD GetLastError(void) { return 0; }
__attribute__((visibility("default")))
void SetLastError(DWORD e) { (void)e; }

__attribute__((visibility("default")))
void Sleep(DWORD ms) { usleep((useconds_t)ms * 1000); }

__attribute__((visibility("default")))
int MulDiv(int a, int b, int c) { return c ? (int)(((long long)a * b) / c) : -1; }

__attribute__((visibility("default")))
void *OpenProcess(DWORD access, BOOL inherit, DWORD pid) { (void)access; (void)inherit; (void)pid; return NULL; }
__attribute__((visibility("default")))
BOOL TerminateProcess(void *h, DWORD code) { (void)h; (void)code; return FALSE; }

__attribute__((visibility("default")))
void *LoadLibraryW(LPCWSTR name) { (void)name; return GetModuleHandleW(NULL); }
__attribute__((visibility("default")))
void *LoadLibraryA(const char *name) { (void)name; return GetModuleHandleW(NULL); }
__attribute__((visibility("default")))
BOOL FreeLibrary(void *m) { (void)m; return TRUE; }
__attribute__((visibility("default")))
void *GetProcAddress(void *m, const char *name) { (void)m; return dlsym(RTLD_DEFAULT, name); }

__attribute__((visibility("default")))
void *VirtualAlloc(void *addr, size_t size, DWORD type, DWORD prot) {
    (void)addr; (void)type; (void)prot; return malloc(size);
}
__attribute__((visibility("default")))
BOOL VirtualFree(void *addr, size_t size, DWORD type) { (void)size; (void)type; free(addr); return TRUE; }

/* file helpers */
static void to_path(const wchar_t *w, char *out, size_t n) {
    char *u = w2u8(w);
    snprintf(out, n, "%s", u);
    free(u);
}
__attribute__((visibility("default")))
BOOL CreateDirectoryW(LPCWSTR path, void *sa) {
    (void)sa; char p[PATH_MAX]; to_path(path, p, sizeof(p));
    if (mkdir(p, 0755) == 0) return TRUE;
    struct stat st;
    return stat(p, &st) == 0 && S_ISDIR(st.st_mode);
}
__attribute__((visibility("default")))
BOOL RemoveDirectoryW(LPCWSTR path) { char p[PATH_MAX]; to_path(path, p, sizeof(p)); return rmdir(p) == 0; }
__attribute__((visibility("default")))
BOOL DeleteFileW(LPCWSTR path) { char p[PATH_MAX]; to_path(path, p, sizeof(p)); return unlink(p) == 0; }
__attribute__((visibility("default")))
DWORD GetFileAttributesW(LPCWSTR path) {
    char p[PATH_MAX]; to_path(path, p, sizeof(p));
    struct stat st;
    if (stat(p, &st) != 0) return 0xffffffffu;
    if (S_ISDIR(st.st_mode)) return 0x10;
    return 0x80;
}
__attribute__((visibility("default")))
BOOL MoveFileExW(LPCWSTR src, LPCWSTR dst, DWORD flags) {
    (void)flags; char a[PATH_MAX], b[PATH_MAX];
    to_path(src, a, sizeof(a)); to_path(dst, b, sizeof(b));
    return rename(a, b) == 0;
}
__attribute__((visibility("default")))
BOOL CopyFileW(LPCWSTR src, LPCWSTR dst, BOOL failif) {
    char a[PATH_MAX], b[PATH_MAX];
    to_path(src, a, sizeof(a)); to_path(dst, b, sizeof(b));
    if (failif && access(b, F_OK) == 0) return FALSE;
    FILE *in = fopen(a, "rb"); if (!in) return FALSE;
    FILE *out = fopen(b, "wb"); if (!out) { fclose(in); return FALSE; }
    char buf[65536]; size_t n;
    while ((n = fread(buf, 1, sizeof(buf), in)) > 0) fwrite(buf, 1, n, out);
    fclose(in); fclose(out); return TRUE;
}
__attribute__((visibility("default")))
DWORD GetFileAttributesExW(LPCWSTR path, int level, void *info) {
    (void)level;
    char p[PATH_MAX]; to_path(path, p, sizeof(p));
    struct stat st;
    if (stat(p, &st) != 0) return 0;
    if (info) {
        BYTE *b = info;
        memset(b, 0, 36);
        *(DWORD *)(b + 0) = (S_ISDIR(st.st_mode) ? 0x10u : 0x80u);
        uint64_t sz = (uint64_t)st.st_size;
        *(uint32_t *)(b + 28) = (uint32_t)(sz >> 32);
        *(uint32_t *)(b + 32) = (uint32_t)sz;
    }
    return 1;
}
__attribute__((visibility("default")))
DWORD GetFileSize(void *h, DWORD *high) {
    if (high) *high = 0;
    int fd = (int)(intptr_t)h;
    off_t cur = lseek(fd, 0, SEEK_CUR);
    off_t end = lseek(fd, 0, SEEK_END);
    lseek(fd, cur, SEEK_SET);
    if (end < 0) return 0xffffffffu;
    if (high) *high = (DWORD)((uint64_t)end >> 32);
    return (DWORD)end;
}
__attribute__((visibility("default")))
void *CreateFileW(LPCWSTR path, DWORD access, DWORD share, void *sa, DWORD disp, DWORD flags, void *tmpl) {
    (void)share; (void)sa; (void)flags; (void)tmpl;
    char p[PATH_MAX]; to_path(path, p, sizeof(p));
    int oflags = O_RDWR;
    if (disp == 2) oflags |= O_CREAT | O_TRUNC;
    else if (disp == 3) oflags |= O_CREAT;
    if ((access & 0x80000000u) && !(access & 0x40000000u)) oflags = O_RDONLY;
    int fd = open(p, oflags, 0644);
    if (fd < 0) return (void *)(intptr_t)-1;
    char key[32];
    snprintf(key, sizeof(key), "%d", fd);
    handle_register((void *)(intptr_t)fd);
    return (void *)(intptr_t)fd;
}
__attribute__((visibility("default")))
BOOL ReadFile(void *h, void *buf, DWORD n, DWORD *nread, void *ov) {
    (void)ov;
    ssize_t r = read((int)(intptr_t)h, buf, n);
    if (r < 0) return FALSE;
    if (nread) *nread = (DWORD)r;
    return TRUE;
}
__attribute__((visibility("default")))
BOOL WriteFile(void *h, const void *buf, DWORD n, DWORD *written, void *ov) {
    (void)ov;
    ssize_t r = write((int)(intptr_t)h, buf, n);
    if (r < 0) return FALSE;
    if (written) *written = (DWORD)r;
    return TRUE;
}
__attribute__((visibility("default")))
DWORD SetFilePointer(void *h, LONG dist, LONG *high, DWORD method) {
    int whence = method == 1 ? SEEK_CUR : method == 2 ? SEEK_END : SEEK_SET;
    off_t r = lseek((int)(intptr_t)h, dist, whence);
    if (r < 0) return 0xffffffffu;
    if (high) *high = (LONG)((uint64_t)r >> 32);
    return (DWORD)r;
}
__attribute__((visibility("default")))
BOOL SetEndOfFile(void *h) { return ftruncate((int)(intptr_t)h, lseek((int)(intptr_t)h, 0, SEEK_CUR)) == 0; }
__attribute__((visibility("default")))
DWORD GetFileType(void *h) { (void)h; return 1; }

/* registry (file backed) */
static void reg_path(char *out, size_t n) {
    const char *p = getenv("AUVALYS_REGISTRY");
    if (p && *p) { snprintf(out, n, "%s", p); return; }
    const char *cfg = getenv("XDG_CONFIG_HOME");
    if (cfg && *cfg) { snprintf(out, n, "%s/auvalys/registry.db", cfg); return; }
    const char *home = getenv("HOME");
    snprintf(out, n, "%s/.config/auvalys/registry.db", home ? home : "/tmp");
}

static const char *root_name(void *hkey) {
    intptr_t h = (intptr_t)hkey;
    if ((uint32_t)h == 0x80000001u) return "HKCU";
    if ((uint32_t)h == 0x80000002u) return "HKLM";
    if ((uint32_t)h == 0x80000000u) return "HKCR";
    return "HKCU";
}

static char *reg_key(void *hkey, LPCWSTR sub, LPCWSTR val) {
    char *s = w2u8(sub);
    char *v = w2u8(val);
    size_t n = strlen(root_name(hkey)) + 1 + strlen(s) + 1 + strlen(v) + 1;
    char *k = malloc(n);
    snprintf(k, n, "%s\\%s\\%s", root_name(hkey), s, v);
    free(s); free(v);
    return k;
}

static int reg_read_file(char **data, size_t *len) {
    char path[PATH_MAX]; reg_path(path, sizeof(path));
    FILE *f = fopen(path, "rb");
    if (!f) { *data = NULL; *len = 0; return 0; }
    fseek(f, 0, SEEK_END);
    long sz = ftell(f);
    fseek(f, 0, SEEK_SET);
    if (sz < 0) sz = 0;
    char *buf = malloc((size_t)sz + 1);
    if (sz > 0 && fread(buf, 1, (size_t)sz, f) != (size_t)sz) { }
    fclose(f);
    *data = buf; *len = (size_t)sz;
    return 1;
}

static int reg_find(const char *data, size_t len, const char *key, const BYTE **val, size_t *vlen) {
    size_t pos = 0;
    while (pos + 8 <= len) {
        uint32_t kl, vl;
        memcpy(&kl, data + pos, 4);
        memcpy(&vl, data + pos + 4, 4);
        pos += 8;
        if (pos + kl + vl > len) break;
        if (kl == strlen(key) && memcmp(data + pos, key, kl) == 0) {
            *val = (const BYTE *)(data + pos + kl);
            *vlen = vl;
            return 1;
        }
        pos += kl + vl;
    }
    return 0;
}

static int reg_write_file(const char *data, size_t len) {
    char path[PATH_MAX]; reg_path(path, sizeof(path));
    char dir[PATH_MAX];
    snprintf(dir, sizeof(dir), "%s", path);
    char *slash = strrchr(dir, '/');
    if (slash) {
        *slash = 0;
        char tmp[PATH_MAX];
        snprintf(tmp, sizeof(tmp), "%s", dir);
        for (char *p = tmp + 1; *p; p++) {
            if (*p == '/') { *p = 0; mkdir(tmp, 0755); *p = '/'; }
        }
        mkdir(tmp, 0755);
    }
    char tmp[PATH_MAX];
    snprintf(tmp, sizeof(tmp), "%s.tmp.%d", path, (int)getpid());
    FILE *f = fopen(tmp, "wb");
    if (!f) return 0;
    if (len) fwrite(data, 1, len, f);
    fclose(f);
    rename(tmp, path);
    return 1;
}

__attribute__((visibility("default")))
LONG RegGetValueW(void *hkey, LPCWSTR sub, LPCWSTR val, DWORD flags, DWORD *type, void *out, DWORD *outlen) {
    (void)type;
    char *key = reg_key(hkey, sub, val);
    char *data; size_t len;
    if (!reg_read_file(&data, &len)) { free(key); return ERROR_FILE_NOT_FOUND; }
    const BYTE *v = NULL; size_t vl = 0;
    int found = reg_find(data, len, key, &v, &vl);
    free(key);
    if (!found) { free(data); return ERROR_FILE_NOT_FOUND; }
    if (flags == 0x10002 || (flags & 0x10000)) {
        /* widen stored UTF-16LE string to wchar_t for JNA getWideString on Linux */
        size_t chars = vl >= 2 ? (vl / 2) : 0;
        if (chars && v[vl - 2] == 0 && v[vl - 1] == 0) chars--;
        size_t need = (chars + 1) * sizeof(wchar_t);
        if (outlen) {
            DWORD cap = *outlen;
            if (!out) { *outlen = (DWORD)need; free(data); return ERROR_SUCCESS; }
            if (cap < need) { *outlen = (DWORD)need; free(data); return ERROR_MORE_DATA; }
            wchar_t *w = out;
            for (size_t i = 0; i < chars; i++) {
                uint16_t c; memcpy(&c, v + i * 2, 2);
                w[i] = (wchar_t)c;
            }
            w[chars] = 0;
            *outlen = (DWORD)need;
        }
        free(data);
        return ERROR_SUCCESS;
    }
    if (type) *type = 1;
    if (outlen) {
        DWORD cap = *outlen;
        if (!out) { *outlen = (DWORD)vl; free(data); return ERROR_SUCCESS; }
        if (cap < vl) { *outlen = (DWORD)vl; free(data); return ERROR_MORE_DATA; }
        if (vl) memcpy(out, v, vl);
        *outlen = (DWORD)vl;
    } else if (out && vl) {
        memcpy(out, v, vl);
    }
    free(data);
    return ERROR_SUCCESS;
}

__attribute__((visibility("default")))
LONG RegSetKeyValueW(void *hkey, LPCWSTR sub, LPCWSTR val, DWORD type, const void *data, DWORD len) {
    (void)type;
    char *key = reg_key(hkey, sub, val);
    char *buf; size_t blen;
    reg_read_file(&buf, &blen);
    size_t klen = strlen(key);
    size_t newlen = blen + 8 + klen + len;
    char *nb = malloc(newlen);
    size_t pos = 0;
    /* copy all entries except matching key */
    size_t p = 0;
    while (p + 8 <= blen) {
        uint32_t kl, vl;
        memcpy(&kl, buf + p, 4); memcpy(&vl, buf + p + 4, 4);
        size_t total = 8 + kl + vl;
        if (p + total > blen) break;
        if (!(kl == klen && memcmp(buf + p + 8, key, kl) == 0)) {
            memcpy(nb + pos, buf + p, total);
            pos += total;
        }
        p += total;
    }
    uint32_t kl32 = (uint32_t)klen, vl32 = len;
    memcpy(nb + pos, &kl32, 4); memcpy(nb + pos + 4, &vl32, 4);
    memcpy(nb + pos + 8, key, klen);
    if (len) memcpy(nb + pos + 8 + klen, data, len);
    reg_write_file(nb, pos + 8 + klen + len);
    free(nb); free(buf); free(key);
    return ERROR_SUCCESS;
}

__attribute__((visibility("default")))
LONG RegDeleteKeyValueW(void *hkey, LPCWSTR sub, LPCWSTR val) {
    char *key = reg_key(hkey, sub, val);
    char *buf; size_t blen;
    if (!reg_read_file(&buf, &blen)) { free(key); return ERROR_FILE_NOT_FOUND; }
    size_t klen = strlen(key);
    char *nb = malloc(blen + 1);
    size_t pos = 0;
    int removed = 0;
    size_t p = 0;
    while (p + 8 <= blen) {
        uint32_t kl, vl;
        memcpy(&kl, buf + p, 4); memcpy(&vl, buf + p + 4, 4);
        size_t total = 8 + kl + vl;
        if (p + total > blen) break;
        if (kl == klen && memcmp(buf + p + 8, key, kl) == 0) { removed = 1; }
        else { memcpy(nb + pos, buf + p, total); pos += total; }
        p += total;
    }
    if (removed) reg_write_file(nb, pos);
    free(nb); free(buf); free(key);
    return removed ? ERROR_SUCCESS : ERROR_FILE_NOT_FOUND;
}

__attribute__((visibility("default")))
LONG RegOpenKeyExW(void *hkey, LPCWSTR sub, DWORD opt, DWORD access, void **out) {
    (void)opt; (void)access;
    if (out) *out = hkey;
    (void)sub;
    return ERROR_SUCCESS;
}
__attribute__((visibility("default")))
LONG RegCloseKey(void *hkey) { (void)hkey; return ERROR_SUCCESS; }
__attribute__((visibility("default")))
LONG RegCreateKeyExW(void *hkey, LPCWSTR sub, DWORD r, LPCWSTR cls, DWORD opt, DWORD access, void *sa, void **out, DWORD *disp) {
    (void)r; (void)cls; (void)opt; (void)access; (void)sa; (void)sub;
    if (out) *out = hkey;
    if (disp) *disp = 1;
    return ERROR_SUCCESS;
}
__attribute__((visibility("default")))
LONG RegSetValueExW(void *hkey, LPCWSTR val, DWORD r, DWORD type, const void *data, DWORD len) {
    (void)r;
    return RegSetKeyValueW(hkey, L"", val, type, data, len);
}
__attribute__((visibility("default")))
LONG RegQueryValueExW(void *hkey, LPCWSTR val, DWORD *r, DWORD *type, void *data, DWORD *len) {
    if (r) *r = 0;
    return RegGetValueW(hkey, L"", val, 0, type, data, len);
}
__attribute__((visibility("default")))
LONG RegDeleteValueW(void *hkey, LPCWSTR val) { return RegDeleteKeyValueW(hkey, L"", val); }
__attribute__((visibility("default")))
LONG RegDeleteTreeW(void *hkey, LPCWSTR sub) { (void)hkey; (void)sub; return ERROR_SUCCESS; }
__attribute__((visibility("default")))
LONG RegDeleteKeyW(void *hkey, LPCWSTR sub) { (void)hkey; (void)sub; return ERROR_SUCCESS; }
__attribute__((visibility("default")))
LONG RegEnumKeyExW(void *hkey, DWORD idx, LPWSTR name, DWORD *len, DWORD *r, LPWSTR cls, DWORD *clen, void *ft) {
    (void)hkey; (void)idx; (void)name; (void)len; (void)r; (void)cls; (void)clen; (void)ft;
    return 259; /* ERROR_NO_MORE_ITEMS */
}
__attribute__((visibility("default")))
LONG RegEnumValueW(void *hkey, DWORD idx, LPWSTR name, DWORD *len, DWORD *r, DWORD *type, BYTE *data, DWORD *dlen) {
    (void)hkey; (void)idx; (void)name; (void)len; (void)r; (void)type; (void)data; (void)dlen;
    return 259;
}

/* crypt32: local reversible copy (Linux has no DPAPI) */
__attribute__((visibility("default")))
BOOL CryptProtectData(const void *in, LPCWSTR desc, const void *entropy, void *reserved, void *prompt, DWORD flags, void *out) {
    (void)desc; (void)entropy; (void)reserved; (void)prompt; (void)flags;
    if (!in || !out) return FALSE;
    const BYTE *ib = in;
    uint32_t cb; memcpy(&cb, ib, 4);
    const BYTE *pb; memcpy(&pb, ib + 8, 8);
    BYTE *copy = malloc(cb ? cb : 1);
    if (cb) memcpy(copy, pb, cb);
    BYTE *ob = out;
    memcpy(ob, &cb, 4);
    memcpy(ob + 8, &copy, 8);
    return TRUE;
}
__attribute__((visibility("default")))
BOOL CryptUnprotectData(const void *in, void *desc, const void *entropy, void *reserved, void *prompt, DWORD flags, void *out) {
    (void)desc; (void)entropy; (void)reserved; (void)prompt; (void)flags;
    return CryptProtectData(in, NULL, NULL, NULL, NULL, 0, out);
}

/* advapi misc */
__attribute__((visibility("default")))
BOOL GetUserNameW(LPWSTR buf, DWORD *size) {
    const char *u = getenv("USER");
    if (!u) u = "user";
    DWORD n = (DWORD)strlen(u);
    if (size) {
        if (*size < n + 1) { *size = n + 1; return FALSE; }
        for (DWORD i = 0; i <= n; i++) buf[i] = (wchar_t)(unsigned char)u[i];
        *size = n + 1;
    }
    return TRUE;
}
__attribute__((visibility("default")))
BOOL GetComputerNameW(LPWSTR buf, DWORD *size) {
    char host[256] = "auvalys";
    gethostname(host, sizeof(host) - 1);
    DWORD n = (DWORD)strlen(host);
    if (size) {
        if (*size < n + 1) { *size = n + 1; return FALSE; }
        for (DWORD i = 0; i <= n; i++) buf[i] = (wchar_t)(unsigned char)host[i];
        *size = n + 1;
    }
    return TRUE;
}
__attribute__((visibility("default")))
BOOL OpenProcessToken(void *p, DWORD acc, void **tok) { (void)p; (void)acc; if (tok) *tok = NULL; return FALSE; }
__attribute__((visibility("default")))
BOOL GetTokenInformation(void *t, int c, void *i, DWORD l, DWORD *r) { (void)t; (void)c; (void)i; (void)l; if (r) *r = 0; return FALSE; }

/* ---------------- ntdll ---------------- */
__attribute__((visibility("default")))
LONG RtlGetVersion(void *info) {
    if (!info) return -1;
    BYTE *b = info;
    *(DWORD *)(b + 0) = 276;
    *(DWORD *)(b + 4) = 10;
    *(DWORD *)(b + 8) = 0;
    *(DWORD *)(b + 12) = 19045;
    *(DWORD *)(b + 16) = 2;
    return 0;
}
__attribute__((visibility("default")))
LONG RtlNtStatusToDosError(LONG s) { return s; }

/* ---------------- user32 ---------------- */
__attribute__((visibility("default")))
BOOL AllowSetForegroundWindow(DWORD pid) { (void)pid; return TRUE; }
__attribute__((visibility("default")))
BOOL GetLastInputInfo(void *info) {
    if (!info) return FALSE;
    BYTE *b = info;
    *(DWORD *)(b + 0) = 8;
    *(DWORD *)(b + 4) = GetTickCount();
    return TRUE;
}
__attribute__((visibility("default")))
BOOL SystemParametersInfoW(DWORD action, DWORD param, void *pv, DWORD winini) {
    (void)action; (void)param; (void)pv; (void)winini;
    return FALSE;
}
__attribute__((visibility("default")))
BOOL MessageBeep(DWORD type) { (void)type; return TRUE; }
__attribute__((visibility("default")))
BOOL ShowWindow(void *h, int cmd) {
    (void)h; (void)cmd;
    /* The virtual layered window is kept alive; frames control visibility. */
    return TRUE;
}
__attribute__((visibility("default")))
BOOL DestroyWindow(void *h) {
    (void)h;
    /* The virtual window stays attached to the original Win32 island. */
    return TRUE;
}
__attribute__((visibility("default")))
BOOL PostMessageW(void *h, DWORD msg, uintptr_t w, intptr_t l) { (void)h; (void)msg; (void)w; (void)l; return TRUE; }
__attribute__((visibility("default")))
BOOL RegisterHotKey(void *h, int id, DWORD mods, DWORD vk) { (void)h; (void)id; (void)mods; (void)vk; return FALSE; }
__attribute__((visibility("default")))
BOOL UnregisterHotKey(void *h, int id) { (void)h; (void)id; return TRUE; }
__attribute__((visibility("default")))
DWORD MsgWaitForMultipleObjectsEx(DWORD n, const void **hs, DWORD ms, DWORD mask, DWORD flags) {
    (void)n; (void)hs; (void)mask; (void)flags;
    DWORD wait = ms;
    if (wait == INFINITE || wait > 16) wait = 16;
    Sleep(wait);
    return 0x102;
}
__attribute__((visibility("default")))
BOOL EnumDisplayMonitors(void *dc, void *clip, void *cb, intptr_t data) {
    (void)dc; (void)clip; (void)data;
    if (cb) {
        typedef BOOL (*MonitorEnumProc)(void *mon, void *hdc, void *rect, intptr_t d);
        /* single full-screen monitor */
        int (*fn)(void *, void *, void *, intptr_t) = (int (*)(void *, void *, void *, intptr_t))cb;
        LONG r[4] = {0, 0, 1920, 1080};
        fn((void *)(intptr_t)1, NULL, r, data);
    }
    return TRUE;
}
__attribute__((visibility("default")))
BOOL GetCursorPos(void *pt) {
    if (!pt) return FALSE;
    LONG *p = pt;
    p[0] = island_cursor_x;
    p[1] = island_cursor_y;
    return TRUE;
}
__attribute__((visibility("default")))
void *GetDC(void *h) { (void)h; return (void *)(intptr_t)1; }
__attribute__((visibility("default")))
void *ReleaseDC(void *h, void *dc) { (void)h; (void)dc; return (void *)(intptr_t)1; }
__attribute__((visibility("default")))
void *MonitorFromPoint(LONG x, LONG y, DWORD flags) { (void)x; (void)y; (void)flags; return (void *)(intptr_t)1; }
__attribute__((visibility("default")))
void *MonitorFromWindow(void *h, DWORD flags) { (void)h; (void)flags; return (void *)(intptr_t)1; }
__attribute__((visibility("default")))
void *MonitorFromRect(void *r, DWORD flags) { (void)r; (void)flags; return (void *)(intptr_t)1; }
__attribute__((visibility("default")))
BOOL GetMonitorInfoW(void *mon, void *info) {
    (void)mon;
    if (!info) return FALSE;
    BYTE *b = info;
    DWORD cb; memcpy(&cb, b, 4);
    LONG rc[4] = {0, 0, 1920, 1080};
    LONG wk[4] = {0, 0, 1920, 1040};
    memcpy(b + 4, rc, 16);
    memcpy(b + 20, wk, 16);
    *(DWORD *)(b + 36) = 1;
    if (cb >= 40 + 64) {
        wchar_t *dev = (wchar_t *)(b + 40);
        const wchar_t *nm = L"\\\\.\\DISPLAY1";
        size_t i = 0;
        for (; nm[i] && (40 + (i + 1) * 4) <= cb; i++) dev[i] = nm[i];
        dev[i] = 0;
    }
    return TRUE;
}
__attribute__((visibility("default")))
DWORD GetWindowThreadProcessId(void *h, DWORD *pid) { (void)h; if (pid) *pid = 0; return 0; }
__attribute__((visibility("default")))
void *GetForegroundWindow(void) { return (void *)(intptr_t)0; }
__attribute__((visibility("default")))
void *GetShellWindow(void) { return (void *)(intptr_t)0; }
__attribute__((visibility("default")))
void *GetDesktopWindow(void) { return (void *)(intptr_t)0; }
__attribute__((visibility("default")))
void *GetActiveWindow(void) { return (void *)(intptr_t)0; }
__attribute__((visibility("default")))
int GetWindowTextW(void *h, LPWSTR buf, int max) { (void)h; if (buf && max > 0) buf[0] = 0; return 0; }
__attribute__((visibility("default")))
int GetWindowTextLengthW(void *h) { (void)h; return 0; }
__attribute__((visibility("default")))
int GetClassNameW(void *h, LPWSTR buf, int max) { (void)h; if (buf && max > 0) buf[0] = 0; return 0; }
__attribute__((visibility("default")))
LONG GetWindowLongW(void *h, int idx) { (void)h; (void)idx; return 0; }
__attribute__((visibility("default")))
intptr_t GetWindowLongPtrW(void *h, int idx) { (void)h; (void)idx; return 0; }
__attribute__((visibility("default")))
LONG SetWindowLongW(void *h, int idx, LONG val) { (void)h; (void)idx; (void)val; return 0; }
__attribute__((visibility("default")))
intptr_t SetWindowLongPtrW(void *h, int idx, intptr_t val) { (void)h; (void)idx; (void)val; return 0; }
__attribute__((visibility("default")))
BOOL GetWindowRect(void *h, void *r) {
    (void)h;
    if (!r) return FALSE;
    LONG *p = r; p[0] = 0; p[1] = 0; p[2] = 1920; p[3] = 1080;
    return TRUE;
}
__attribute__((visibility("default")))
BOOL GetClientRect(void *h, void *r) {
    (void)h;
    if (!r) return FALSE;
    LONG *p = r; p[0] = 0; p[1] = 0; p[2] = 1920; p[3] = 1040;
    return TRUE;
}
__attribute__((visibility("default")))
BOOL SetWindowPos(void *h, void *after, int x, int y, int cx, int cy, DWORD flags) {
    (void)h; (void)after; (void)x; (void)y; (void)cx; (void)cy; (void)flags; return TRUE;
}
__attribute__((visibility("default")))
void *SetCapture(void *h) { (void)h; return NULL; }
__attribute__((visibility("default")))
BOOL ReleaseCapture(void) { return TRUE; }
__attribute__((visibility("default")))
BOOL TrackMouseEvent(void *tme) { (void)tme; return TRUE; }
__attribute__((visibility("default")))
BOOL UpdateLayeredWindow(void *h, void *dst, void *pos, void *size, void *src, void *srcpos, DWORD key, void *blend, DWORD flags) {
    (void)h; (void)dst; (void)key; (void)blend; (void)flags;
    struct gdi_dc *dc = src;
    if (!dc || dc->magic != GDI_DC_MAGIC) return TRUE;
    struct gdi_dib *dib = dc->bmp;
    if (!dib || dib->magic != GDI_DIB_MAGIC) return TRUE;
    int px = pos ? ((LONG *)pos)[0] : 0;
    int py = pos ? ((LONG *)pos)[1] : 0;
    int pw = size ? ((LONG *)size)[0] : dib->width;
    int ph = size ? ((LONG *)size)[1] : dib->height;
    int sx = srcpos ? ((LONG *)srcpos)[0] : 0;
    int sy = srcpos ? ((LONG *)srcpos)[1] : 0;
    if (pw <= 0 || ph <= 0 || sx < 0 || sy < 0 ||
        sx + pw > dib->width || sy + ph > dib->height) {
        if (pw <= 0 || ph <= 0) return TRUE;
        if (sx < 0) sx = 0;
        if (sy < 0) sy = 0;
        if (sx + pw > dib->width) pw = dib->width - sx;
        if (sy + ph > dib->height) ph = dib->height - sy;
        if (pw <= 0 || ph <= 0) return TRUE;
    }
    const uint8_t *bits = dib->bits + (size_t)sy * (size_t)dib->stride +
                          (size_t)sx * 4;
    island_publish_frame(px, py, (uint32_t)pw, (uint32_t)ph, bits, dib->stride);
    return TRUE;
}
__attribute__((visibility("default")))
void *CreateWindowExW(DWORD ex, LPCWSTR cls, LPCWSTR title, DWORD style, int x, int y, int w, int h, void *parent, void *menu, void *inst, void *param) {
    (void)ex; (void)title; (void)style; (void)x; (void)y; (void)w; (void)h;
    (void)parent; (void)menu; (void)inst; (void)param;
    static int fake_win = 2;
    char *name = w2u8(cls);
    void *proc = island_find_class(name);
    free(name);
    if (!proc) return &fake_win;
    island_window = &fake_win;
    island_wndproc = proc;
    island_has_frame = 0;
    return &fake_win;
}
__attribute__((visibility("default")))
intptr_t DefWindowProcW(void *h, DWORD msg, uintptr_t w, intptr_t l) { (void)h; (void)msg; (void)w; (void)l; return 0; }
__attribute__((visibility("default")))
WORD RegisterClassExW(void *wc) {
    if (!wc) return 0;
    uint8_t *b = wc;
    void *proc = NULL;
    memcpy(&proc, b + 8, sizeof(proc));
    LPCWSTR wname = NULL;
    memcpy(&wname, b + 64, sizeof(wname));
    if (!proc || !wname) return 0;
    char *name = w2u8(wname);
    pthread_mutex_lock(&island_lock);
    if (island_nclasses < 16) {
        snprintf(island_classes[island_nclasses].name,
                 sizeof(island_classes[island_nclasses].name), "%s", name);
        island_classes[island_nclasses].proc = proc;
        island_nclasses++;
    }
    pthread_mutex_unlock(&island_lock);
    free(name);
    (void)island_ensure_init_locked;
    return 1;
}
__attribute__((visibility("default")))
BOOL UnregisterClassW(LPCWSTR cls, void *inst) { (void)cls; (void)inst; return TRUE; }
__attribute__((visibility("default")))
intptr_t DispatchMessageW(void *msg) {
    if (!msg || !island_window || !island_wndproc) return 0;
    uint8_t *b = msg;
    void *hwnd = NULL;
    uint32_t m = 0;
    uintptr_t wp = 0;
    intptr_t lp = 0;
    memcpy(&hwnd, b + 0, sizeof(hwnd));
    memcpy(&m, b + 8, sizeof(m));
    memcpy(&wp, b + 16, sizeof(wp));
    memcpy(&lp, b + 24, sizeof(lp));
    typedef long (*wndproc_fn)(void *, uint32_t, uintptr_t, intptr_t);
    wndproc_fn fn = (wndproc_fn)island_wndproc;
    return (intptr_t)fn(hwnd ? hwnd : island_window, m, wp, lp);
}
__attribute__((visibility("default")))
BOOL PeekMessageW(void *msg, void *h, DWORD min, DWORD max, DWORD remove) {
    (void)h; (void)min; (void)max;
    if (!msg) return FALSE;
    island_drain_input();
    struct island_qmsg out;
    int have = 0;
    pthread_mutex_lock(&island_qmu);
    if (island_qh != island_qt) {
        out = island_q[island_qh];
        if (remove) island_qh = (island_qh + 1) % ISLAND_QMAX;
        have = 1;
    }
    pthread_mutex_unlock(&island_qmu);
    if (!have) return FALSE;
    uint8_t *b = msg;
    memset(b, 0, 48);
    memcpy(b + 0, &out.hwnd, sizeof(out.hwnd));
    memcpy(b + 8, &out.msg, sizeof(out.msg));
    memcpy(b + 16, &out.wp, sizeof(out.wp));
    memcpy(b + 24, &out.lp, sizeof(out.lp));
    return TRUE;
}
__attribute__((visibility("default")))
BOOL GetMessageW(void *msg, void *h, DWORD min, DWORD max) {
    (void)h; (void)min; (void)max;
    if (!msg) return -1;
    for (;;) {
        if (PeekMessageW(msg, h, min, max, 1)) return TRUE;
        Sleep(8);
    }
}
__attribute__((visibility("default")))
BOOL TranslateMessage(void *msg) { (void)msg; return TRUE; }
__attribute__((visibility("default")))
void *LoadCursorW(void *inst, LPCWSTR name) { (void)inst; (void)name; return (void *)(intptr_t)1; }
__attribute__((visibility("default")))
void *LoadIconW(void *inst, LPCWSTR name) { (void)inst; (void)name; return (void *)(intptr_t)1; }
__attribute__((visibility("default")))
BOOL SetWindowDisplayAffinity(void *h, DWORD aff) { (void)h; (void)aff; return TRUE; }
__attribute__((visibility("default")))
BOOL GetWindowDisplayAffinity(void *h, DWORD *aff) { (void)h; if (aff) *aff = 0; return TRUE; }
__attribute__((visibility("default")))
void *SetThreadDpiAwarenessContext(void *ctx) { return ctx; }
__attribute__((visibility("default")))
void *RegisterPowerSettingNotification(void *h, const void *guid, DWORD flags) { (void)h; (void)guid; (void)flags; return NULL; }
__attribute__((visibility("default")))
BOOL UnregisterPowerSettingNotification(void *h) { (void)h; return TRUE; }
__attribute__((visibility("default")))
int GetSystemMetrics(int idx) {
    if (idx == 0) return 1920;
    if (idx == 1) return 1080;
    return 0;
}
__attribute__((visibility("default")))
short GetAsyncKeyState(int vk) { (void)vk; return 0; }
__attribute__((visibility("default")))
short GetKeyState(int vk) { (void)vk; return 0; }
__attribute__((visibility("default")))
void keybd_event(BYTE vk, BYTE scan, DWORD flags, uintptr_t extra) { (void)vk; (void)scan; (void)flags; (void)extra; }
__attribute__((visibility("default")))
void *FindWindowW(LPCWSTR cls, LPCWSTR title) { (void)cls; (void)title; return NULL; }
__attribute__((visibility("default")))
void *FindWindowExW(void *p, void *after, LPCWSTR cls, LPCWSTR title) { (void)p; (void)after; (void)cls; (void)title; return NULL; }
__attribute__((visibility("default")))
BOOL EnumWindows(void *cb, intptr_t data) { (void)cb; (void)data; return TRUE; }
__attribute__((visibility("default")))
BOOL IsWindowVisible(void *h) { (void)h; return FALSE; }
__attribute__((visibility("default")))
BOOL IsIconic(void *h) { (void)h; return FALSE; }
__attribute__((visibility("default")))
BOOL SetForegroundWindow(void *h) { (void)h; return TRUE; }
__attribute__((visibility("default")))
BOOL BringWindowToTop(void *h) { (void)h; return TRUE; }
__attribute__((visibility("default")))
BOOL OpenClipboard(void *h) { (void)h; return FALSE; }
__attribute__((visibility("default")))
BOOL CloseClipboard(void) { return TRUE; }
__attribute__((visibility("default")))
BOOL EmptyClipboard(void) { return TRUE; }
__attribute__((visibility("default")))
void *GetClipboardData(DWORD fmt) { (void)fmt; return NULL; }
__attribute__((visibility("default")))
void *SetClipboardData(DWORD fmt, void *mem) { (void)fmt; (void)mem; return NULL; }
__attribute__((visibility("default")))
BOOL IsClipboardFormatAvailable(DWORD fmt) { (void)fmt; return FALSE; }
__attribute__((visibility("default")))
intptr_t CallWindowProcW(void *prev, void *h, DWORD msg, uintptr_t w, intptr_t l) { (void)prev; (void)h; (void)msg; (void)w; (void)l; return 0; }
__attribute__((visibility("default")))
void *SetWindowsHookExW(int id, void *proc, void *mod, DWORD thread) { (void)id; (void)proc; (void)mod; (void)thread; return NULL; }
__attribute__((visibility("default")))
BOOL UnhookWindowsHookEx(void *hook) { (void)hook; return TRUE; }
__attribute__((visibility("default")))
intptr_t CallNextHookEx(void *hook, int code, uintptr_t w, intptr_t l) { (void)hook; (void)code; (void)w; (void)l; return 0; }

/* ---------------- gdi32 ---------------- */
__attribute__((visibility("default")))
void *CreateCompatibleDC(void *dc) {
    (void)dc;
    struct gdi_dc *d = calloc(1, sizeof(*d));
    if (!d) return NULL;
    d->magic = GDI_DC_MAGIC;
    pthread_mutex_lock(&gdi_mu);
    d->next = gdi_dcs;
    gdi_dcs = d;
    pthread_mutex_unlock(&gdi_mu);
    return d;
}
__attribute__((visibility("default")))
BOOL DeleteDC(void *dc) {
    if (!dc) return TRUE;
    pthread_mutex_lock(&gdi_mu);
    struct gdi_dc **pp = &gdi_dcs;
    while (*pp && *pp != dc) pp = &(*pp)->next;
    if (*pp) {
        *pp = (*pp)->next;
        free(dc);
    }
    pthread_mutex_unlock(&gdi_mu);
    return TRUE;
}
__attribute__((visibility("default")))
BOOL DeleteObject(void *obj) {
    if (!obj) return TRUE;
    pthread_mutex_lock(&gdi_mu);
    struct gdi_dib **pp = &gdi_dibs;
    while (*pp && *pp != obj) pp = &(*pp)->next;
    if (*pp) {
        struct gdi_dib *dib = *pp;
        *pp = dib->next;
        for (struct gdi_dc *dc = gdi_dcs; dc; dc = dc->next) {
            if (dc->bmp == dib) dc->bmp = NULL;
        }
        free(dib->bits);
        free(dib);
    }
    pthread_mutex_unlock(&gdi_mu);
    return TRUE;
}
__attribute__((visibility("default")))
void *SelectObject(void *dc, void *obj) {
    struct gdi_dc *d = dc;
    pthread_mutex_lock(&gdi_mu);
    int valid = 0;
    for (struct gdi_dc *it = gdi_dcs; it; it = it->next) {
        if (it == d) { valid = 1; break; }
    }
    if (!valid) {
        pthread_mutex_unlock(&gdi_mu);
        return obj ? obj : (void *)(intptr_t)1;
    }
    struct gdi_dib *found = NULL;
    for (struct gdi_dib *it = gdi_dibs; it; it = it->next) {
        if (it == obj) { found = it; break; }
    }
    struct gdi_dib *old = d->bmp;
    d->bmp = found;
    pthread_mutex_unlock(&gdi_mu);
    return old ? (void *)old : (void *)(intptr_t)1;
}
__attribute__((visibility("default")))
BOOL GdiFlush(void) { return TRUE; }
__attribute__((visibility("default")))
BOOL BitBlt(void *dst, int x, int y, int w, int h, void *src, int sx, int sy, DWORD rop) {
    (void)dst; (void)x; (void)y; (void)w; (void)h; (void)src; (void)sx; (void)sy; (void)rop; return TRUE;
}
__attribute__((visibility("default")))
void *CreateDIBSection(void *dc, void *bmi, DWORD usage, void **bits, void *sec, DWORD off) {
    (void)dc; (void)usage; (void)sec; (void)off;
    int w = 1920, h = 1080;
    if (bmi) {
        int32_t bw = 0, bh = 0;
        memcpy(&bw, (uint8_t *)bmi + 4, 4);
        memcpy(&bh, (uint8_t *)bmi + 8, 4);
        if (bw > 0) w = bw;
        if (bh != 0) h = bh < 0 ? -bh : bh;
    }
    if (w <= 0 || h <= 0 || w > 16384 || h > 16384) return NULL;
    size_t bytes = (size_t)w * (size_t)h * 4;
    uint8_t *mem = calloc(1, bytes);
    if (!mem) return NULL;
    struct gdi_dib *d = calloc(1, sizeof(*d));
    if (!d) { free(mem); return NULL; }
    d->magic = GDI_DIB_MAGIC;
    d->bits = mem;
    d->width = w;
    d->height = h;
    d->stride = w * 4;
    pthread_mutex_lock(&gdi_mu);
    d->next = gdi_dibs;
    gdi_dibs = d;
    pthread_mutex_unlock(&gdi_mu);
    if (bits) *bits = mem;
    return d;
}
__attribute__((visibility("default")))
BOOL StretchBlt(void *dst, int x, int y, int w, int h, void *src, int sx, int sy, int sw, int sh, DWORD rop) {
    (void)dst; (void)x; (void)y; (void)w; (void)h; (void)src; (void)sx; (void)sy; (void)sw; (void)sh; (void)rop; return TRUE;
}
__attribute__((visibility("default")))
void *CreateCompatibleBitmap(void *dc, int w, int h) { (void)dc; (void)w; (void)h; return (void *)(intptr_t)4; }
__attribute__((visibility("default")))
void *CreateBitmap(int w, int h, int planes, int bits, const void *bitsp) { (void)w; (void)h; (void)planes; (void)bits; (void)bitsp; return (void *)(intptr_t)5; }
__attribute__((visibility("default")))
void *CreateSolidBrush(DWORD c) { (void)c; return (void *)(intptr_t)6; }
__attribute__((visibility("default")))
void *CreatePen(int style, int w, DWORD c) { (void)style; (void)w; (void)c; return (void *)(intptr_t)7; }
__attribute__((visibility("default")))
int GetDeviceCaps(void *dc, int idx) { (void)dc; (void)idx; return 96; }
__attribute__((visibility("default")))
void *GetStockObject(int i) { (void)i; return (void *)(intptr_t)8; }
__attribute__((visibility("default")))
void *GetCurrentObject(void *dc, DWORD type) { (void)dc; (void)type; return (void *)(intptr_t)9; }
__attribute__((visibility("default")))
int GetObjectW(void *obj, int sz, void *buf) { (void)obj; (void)sz; (void)buf; return 0; }
__attribute__((visibility("default")))
int SaveDC(void *dc) { (void)dc; return 1; }
__attribute__((visibility("default")))
BOOL RestoreDC(void *dc, int saved) { (void)dc; (void)saved; return TRUE; }
__attribute__((visibility("default")))
BOOL SetStretchBltMode(void *dc, int mode) { (void)dc; (void)mode; return TRUE; }
__attribute__((visibility("default")))
DWORD GetPixel(void *dc, int x, int y) { (void)dc; (void)x; (void)y; return 0; }
__attribute__((visibility("default")))
DWORD SetPixel(void *dc, int x, int y, DWORD c) { (void)dc; (void)x; (void)y; (void)c; return c; }
__attribute__((visibility("default")))
void *CreateRectRgn(int a, int b, int c, int d) { (void)a; (void)b; (void)c; (void)d; return (void *)(intptr_t)10; }
__attribute__((visibility("default")))
int CombineRgn(void *dst, void *a, void *b, int mode) { (void)dst; (void)a; (void)b; (void)mode; return 1; }
__attribute__((visibility("default")))
void *CreateFontW(int h, int w, int e, int o, int wt, DWORD it, DWORD u, DWORD s, DWORD cs, DWORD op, DWORD cp, DWORD q, DWORD p, LPCWSTR f) {
    (void)h; (void)w; (void)e; (void)o; (void)wt; (void)it; (void)u; (void)s; (void)cs; (void)op; (void)cp; (void)q; (void)p; (void)f;
    return (void *)(intptr_t)11;
}

/* ---------------- dwmapi ---------------- */
__attribute__((visibility("default")))
int DwmFlush(void) { return 0; }
__attribute__((visibility("default")))
int DwmGetCompositionTimingInfo(void *h, void *info) { (void)h; (void)info; return E_NOTIMPL; }
__attribute__((visibility("default")))
int DwmSetWindowAttribute(void *h, DWORD attr, const void *val, DWORD sz) { (void)h; (void)attr; (void)val; (void)sz; return 0; }
__attribute__((visibility("default")))
int DwmIsCompositionEnabled(BOOL *en) { if (en) *en = TRUE; return 0; }

/* ---------------- shell32 ---------------- */
__attribute__((visibility("default")))
LONG SHQueryUserNotificationState(DWORD *state) { if (state) *state = 5; return 0; }
__attribute__((visibility("default")))
LONG SHGetKnownFolderPath(const void *id, DWORD flags, void *token, wchar_t **out) {
    (void)id; (void)flags; (void)token;
    if (!out) return E_FAIL;
    const char *base = NULL;
    const char *home = getenv("HOME");
    if (!home) home = "/tmp";
    static char dir[PATH_MAX];
    snprintf(dir, sizeof(dir), "%s/SavedGames", home);
    mkdir(dir, 0755);
    base = dir;
    size_t n = strlen(base);
    wchar_t *w = malloc((n + 1) * sizeof(wchar_t));
    for (size_t i = 0; i <= n; i++) w[i] = (wchar_t)(unsigned char)base[i];
    *out = w;
    return 0;
}
__attribute__((visibility("default")))
void *ILCreateFromPathW(LPCWSTR path) { (void)path; return NULL; }
__attribute__((visibility("default")))
void ILFree(void *pidl) { (void)pidl; }
__attribute__((visibility("default")))
LONG SHOpenFolderAndSelectItems(void *pidl, DWORD n, const void *items, DWORD flags) {
    (void)pidl; (void)n; (void)items; (void)flags; return E_FAIL;
}
/* Bring an already-running browser window to the foreground on Hyprland.
 * xdg-open alone opens the URL in a background tab on another workspace. */
static void hypr_focus_browser(void) {
    if (!getenv("HYPRLAND_INSTANCE_SIGNATURE")) return;
    char desktop[256] = {0};
    FILE *pp = popen("xdg-mime query default x-scheme-handler/https 2>/dev/null", "r");
    if (!pp) return;
    if (fgets(desktop, sizeof(desktop), pp)) desktop[strcspn(desktop, "\r\n")] = 0;
    pclose(pp);
    if (!desktop[0]) return;

    char wmclass[128] = {0};
    const char *home = getenv("HOME");
    char local[PATH_MAX], path[PATH_MAX];
    local[0] = 0;
    if (home) snprintf(local, sizeof(local), "%s/.local/share/applications", home);
    for (int i = 0; i < 2; i++) {
        const char *dir = i == 0 ? local : "/usr/share/applications";
        if (!dir[0]) continue;
        snprintf(path, sizeof(path), "%s/%s", dir, desktop);
        FILE *f = fopen(path, "r");
        if (!f) continue;
        char line[512];
        while (fgets(line, sizeof(line), f)) {
            if (line[0] == '[' && strncmp(line, "[Desktop Entry]", 15) != 0) break;
            if (strncmp(line, "StartupWMClass=", 15) == 0) {
                char *v = line + 15;
                v[strcspn(v, "\r\n")] = 0;
                snprintf(wmclass, sizeof(wmclass), "%s", v);
            }
        }
        fclose(f);
        if (wmclass[0]) break;
    }
    if (!wmclass[0]) {
        snprintf(wmclass, sizeof(wmclass), "%s", desktop);
        char *dot = strstr(wmclass, ".desktop");
        if (dot) *dot = 0;
    }
    for (char *c = wmclass; *c; c++)
        if (!isalnum((unsigned char)*c) && *c != '-' && *c != '_' && *c != '.') *c = 0;

    char cmd[PATH_MAX + 128];
    snprintf(cmd, sizeof(cmd),
        "hyprctl dispatch 'hl.dsp.focus({ window = \"class:%s\" })' >/dev/null 2>&1", wmclass);
    int r = system(cmd);
    if (r != 0) {
        snprintf(cmd, sizeof(cmd), "hyprctl dispatch focuswindow 'class:%s' >/dev/null 2>&1", wmclass);
        r = system(cmd);
    }
    if (r == 0) usleep(250000);
}

__attribute__((visibility("default")))
void *ShellExecuteW(void *hwnd, LPCWSTR op, LPCWSTR file, LPCWSTR params, LPCWSTR dir, int show) {
    (void)hwnd; (void)op; (void)params; (void)dir; (void)show;
    char p[PATH_MAX]; to_path(file, p, sizeof(p));
    if (strncmp(p, "https://", 8) == 0 || strncmp(p, "http://", 7) == 0)
        hypr_focus_browser();
    pid_t pid = fork();
    if (pid < 0) return (void *)(intptr_t)E_FAIL;
    if (pid == 0) {
        int devnull = open("/dev/null", O_RDWR);
        if (devnull >= 0) {
            dup2(devnull, STDOUT_FILENO);
            dup2(devnull, STDERR_FILENO);
            if (devnull > 2) close(devnull);
        }
        execlp("xdg-open", "xdg-open", p, (char *)NULL);
        _exit(127);
    }
    int status = 0;
    if (waitpid(pid, &status, 0) < 0) return (void *)(intptr_t)E_FAIL;
    if (!WIFEXITED(status) || WEXITSTATUS(status) != 0) return (void *)(intptr_t)E_FAIL;
    return (void *)(intptr_t)42;
}
__attribute__((visibility("default")))
BOOL Shell_NotifyIconW(DWORD msg, void *data) { (void)msg; (void)data; return TRUE; }
__attribute__((visibility("default")))
LONG SHGetFolderPathW(void *h, int csidl, void *tok, DWORD flags, LPWSTR path) { (void)h; (void)csidl; (void)tok; (void)flags; if (path) path[0] = 0; return E_FAIL; }

/* ---------------- ole32 ---------------- */
__attribute__((visibility("default")))
LONG CoInitializeEx(void *reserved, DWORD coinit) { (void)reserved; (void)coinit; return 0; }
__attribute__((visibility("default")))
LONG CoInitialize(void *reserved) { (void)reserved; return 0; }
__attribute__((visibility("default")))
void CoUninitialize(void) {}
__attribute__((visibility("default")))
LONG CoCreateInstance(const void *clsid, void *outer, DWORD ctx, const void *iid, void **out) {
    (void)clsid; (void)outer; (void)ctx; (void)iid;
    if (out) *out = NULL;
    return E_NOTIMPL;
}
__attribute__((visibility("default")))
LONG CoIncrementMTAUsage(void **cookie) { if (cookie) *cookie = (void *)(intptr_t)1; return 0; }
__attribute__((visibility("default")))
void *CoTaskMemAlloc(size_t n) { return malloc(n); }
__attribute__((visibility("default")))
void CoTaskMemFree(void *p) { free(p); }
__attribute__((visibility("default")))
LONG PropVariantClear(void *pv) { (void)pv; return 0; }
__attribute__((visibility("default")))
LONG PropVariantCopy(void *dst, const void *src) { (void)dst; (void)src; return E_NOTIMPL; }
__attribute__((visibility("default")))
DWORD CoGetCurrentProcess(void) { return (DWORD)getpid(); }

/* ---------------- shcore ---------------- */
__attribute__((visibility("default")))
LONG GetDpiForMonitor(void *mon, int type, DWORD *x, DWORD *y) {
    (void)mon; (void)type;
    if (x) *x = 96; if (y) *y = 96;
    return 0;
}
__attribute__((visibility("default")))
LONG SetProcessDpiAwareness(int v) { (void)v; return 0; }
__attribute__((visibility("default")))
int GetScaleFactorForMonitor(void *mon, DWORD *scale) { (void)mon; if (scale) *scale = 100; return 0; }

/* ---------------- version ---------------- */
__attribute__((visibility("default")))
DWORD GetFileVersionInfoSizeW(LPCWSTR f, DWORD *h) { (void)f; if (h) *h = 0; return 0; }
__attribute__((visibility("default")))
BOOL GetFileVersionInfoW(LPCWSTR f, DWORD h, DWORD len, void *data) { (void)f; (void)h; (void)len; (void)data; return FALSE; }
__attribute__((visibility("default")))
BOOL VerQueryValueW(const void *data, LPCWSTR sub, void **buf, UINT *len) {
    (void)data; (void)sub;
    if (buf) *buf = NULL;
    if (len) *len = 0;
    return FALSE;
}

/* ---------------- Media Foundation / D3D (unsupported: fail cleanly) ---------------- */
#define MF_STUB(name) __attribute__((visibility("default"))) LONG name(void) { return E_NOTIMPL; }
MF_STUB(MFStartup)
MF_STUB(MFShutdown)
MF_STUB(MFCreateMediaType)
MF_STUB(MFCreateMemoryBuffer)
MF_STUB(MFCreateSample)
MF_STUB(MFCreateAttributes)
MF_STUB(MFCreateFile)
MF_STUB(MFCreateDXGIDeviceManager)
MF_STUB(MFCopyImage)
MF_STUB(MFCreateAlignedMemoryBuffer)
MF_STUB(MFCreateMFByteStreamOnStream)
MF_STUB(MFCreateMFByteStreamOnStreamEx)
MF_STUB(MFCreateSourceReaderFromByteStream)
MF_STUB(MFCreateSourceReaderFromURL)
MF_STUB(MFCreateSinkWriterFromURL)
MF_STUB(MFCreateSinkWriterFromMediaSink)
MF_STUB(D3D11CreateDevice)
MF_STUB(D3D11CreateDeviceAndSwapChain)
