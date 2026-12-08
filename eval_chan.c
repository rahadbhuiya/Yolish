#define _POSIX_C_SOURCE 200809L
#define _XOPEN_SOURCE 700
#include "eval_internal.h"
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#  ifndef WIN32_LEAN_AND_MEAN
#    define WIN32_LEAN_AND_MEAN
#  endif
#  include <windows.h>
#else
#  include <pthread.h>
#endif

#ifdef _WIN32
static INIT_ONCE g_eval_lock_once = INIT_ONCE_STATIC_INIT;
static CRITICAL_SECTION g_eval_cs;
static BOOL CALLBACK ys_init_eval_cs(PINIT_ONCE o, PVOID p, PVOID *c) {
    (void)o; (void)p; (void)c;
    InitializeCriticalSection(&g_eval_cs);
    return TRUE;
}
void ys_eval_lock(void) {
    InitOnceExecuteOnce(&g_eval_lock_once, ys_init_eval_cs, NULL, NULL);
    EnterCriticalSection(&g_eval_cs);
}
void ys_eval_unlock(void) {
    LeaveCriticalSection(&g_eval_cs);
}
#else
static pthread_mutex_t g_eval_cs = PTHREAD_MUTEX_INITIALIZER;
void ys_eval_lock(void)   { pthread_mutex_lock(&g_eval_cs); }
void ys_eval_unlock(void) { pthread_mutex_unlock(&g_eval_cs); }
#endif

#define YS_MAX_CHANS 128

typedef struct {
    int in_use;
    int closed;
    int cap;
    int head;
    int tail;
    int count;
    Val *buf;
#ifdef _WIN32
    CRITICAL_SECTION lock;
    CONDITION_VARIABLE not_empty;
    CONDITION_VARIABLE not_full;
#else
    pthread_mutex_t lock;
    pthread_cond_t not_empty;
    pthread_cond_t not_full;
#endif
} YsChan;

static YsChan g_chans[YS_MAX_CHANS];

static Val ys_chan_clone_in(Val v) {
    if (v.type == YS_STR && v.sval) {
        char *copy = (char *)malloc((size_t)v.slen + 1);
        if (copy) {
            memcpy(copy, v.sval, (size_t)v.slen);
            copy[v.slen] = '\0';
            v.sval = copy;
        }
    }
    return v;
}

static Val ys_chan_clone_out(Val v) {
    if (v.type == YS_STR && v.sval) {
        Val out = make_str_n(v.sval, v.slen);
        free(v.sval);
        return out;
    }
    return v;
}

static int64_t ys_chan_create_raw(int cap) {
    if (cap <= 0) cap = 16;
    ys_eval_lock();
    int id = -1;
    for (int i = 0; i < YS_MAX_CHANS; i++) {
        if (!g_chans[i].in_use) {
            id = i;
            g_chans[i].in_use = 1;
            g_chans[i].closed = 0;
            g_chans[i].cap = cap;
            g_chans[i].head = 0;
            g_chans[i].tail = 0;
            g_chans[i].count = 0;
            g_chans[i].buf = (Val *)calloc((size_t)cap, sizeof(Val));
#ifdef _WIN32
            InitializeCriticalSection(&g_chans[i].lock);
            InitializeConditionVariable(&g_chans[i].not_empty);
            InitializeConditionVariable(&g_chans[i].not_full);
#else
            pthread_mutex_init(&g_chans[i].lock, NULL);
            pthread_cond_init(&g_chans[i].not_empty, NULL);
            pthread_cond_init(&g_chans[i].not_full, NULL);
#endif
            break;
        }
    }
    ys_eval_unlock();
    return (int64_t)id;
}

static int ys_chan_send_raw(int64_t id, Val v) {
    if (id < 0 || id >= YS_MAX_CHANS || !g_chans[id].in_use) return 0;
    YsChan *c = &g_chans[id];
    Val item = ys_chan_clone_in(v);
#ifdef _WIN32
    EnterCriticalSection(&c->lock);
    while (c->count == c->cap && !c->closed) {
        SleepConditionVariableCS(&c->not_full, &c->lock, INFINITE);
    }
    if (c->closed) {
        LeaveCriticalSection(&c->lock);
        if (item.type == YS_STR && item.sval) free(item.sval);
        return 0;
    }
    c->buf[c->tail] = item;
    c->tail = (c->tail + 1) % c->cap;
    c->count++;
    WakeConditionVariable(&c->not_empty);
    LeaveCriticalSection(&c->lock);
#else
    pthread_mutex_lock(&c->lock);
    while (c->count == c->cap && !c->closed) {
        pthread_cond_wait(&c->not_full, &c->lock);
    }
    if (c->closed) {
        pthread_mutex_unlock(&c->lock);
        if (item.type == YS_STR && item.sval) free(item.sval);
        return 0;
    }
    c->buf[c->tail] = item;
    c->tail = (c->tail + 1) % c->cap;
    c->count++;
    pthread_cond_signal(&c->not_empty);
    pthread_mutex_unlock(&c->lock);
#endif
    return 1;
}

