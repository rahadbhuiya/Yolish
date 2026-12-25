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
extern _Thread_local Val g_throw_val;
extern _Thread_local int g_breaking;
extern _Thread_local int g_continuing;
extern _Thread_local int g_returning;
extern _Thread_local Val g_return_val;
extern int envidx;

void ys_eval_lock(void);
void ys_eval_unlock(void);
Val ys_chan_builtin(const char *name, Node **args, int argc, Env *env);
Val ys_chan_method(Val obj, const char *method, Node **args, int argc, Env *env);
void ys_spawn_block(Node *body, Env *parent_env);

int strcmp_u(const char *a, const char *b);
int cap_is_granted(const char *name);
Val *alloc_fld(int n);
char (*alloc_nm(int n))[32];
void gc_collect(void);
void env_restore(int saved);
Val make_err(const char *msg);
Val make_str_n(const char *s, int len);
Val make_cap(const char *path, int perm, int64_t fd);
Val make_struct_val(const char *name, int fc);
Val make_map_val(void);
int64_t val_int(Val v);
void int_to_str(int64_t n, char *buf);
Val eval_node(Node *n, Env *env);
Val call_builtin(const char *name, Node **args, int argc, Env *env);
Val eval_http_builtin(const char *name, Node **args, int argc, Env *env);
Val ys_tensor_buf_builtin(const char *name, Node **args, int argc, Env *env, int *handled);
Val ys_json_builtin(const char *name, Node **args, int argc, Env *env, int *handled);
Val ys_math_str_builtin(const char *name, Node **args, int argc, Env *env, int *handled);
Val ys_sys_builtin(const char *name, Node **args, int argc, Env *env, int *handled);
Val ys_net_builtin(const char *name, Node **args, int argc, Env *env, int *handled);
Val ys_collections_builtin(const char *name, Node **args, int argc, Env *env, int *handled);
void ys_sqlite_query_row_cb(void *user_data, int ncol, char **vals, char **colnames);

typedef struct {
    char *data;
    int   len;
    int   cap;
} YsStrBuf;

void ys_sb_init(YsStrBuf *sb);
void ys_sb_grow(YsStrBuf *sb, int need);
void ys_sb_chr(YsStrBuf *sb, char c);
void ys_sb_str(YsStrBuf *sb, const char *p);
void ys_sb_free(YsStrBuf *sb);

#endif
