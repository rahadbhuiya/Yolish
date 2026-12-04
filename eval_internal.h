#ifndef YOLISH_EVAL_INTERNAL_H
#define YOLISH_EVAL_INTERNAL_H

#include "yolish.h"
#include "net_runtime.h"

typedef struct GCNode {
    unsigned int  magic;
    int           marked;
    int           birth;
    int           size;
    int           kind;
    struct GCNode *next;
} GCNode;

extern GCNode *gc_head;
extern int    gc_current_cycle;
extern int    gc_threshold;
extern long   gc_total_freed;
extern long   gc_total_alloc;

#define MAX_GRANTED_CAPS 64
extern char g_granted_caps[MAX_GRANTED_CAPS][64];
extern int g_granted_count;
extern Val g_throw_val;
extern int g_breaking;
extern int g_continuing;
extern int g_returning;
extern Val g_return_val;
extern int envidx;

int strcmp_u(const char *a, const char *b);
int cap_is_granted(const char *name);
Val *alloc_fld(int n);
char (*alloc_nm(int n))[32];
void gc_collect(void);
void env_restore(int saved);
Val make_err(const char *msg);
Val make_str_n(const char *s, int len);
Val make_cap(const char *path, int perm, int64_t fd);
int64_t val_int(Val v);
void int_to_str(int64_t n, char *buf);
Val eval_node(Node *n, Env *env);
Val call_builtin(const char *name, Node **args, int argc, Env *env);
Val eval_http_builtin(const char *name, Node **args, int argc, Env *env);
void ys_sqlite_query_row_cb(void *user_data, int ncol, char **vals, char **colnames);

#endif