static Val ys_chan_recv_raw(int64_t id) {
    if (id < 0 || id >= YS_MAX_CHANS || !g_chans[id].in_use) return make_nil();
    YsChan *c = &g_chans[id];
#ifdef _WIN32
    EnterCriticalSection(&c->lock);
    while (c->count == 0 && !c->closed) {
        SleepConditionVariableCS(&c->not_empty, &c->lock, INFINITE);
    }
    if (c->count == 0 && c->closed) {
        LeaveCriticalSection(&c->lock);
        return make_nil();
    }
    Val item = c->buf[c->head];
    c->head = (c->head + 1) % c->cap;
    c->count--;
    WakeConditionVariable(&c->not_full);
    LeaveCriticalSection(&c->lock);
#else
    pthread_mutex_lock(&c->lock);
    while (c->count == 0 && !c->closed) {
        pthread_cond_wait(&c->not_empty, &c->lock);
    }
    if (c->count == 0 && c->closed) {
        pthread_mutex_unlock(&c->lock);
        return make_nil();
    }
    Val item = c->buf[c->head];
    c->head = (c->head + 1) % c->cap;
    c->count--;
    pthread_cond_signal(&c->not_full);
    pthread_mutex_unlock(&c->lock);
#endif
    return ys_chan_clone_out(item);
}

static void ys_chan_close_raw(int64_t id) {
    if (id < 0 || id >= YS_MAX_CHANS || !g_chans[id].in_use) return;
    YsChan *c = &g_chans[id];
#ifdef _WIN32
    EnterCriticalSection(&c->lock);
    c->closed = 1;
    WakeAllConditionVariable(&c->not_empty);
    WakeAllConditionVariable(&c->not_full);
    LeaveCriticalSection(&c->lock);
#else
    pthread_mutex_lock(&c->lock);
    c->closed = 1;
    pthread_cond_broadcast(&c->not_empty);
    pthread_cond_broadcast(&c->not_full);
    pthread_mutex_unlock(&c->lock);
#endif
}

static int64_t ys_chan_get_id(Val ch) {
    if (ch.type == YS_STRUCT && strcmp_u(ch.struct_name, "Chan") == 0 &&
        ch.field_count > 0) {
        return ch.field_vals[0].ival;
    }
    if (ch.type == YS_INT) return ch.ival;
    return -1;
}

Val ys_chan_builtin(const char *name, Node **args, int argc, Env *env) {
    if (strcmp_u(name, "chan.new") == 0 || strcmp_u(name, "y.chan.new") == 0) {
        int cap = 16;
        if (argc > 1) {
            Val cv = eval_node(args[1], env);
            if (cv.type == YS_INT && cv.ival > 0) cap = (int)cv.ival;
        }
        int64_t id = ys_chan_create_raw(cap);
        if (id < 0) return make_nil();
        Val ch = make_nil();
        ch.type = YS_STRUCT;
        snprintf(ch.struct_name, sizeof(ch.struct_name), "Chan");
        ch.field_vals = alloc_fld(1);
        ch.field_names = alloc_nm(1);
        ch.field_count = 1;
        snprintf(ch.field_names[0], 32, "id");
        ch.field_vals[0] = make_int(id);
        return ch;
    }
    if (strcmp_u(name, "chan.send") == 0 || strcmp_u(name, "y.chan.send") == 0) {
        if (argc < 3) return make_bool(0);
        Val ch = eval_node(args[1], env);
        Val v = eval_node(args[2], env);
        return make_bool(ys_chan_send_raw(ys_chan_get_id(ch), v));
    }
    if (strcmp_u(name, "chan.recv") == 0 || strcmp_u(name, "y.chan.recv") == 0) {
        if (argc < 2) return make_nil();
        Val ch = eval_node(args[1], env);
        return ys_chan_recv_raw(ys_chan_get_id(ch));
    }
    if (strcmp_u(name, "chan.close") == 0 || strcmp_u(name, "y.chan.close") == 0) {
        if (argc < 2) return make_nil();
        Val ch = eval_node(args[1], env);
        ys_chan_close_raw(ys_chan_get_id(ch));
        return make_bool(1);
    }
    return make_nil();
}

Val ys_chan_method(Val obj, const char *method, Node **args, int argc, Env *env) {
    int64_t id = ys_chan_get_id(obj);
    if (strcmp_u(method, "send") == 0) {
        Val v = (argc > 1) ? eval_node(args[1], env) : make_nil();
        return make_bool(ys_chan_send_raw(id, v));
    }
    if (strcmp_u(method, "recv") == 0) {
        return ys_chan_recv_raw(id);
    }
    if (strcmp_u(method, "close") == 0) {
        ys_chan_close_raw(id);
        return make_bool(1);
    }
    return make_nil();
}

typedef struct {
    Node *body;
    Env *parent_env;
} YsSpawnTask;

#ifdef _WIN32
static DWORD WINAPI ys_spawn_thread_fn(LPVOID param) {
    YsSpawnTask *t = (YsSpawnTask *)param;
    eval_block(t->body, t->parent_env);
    free(t);
    return 0;
}
#else
static void *ys_spawn_thread_fn(void *param) {
    YsSpawnTask *t = (YsSpawnTask *)param;
    eval_block(t->body, t->parent_env);
    free(t);
    return NULL;
}
#endif

void ys_spawn_block(Node *body, Env *parent_env) {
    if (!body) return;
    YsSpawnTask *t = (YsSpawnTask *)malloc(sizeof(YsSpawnTask));
    if (!t) return;
    t->body = body;
    t->parent_env = parent_env;
#ifdef _WIN32
    HANDLE h = CreateThread(NULL, 0, ys_spawn_thread_fn, t, 0, NULL);
    if (h) CloseHandle(h);
    else free(t);
#else
    pthread_t th;
    if (pthread_create(&th, NULL, ys_spawn_thread_fn, t) == 0) {
        pthread_detach(th);
    } else {
        free(t);
    }
#endif
}
