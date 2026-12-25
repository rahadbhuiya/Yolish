#define _POSIX_C_SOURCE 200809L
#define _XOPEN_SOURCE 700
#include "yolish.h"
#include "net_runtime.h"
#include <string.h>
#include <stdlib.h>
#include <time.h>
#include <math.h>
#ifndef _WIN32
#  include <sys/stat.h>
#  include <dirent.h>
#  include <unistd.h>
#  include <sys/socket.h>
#  include <netinet/in.h>
#  include <netinet/tcp.h>
#  include <arpa/inet.h>
#  include <netdb.h>
#  include <fcntl.h>
#  include <errno.h>
#  include <poll.h>
#  include <signal.h>
#  include <sys/wait.h>
#  include <sys/time.h>
#  define YS_SOCK_INVALID (-1)
#else
#  ifndef WIN32_LEAN_AND_MEAN
#    define WIN32_LEAN_AND_MEAN
#  endif
#  include <winsock2.h>
#  include <ws2tcpip.h>
#  include <direct.h>
#  include <windows.h>
#  include <io.h>
  
#  define YS_SOCK_INVALID INVALID_SOCKET
#endif

#ifdef YS_WITH_TLS
#  include <openssl/ssl.h>
#  include <openssl/err.h>
#  include <openssl/x509v3.h>
#endif

#include "eval_internal.h"

/*  Memory pools  */

#define ENV_CHUNK_SIZE 256
typedef struct EnvChunk {
    Env               envs[ENV_CHUNK_SIZE];
    struct EnvChunk  *next;
    int               used;
} EnvChunk;

static EnvChunk *env_chunk_head = NULL;
int       envidx = 0; /* total envs ever allocated (diagnostics only) */

static void env_chunk_ensure(void){
    if(env_chunk_head && env_chunk_head->used < ENV_CHUNK_SIZE) return;
    EnvChunk *c = (EnvChunk*)calloc(1, sizeof(EnvChunk));
    if(!c){ fprintf(stderr,"[YS] out of memory (env pool)\n"); return; }
    c->next = env_chunk_head;
    c->used = 0;
    env_chunk_head = c;
}
/* No static arrpool — fully dynamic */
static char nmpool[512][32]; static int nmidx=0;

/* forward declaration — defined later in this file */
static _Thread_local Val g_return_val_fwd;

#define GC_MAGIC  0xBC1D5A4Eu  /* sentinel to detect managed pointers  */

GCNode *gc_head        = NULL;  /* head of all managed allocations */
static int    gc_alloc_count  = 0;     /* allocations since last collect  */
int    gc_current_cycle= 0;     /* incremented each collection     */
int    gc_threshold    = 128;   /* collect after N new allocs      */
long   gc_total_freed  = 0;     /* lifetime freed count (stats)    */
long   gc_total_alloc  = 0;     /* lifetime alloc count (stats)    */

/* Allocate a GC-tracked block of n Val elements */
Val *gc_alloc(int n){
    if(n<=0) n=1;
    GCNode *node=(GCNode*)calloc(1, sizeof(GCNode) + (size_t)n*sizeof(Val));
    if(!node){
        fprintf(stderr,"ys: out of memory (requested %d values)\n",n);
        exit(70);
    }
    node->magic  = GC_MAGIC;
    node->marked = 0;
    node->size   = n;
    node->kind   = 0;
    ys_eval_lock();
    node->birth  = gc_current_cycle;
    node->next   = gc_head;
    gc_head      = node;
    gc_alloc_count++;
    gc_total_alloc++;
    ys_eval_unlock();
    return (Val*)(node + 1);
}

char *gc_alloc_str(int len){
    if(len<=0) len=1;
    GCNode *node=(GCNode*)calloc(1, sizeof(GCNode) + (size_t)len);
    if(!node){
        char *fallback=(char*)calloc((size_t)len,1);
        return fallback;
    }
    node->magic  = GC_MAGIC;
    node->marked = 0;
    node->size   = len;
    node->kind   = 1;
    ys_eval_lock();
    node->birth  = gc_current_cycle;
    node->next   = gc_head;
    gc_head      = node;
    gc_alloc_count++;
    gc_total_alloc++;
    ys_eval_unlock();
    return (char*)(node + 1);
}

static char *gc_strdup(const char *s){
    if(!s) s="";
    int len=(int)strlen(s);
    char *buf=gc_alloc_str(len+1);
    memcpy(buf, s, (size_t)len+1);
    return buf;
}

/*  Mark phase  */

static void gc_mark_val(Val *v);

/* Mark a GC-managed Val* block (arr_data or field_vals) */
static void gc_mark_ptr(Val *data){
    if(!data) return;
    GCNode *node = ((GCNode*)data) - 1;
    if(node->magic != GC_MAGIC) return;  /* not GC-managed — skip safely */
    if(node->marked) return;             /* already visited this cycle */
    node->marked = 1;
    /* recursively mark all Vals inside this block */
    for(int i=0; i<node->size; i++) gc_mark_val(&data[i]);
}

static char g_empty_str[1];

static void gc_mark_str(char *s){
    if(!s) return;
    if(s==g_empty_str) return; /* shared static literal, not GC-heap — not a real node */
    GCNode *node = ((GCNode*)s) - 1;
    if(node->magic != GC_MAGIC) return;
    node->marked = 1; /* strings hold no further references */
}

/* Mark a single Val and everything it references */
static void gc_mark_val(Val *v){
    if(!v) return;
    switch(v->type){
        case YS_STR:
        case YS_ERR:
        case YS_ENUM:
            if(v->sval) gc_mark_str(v->sval);
            break;
        case YS_ARR:
            if(v->arr_data) gc_mark_ptr(v->arr_data);
            break;
        case YS_BUF:
            if(v->buf_data) gc_mark_str((char*)v->buf_data);
            break;
        case YS_TENSOR:
            if(v->ten_data) gc_mark_str((char*)v->ten_data);
            break;
        case YS_CAP:
            if(v->cap_obj) gc_mark_str((char*)v->cap_obj);
            break;
        case YS_STRUCT:
            if(v->st_obj){
                gc_mark_str((char*)v->st_obj);
                if(v->st_obj->field_vals) gc_mark_ptr(v->st_obj->field_vals);
            }
            break;
        case YS_MAP:
            if(v->map_obj){
                gc_mark_str((char*)v->map_obj);
                if(v->map_obj->keys) gc_mark_ptr(v->map_obj->keys);
                if(v->map_obj->vals) gc_mark_ptr(v->map_obj->vals);
            }
            break;
        case YS_FN:
            if(v->fn_env){
                Env *fe = (Env*)v->fn_env;
                for(int i=0; i<fe->count; i++) gc_mark_val(&fe->vals[i]);
            }
            break;
        default:
            break;
    }
}

/* Mark from all known roots (envpool + g_return_val) */
static void gc_mark_roots(void){
   
    for(EnvChunk *c=env_chunk_head; c; c=c->next){
        for(int i=0; i<c->used; i++){
            for(int j=0; j<c->envs[i].count; j++){
                gc_mark_val(&c->envs[i].vals[j]);
            }
        }
    }
    /* mark the pending return value */
    (void)g_return_val_fwd;
    /* g_return_val is a static local declared later — skip here; envpool covers it */
}

/*  Sweep phase  */

static void gc_sweep(void){
    GCNode **node = &gc_head;
    while(*node){
        GCNode *cur = *node;
        if(!cur->marked && cur->birth < gc_current_cycle){
            /* unreachable AND not freshly allocated — free it */
            *node = cur->next;
            free(cur);
            gc_total_freed++;
        } else {
            cur->marked = 0;       /* reset mark for next cycle */
            node = &cur->next;
        }
    }
    gc_current_cycle++;            /* advance cycle counter */
    gc_alloc_count = 0;
    /* Adaptive threshold: grow if we freed a lot */
    if(gc_total_freed > gc_threshold * 4) gc_threshold = gc_threshold * 2;
    if(gc_threshold > 4096) gc_threshold = 4096;
}

/*  Public API  */

/* Full collection: mark from roots + sweep */
void gc_collect(void){
    ys_eval_lock();
    gc_mark_roots();
    gc_sweep();
    ys_eval_unlock();
}

/* Call at statement boundaries — only collects when threshold is hit */
static void gc_maybe(void){
    if(gc_alloc_count >= gc_threshold) gc_collect();
}

Val *alloc_arr(int n){ return gc_alloc(n); }
Val *alloc_fld(int n){ return gc_alloc(n); }
char (*alloc_nm(int n))[32]{
    if(n<=0) n=1;
    ys_eval_lock();
    if(nmidx+n<512){
        char (*p)[32]=&nmpool[nmidx]; nmidx+=n;
        ys_eval_unlock();
        return p;
    }
    ys_eval_unlock();
    /* pool exhausted: fall back to the heap. (Returning the pool start here used to make every
       later struct overwrite the field names of the earlier ones.) */
    char (*q)[32]=(char(*)[32])calloc((size_t)n,32);
    if(!q){ fprintf(stderr,"ys: out of memory (field names)\n"); exit(70); }
    return q;
}

/* Every instance of a struct layout has identical field names, so share one table per layout
   instead of burning pool space per instance. */
#define YS_MAX_LAYOUTS 1024
static struct { int n; char (*names)[32]; } g_layouts[YS_MAX_LAYOUTS];
static int g_nlayouts=0;
char (*ys_intern_names(const char **names,int n))[32]{
    if(n<=0) n=0;
    ys_eval_lock();
    for(int l=0;l<g_nlayouts;l++){
        if(g_layouts[l].n!=n) continue;
        int same=1;
        for(int i=0;i<n&&same;i++) if(strncmp(g_layouts[l].names[i],names[i]?names[i]:"",31)!=0) same=0;
        if(same){ char (*r)[32]=g_layouts[l].names; ys_eval_unlock(); return r; }
    }
    ys_eval_unlock();
    char (*t)[32]=(char(*)[32])calloc((size_t)(n>0?n:1),32);
    if(!t){ fprintf(stderr,"ys: out of memory (field names)\n"); exit(70); }
    for(int i=0;i<n;i++){ const char *s=names[i]?names[i]:""; int k=0; while(s[k]&&k<31){ t[i][k]=s[k]; k++; } t[i][k]=0; }
    ys_eval_lock();
    if(g_nlayouts<YS_MAX_LAYOUTS){ g_layouts[g_nlayouts].n=n; g_layouts[g_nlayouts].names=t; g_nlayouts++; }
    ys_eval_unlock();
    return t;
}

Env *env_new(Env *parent){
    ys_eval_lock();
    env_chunk_ensure();
    if(!env_chunk_head){
        ys_eval_unlock();
        static Env emergency_env;
        emergency_env.count=0; emergency_env.cap=0;
        emergency_env.names=NULL; emergency_env.vals=NULL;
        emergency_env.parent=parent;
        return &emergency_env;
    }
    Env *e = &env_chunk_head->envs[env_chunk_head->used++];
    envidx++;
    e->count=0; e->cap=0; e->names=NULL; e->vals=NULL; e->parent=parent;
    ys_eval_unlock();
    return e;
}

void env_free(Env *e){ (void)e; }
void env_restore(int saved){ (void)saved; }
Val *env_get(Env *e,const char *name){
    ys_eval_lock();
    for(;e;e=e->parent)
        for(int i=0;i<e->count;i++)
            if(strcmp_u(e->names[i],name)==0){
                Val *res=&e->vals[i];
                ys_eval_unlock();
                return res;
            }
    ys_eval_unlock();
    return vm_global_lookup_public(name);
}
void env_set(Env *e,const char *name,Val v){
    ys_eval_lock();
    for(Env *s=e;s;s=s->parent)
        for(int i=0;i<s->count;i++)
            if(strcmp_u(s->names[i],name)==0){
                s->vals[i]=v;
                ys_eval_unlock();
                return;
            }
    ys_eval_unlock();
    env_def(e,name,v);
}

static void env_grow(Env *e){
    int newcap = e->cap ? e->cap*2 : 8;
    char (*nn)[64] = (char(*)[64])realloc(e->names, (size_t)newcap*64);
    Val  *nv        = (Val*)realloc(e->vals, (size_t)newcap*sizeof(Val));
    if(!nn || !nv){ fprintf(stderr,"[YS] out of memory (env)\n"); return; }
    e->names = nn; e->vals = nv; e->cap = newcap;
}
void env_def(Env *e,const char *name,Val v){
    ys_eval_lock();
    if(e->count>=e->cap) env_grow(e);
    if(e->count>=e->cap){ ys_eval_unlock(); return; }
    int n=0; while(name[n]&&n<63){e->names[e->count][n]=name[n];n++;}
    e->names[e->count][n]=0;
    e->vals[e->count++]=v;
    ys_eval_unlock();
}

/*  Value constructors  */

static char g_empty_str[1] = {0};

Val make_nil(void){
    Val r;
    memset(&r, 0, sizeof(r));
    r.type = YS_NIL;
    return r;
}
Val make_int(int64_t v){Val r=make_nil();r.type=YS_INT;r.ival=v;return r;}
Val make_float(double v){Val r=make_nil();r.type=YS_FLOAT;r.fval=v;return r;}
Val make_bool(int v){Val r=make_nil();r.type=YS_BOOL;r.ival=v?1:0;return r;}
Val make_err(const char *msg){
    Val r=make_nil(); r.type=YS_ERR;
    if(!msg) msg="";
    r.slen=(int)strlen(msg);
    r.sval = (r.slen==0) ? g_empty_str : gc_strdup(msg);
    return r;
}
Val make_str(const char *s){
    Val r=make_nil(); r.type=YS_STR;
    if(!s) s="";
    r.slen = (int)strlen(s);
    if(r.slen==0){ r.sval=g_empty_str; return r; }
    r.sval = gc_strdup(s);
    return r;
}

__attribute__((unused))
Val make_str_n(const char *s, int len){
    Val r=make_nil(); r.type=YS_STR;
    if(!s || len<=0){ r.sval=g_empty_str; r.slen=0; return r; }
    r.sval = gc_alloc_str(len+1);
    memcpy(r.sval, s, (size_t)len);
    r.sval[len]=0;
    r.slen = len;
    return r;
}

Val make_buf(int len){
    if(len<0 || (int64_t)len > YS_MAX_STR_BYTES)
        return ys_throw_msg("y.buf: invalid buffer length");
    Val r=make_nil(); r.type=YS_BUF; r.buf_len=len;
    if(len>0) r.buf_data=(uint8_t*)gc_alloc_str(len);
    return r;
}

Val make_tensor(int len){
    if(len<0 || (int64_t)len * (int64_t)sizeof(float) > YS_MAX_STR_BYTES)
        return ys_throw_msg("y.tensor: invalid tensor length");
    Val r=make_nil(); r.type=YS_TENSOR; r.ten_len=len;
    if(len>0) r.ten_data=(float*)gc_alloc_str(len * (int)sizeof(float));
    return r;
}
Val make_cap(const char *path,int perm,int64_t fd){
    Val r=make_nil(); r.type=YS_CAP;
    r.cap_obj = (YsCapObj*)gc_alloc_str((int)sizeof(YsCapObj));
    memset(r.cap_obj, 0, sizeof(YsCapObj));
    r.cap_obj->fd=fd; r.cap_obj->perm=perm;
    int i=0; while(path[i]&&i<127){r.cap_obj->path[i]=path[i];i++;} r.cap_obj->path[i]=0;
    return r;
}

Val make_struct_val(const char *name, int fc){
    Val r=make_nil(); r.type=YS_STRUCT;
    r.st_obj = (YsStructObj*)gc_alloc_str((int)sizeof(YsStructObj));
    memset(r.st_obj, 0, sizeof(YsStructObj));
    if(name){ snprintf(r.st_obj->name, sizeof(r.st_obj->name), "%s", name); }
    r.st_obj->field_count = fc;
    if(fc > 0){
        r.st_obj->field_vals = alloc_fld(fc);
        r.st_obj->field_names = alloc_nm(fc);
    }
    return r;
}

Val make_map_val(void){
    Val r=make_nil(); r.type=YS_MAP;
    r.map_obj = (YsMapObj*)gc_alloc_str((int)sizeof(YsMapObj));
    memset(r.map_obj, 0, sizeof(YsMapObj));
    return r;
}

/*  Value helpers  */
int64_t val_int(Val v){
    if(v.type==YS_INT)   return v.ival;
    if(v.type==YS_FLOAT) return (int64_t)v.fval;
    if(v.type==YS_BOOL)  return v.bval;
    if(v.type==YS_CAP)   return v.cap_obj->fd;
    if(v.type==YS_ARR)   return v.arr_len;
    return 0;
}
double val_float(Val v){
    if(v.type==YS_FLOAT) return v.fval;
    return (double)val_int(v);
}
int val_bool(Val v){
    if(v.type==YS_BOOL) return v.bval;
    if(v.type==YS_INT)  return v.ival!=0;
    if(v.type==YS_STR)  return v.sval[0]!=0;
    if(v.type==YS_ARR)  return v.arr_len>0;
    if(v.type==YS_CAP)  return v.cap_obj->fd>=0;
    return 0;
}

void int_to_str(int64_t n,char *buf){
    if(n==0){buf[0]='0';buf[1]=0;return;}
    int neg=0; uint64_t un=(uint64_t)n; if(n<0){neg=1;un=0-un;}   /* safe for INT64_MIN */
    char tmp[24]; int i=0;
    while(un>0){tmp[i++]=(char)('0'+un%10);un/=10;}
    int j=0; if(neg)buf[j++]='-';
    while(i>0) { buf[j++]=tmp[--i]; } buf[j]=0;
}

/*  Print value  */
void ys_print_val(Val v){
    if(v.type==YS_INT){
        char b[24]; int_to_str(v.ival,b); puts(b);
    } else if(v.type==YS_FLOAT){
        char b[64];
        /* print with up to 6 significant decimal places, strip trailing zeros */
        snprintf(b,sizeof(b),"%.6f",v.fval);
        int dot=-1,last=0;
        for(int i=0;b[i];i++){ if(b[i]=='.') dot=i; last=i; }
        if(dot>=0){
            while(last>dot+1 && b[last]=='0') last--;
        }
        b[last+1]=0;
        puts(b);
    } else if(v.type==YS_BOOL){
        puts(v.bval?"true":"false");
    } else if(v.type==YS_STR || v.type==YS_ENUM){
        puts(v.sval?v.sval:"");
    } else if(v.type==YS_ARR){
        puts("[");
        for(int i=0;i<v.arr_len;i++){
            if(i>0) puts(", ");
            ys_print_val(v.arr_data[i]);
        }
        puts("]");
    } else if(v.type==YS_STRUCT){
        puts(v.st_obj->name); puts("{");
        for(int i=0;i<v.st_obj->field_count;i++){
            if(i>0) puts(", ");
            puts(v.st_obj->field_names[i]); puts(": ");
            ys_print_val(v.st_obj->field_vals[i]);
        }
        puts("}");
    } else if(v.type==YS_CAP){
        puts("<cap:"); puts(v.cap_obj->path); puts(">");
    } else if(v.type==YS_BUF){
        char tb[64]; snprintf(tb,sizeof(tb),"<buf:%d bytes>",v.buf_len); puts(tb);
    } else if(v.type==YS_TENSOR){
        puts("tensor([");
        int n=v.ten_len<8?v.ten_len:8;
        for(int i=0;i<n;i++){
            char tb[32]; snprintf(tb,sizeof(tb),"%g",v.ten_data[i]);
            if(i>0) puts(", ");
            puts(tb);
        }
        if(v.ten_len>8) puts(", ...");
        puts("])");
    } else {
        puts("nil");
    }
}

/*  Forward  */
Val eval_block(Node *b,Env *parent);


/*  Safe eval: always reads g_return_val after eval_node  */
#define EVAL_SAFE(n, env, dest) do {     eval_node((n),(env));     memcpy(&(dest), &g_return_val, sizeof(Val)); } while(0)

/*  Return signal  */
_Thread_local int g_returning=0;
_Thread_local Val g_return_val;
static _Thread_local int g_cur_line=0;
static _Thread_local int g_ann_depth=0;

#define MAX_GRANTED_CAPS 64
char g_granted_caps[MAX_GRANTED_CAPS][64];
int g_granted_count=0;

int cap_is_granted(const char *name){
    for(int i=0;i<g_granted_count;i++)
        if(strcmp_u(g_granted_caps[i],name)==0) return 1;
    return 0;
}

_Thread_local int g_throwing=0;
_Thread_local char g_throw_msg[512];
_Thread_local Val g_throw_val;

/* Raise a catchable error from C. Callers `return ys_throw_msg(...)` (nil). */
Val ys_throw_msg(const char *msg){
    snprintf(g_throw_msg,sizeof(g_throw_msg),"%s",msg?msg:"error");
    g_throw_val=make_err(g_throw_msg);
    g_throwing=1;
    return make_nil();
}

/* One definition of `==` shared by the interpreter, the VM and assert_eq.
   (The interpreter used to compare everything via val_int(): 1.5==1.2 was true,
   nil==0 was true and any two arrays were equal.) */
int ys_vals_equal(Val a, Val b){
    if(a.type!=b.type){
        if((a.type==YS_INT&&b.type==YS_FLOAT)||(a.type==YS_FLOAT&&b.type==YS_INT))
            return val_float(a)==val_float(b);
        return 0;
    }
    switch(a.type){
        case YS_NIL:   return 1;
        case YS_INT:   return a.ival==b.ival;
        case YS_ENUM:  return strcmp(a.sval?a.sval:"",b.sval?b.sval:"")==0;
        case YS_FLOAT: return a.fval==b.fval;
        case YS_BOOL:  return a.bval==b.bval;
        case YS_STR:
        case YS_ERR:   return strcmp(a.sval?a.sval:"",b.sval?b.sval:"")==0;
        case YS_FN:    return a.fn_node==b.fn_node&&a.fn_env==b.fn_env;
        case YS_ARR:
            if(a.arr_len!=b.arr_len) return 0;
            if(a.arr_data==b.arr_data) return 1;
            for(int i=0;i<a.arr_len;i++) if(!ys_vals_equal(a.arr_data[i],b.arr_data[i])) return 0;
            return 1;
        case YS_STRUCT:
            if(strcmp(a.st_obj->name,b.st_obj->name)!=0||a.st_obj->field_count!=b.st_obj->field_count) return 0;
            for(int i=0;i<a.st_obj->field_count;i++){
                if(strcmp(a.st_obj->field_names[i],b.st_obj->field_names[i])!=0) return 0;
                if(!ys_vals_equal(a.st_obj->field_vals[i],b.st_obj->field_vals[i])) return 0;
            }
            return 1;
        case YS_BUF:
            if(a.buf_len!=b.buf_len) return 0;
            if(a.buf_data==b.buf_data) return 1;
            return memcmp(a.buf_data,b.buf_data,(size_t)a.buf_len)==0;
        case YS_TENSOR:
            if(a.ten_len!=b.ten_len) return 0;
            if(a.ten_data==b.ten_data) return 1;
            for(int i=0;i<a.ten_len;i++) if(a.ten_data[i]!=b.ten_data[i]) return 0;
            return 1;
        default:       return 0;
    }
}

/* Imported/module sources must outlive their parse (the AST is kept for the whole run).
   Keep them in a registry so they are tracked, never leaked, and never truncated. */
static char **g_kept_srcs=NULL; static int g_kept_n=0, g_kept_cap=0;
static void ys_keep_src(char *p){
    if(g_kept_n==g_kept_cap){
        int nc=g_kept_cap?g_kept_cap*2:16;
        char **nb=(char**)realloc(g_kept_srcs,(size_t)nc*sizeof(char*));
        if(!nb) return;
        g_kept_srcs=nb; g_kept_cap=nc;
    }
    g_kept_srcs[g_kept_n++]=p;
}
/* Read a whole file; NULL on failure. Caller registers it with ys_keep_src(). */
static char *ys_slurp(FILE *f,int *out_len){
    size_t cap=65536,len=0; char *buf=(char*)malloc(cap); if(!buf) return NULL;
    for(;;){
        if(len+32768+1>cap){ cap*=2; char *nb=(char*)realloc(buf,cap); if(!nb){ free(buf); return NULL; } buf=nb; }
        size_t r=fread(buf+len,1,cap-len-1,f); if(r==0) break; len+=r;
    }
    buf[len]=0; *out_len=(int)len; return buf;
}

/* Recursion guard: the interpreter recurses on the C stack. */
static _Thread_local int g_call_depth=0;
#define CALL_GUARD_ENTER() do{ if(g_call_depth>=YS_MAX_CALL_DEPTH){ \
    return ys_throw_msg("maximum call depth exceeded (infinite recursion?)"); } g_call_depth++; }while(0)
#define CALL_GUARD_LEAVE() (g_call_depth--)
_Thread_local int g_breaking=0;
_Thread_local int g_continuing=0;
int g_assert_count=0;

static int lev_dist(const char *a, const char *b){
    int la=0,lb=0;
    while(a[la])la++;
    while(b[lb])lb++;
    if(la>16||lb>16) return 99;
    static int dp[17][17];
    for(int i=0;i<=la;i++) dp[i][0]=i;
    for(int j=0;j<=lb;j++) dp[0][j]=j;
    for(int i=1;i<=la;i++)
        for(int j=1;j<=lb;j++){
            int cost=(a[i-1]==b[j-1])?0:1;
            int del=dp[i-1][j]+1,ins=dp[i][j-1]+1,sub=dp[i-1][j-1]+cost;
            dp[i][j]=del<ins?(del<sub?del:sub):(ins<sub?ins:sub);
        }
    return dp[la][lb];
}

char g_imported_modules[64][512];
int  g_nimported=0;
static int g_idepth=0;
static char g_istack[16][512];
static int icached(const char *p){int i;for(i=0;i<g_nimported;i++)if(!strcmp(g_imported_modules[i],p))return 1;return 0;}
static int icirc(const char *p){int i;for(i=0;i<g_idepth;i++)if(!strcmp(g_istack[i],p))return 1;return 0;}
static void ipush(const char *p){if(g_idepth<16){snprintf(g_istack[g_idepth],512,"%s",p);g_idepth++;}}
static void ipop(void){if(g_idepth>0)g_idepth--;}
static void iadd(const char *p){if(g_nimported<64){snprintf(g_imported_modules[g_nimported],512,"%s",p);g_nimported++;}}
static void iresolve(const char *raw,char *out,int sz){
    extern char g_src_dir[512];
    const char *base=(g_src_dir[0])?g_src_dir:".";
    char tmp[1024];
    /* cap input lengths to avoid truncation */
    int blen=(int)strlen(base); if(blen>400)blen=400;
    int rlen=(int)strlen(raw);  if(rlen>500)rlen=500;
    int rel=(raw[0]=='.'&&(raw[1]=='/'||raw[1]=='.'));
    if(rel){
        snprintf(tmp,sizeof(tmp),"%.*s/%.*s",blen,base,rlen,raw);
    } else {
        snprintf(tmp,sizeof(tmp),"%.*s/%.*s",blen,base,rlen,raw);
        FILE*f2=fopen(tmp,"r");
        if(f2){fclose(f2);}
        else{snprintf(tmp,sizeof(tmp),"%.*s",rlen,raw);}
    }
    /* safe copy to out */
    int tl=(int)strlen(tmp);
    if(tl>=sz) tl=sz-1;
    memcpy(out,tmp,tl); out[tl]=0;
    /* auto-append .y */
    int l=(int)strlen(out);
    if(l>1&&!(out[l-2]=='.'&&out[l-1]=='y')&&l+2<sz){out[l]='.';out[l+1]='y';out[l+2]=0;}
}

/*  Runtime error  */
char g_src_file[512]={0};
void ys_error(int line, int col, const char *msg){
    char buf[512]; int n=0;
    if(g_src_file[0]){for(int i=0;g_src_file[i]&&n<200;i++)buf[n++]=g_src_file[i];buf[n++]=':';}else{buf[n++]='[';buf[n++]='Y';buf[n++]='S';buf[n++]=']';buf[n++]=':';}
    if(line>0){
        char tmp[16];int ti=0,ln=line;
        do{tmp[ti++]=(char)('0'+(ln%10));ln/=10;}while(ln>0);
        while(ti>0){buf[n++]=tmp[--ti];}
        buf[n++]=':';
        if(col>0){ti=0;int cn=col;do{tmp[ti++]=(char)('0'+(cn%10));cn/=10;}while(cn>0);while(ti>0)buf[n++]=tmp[--ti];buf[n++]=':';}
    }
    buf[n++]=' ';
    for(int i=0;msg[i]&&n<500;i++) buf[n++]=msg[i];
    buf[n++]='\n'; buf[n]=0;
    fflush(stdout); fputs(buf,stderr);
}

/*  struct registry  */
#define MAX_STRUCTS 16
static struct {
    char name[32];
    char fields[8][32];
    int  nfields;
} structs[MAX_STRUCTS];
static int nstructs=0;

/*  impl method registry  */
#define MAX_METHODS 64
static struct {
    char struct_name[32];
    char method_name[32];
    Node *fn_node;
} methods[MAX_METHODS];
static int nmethods=0;

/*  eval_node  */

static void interp_grow(char **buf, int *cap, int need){
    if(need <= *cap) return;
    int nc = (*cap < 256) ? 256 : *cap;
    while(nc < need){
        if(nc > (1 << 29)) break;
        nc *= 2;
    }
    char *nb = (char*)realloc(*buf, (size_t)nc);
    if(nb){ *buf = nb; *cap = nc; }
}
static void interp_chr(char **buf, int *len, int *cap, char c){
    interp_grow(buf, cap, *len + 2);
    if(*len + 1 < *cap){ (*buf)[(*len)++] = c; (*buf)[*len] = 0; }
}
static void interp_str(char **buf, int *len, int *cap, const char *p){
    if(!p) return;
    int n = (int)strlen(p);
    interp_grow(buf, cap, *len + n + 1);
    if(*len + n < *cap){ memcpy(*buf + *len, p, (size_t)n); *len += n; (*buf)[*len] = 0; }
}

/*  String interpolation: "Hello {name}!"  */
static Val eval_interp_str(const char *s, Env *env){
    int ocap = 256, oi = 0;
    char *out = (char*)malloc((size_t)ocap);
    if(!out) return make_str("");
    out[0] = 0;
    int i=0;
    while(s[i]){
        if(s[i]=='{'){
            i++;
            /* collect expression source until matching } */
            char expr[256]; int ei=0;
            int depth=1;
            while(s[i]&&ei<254){
                if(s[i]=='{') depth++;
                if(s[i]=='}'){depth--;if(depth==0){i++;break;}}
                expr[ei++]=s[i++];
            }
            expr[ei]=0;
            if(ei==0) continue;

            {
                int all_digits=1;
                for(int _di=0;_di<ei;_di++) if(expr[_di]<'0'||expr[_di]>'9'){all_digits=0;break;}
                if(all_digits){
                    interp_chr(&out, &oi, &ocap, '{');
                    interp_str(&out, &oi, &ocap, expr);
                    interp_chr(&out, &oi, &ocap, '}');
                    continue;
                }
            }
            Lexer el; lex_init(&el,expr,ei);
            parser_pool_save();
            Node *en=parse_program(&el);
            Val rv=make_nil();
            if(en&&en->stmtc>0) rv=eval_node(en->stmts[0],env);
            parser_pool_restore();
            if(rv.type==YS_INT){
                char tb[32]; snprintf(tb,sizeof(tb),"%lld",(long long)rv.ival);
                interp_str(&out, &oi, &ocap, tb);
            } else if(rv.type==YS_FLOAT){
                char tb[64];
                snprintf(tb,sizeof(tb),"%.6f",rv.fval);
                int dot=-1,last2=0;
                for(int _i=0;tb[_i];_i++){if(tb[_i]=='.')dot=_i;last2=_i;}
                if(dot>=0){while(last2>dot+1&&tb[last2]=='0')last2--;}
                tb[last2+1]=0;
                interp_str(&out, &oi, &ocap, tb);
            } else if(rv.type==YS_STR){
                interp_str(&out, &oi, &ocap, rv.sval);
            } else if(rv.type==YS_ARR){
                interp_chr(&out, &oi, &ocap, '[');
                for(int _ai=0;_ai<rv.arr_len;_ai++){
                    Val _el=rv.arr_data[_ai];
                    if(_el.type==YS_INT){
                        char tb[32]; snprintf(tb,sizeof(tb),"%lld",(long long)_el.ival);
                        interp_str(&out, &oi, &ocap, tb);
                    } else if(_el.type==YS_STR){
                        interp_str(&out, &oi, &ocap, _el.sval);
                    } else {
                        interp_chr(&out, &oi, &ocap, '?');
                    }
                    if(_ai<rv.arr_len-1) interp_str(&out, &oi, &ocap, ", ");
                }
                interp_chr(&out, &oi, &ocap, ']');
            } else if(rv.type==YS_BOOL){
                interp_str(&out, &oi, &ocap, rv.bval?"true":"false");
            } else if(rv.type==YS_NIL){
                interp_str(&out, &oi, &ocap, "nil");
            }
        } else if(s[i]=='\\' && s[i+1]=='{'){
            interp_chr(&out, &oi, &ocap, '{'); i+=2;
        } else {
            interp_chr(&out, &oi, &ocap, s[i++]);
        }
    }
    Val res = make_str_n(out, oi);
    free(out);
    return res;
}

/*  Module function call — in separate fn to reduce eval_node stack frame  */
__attribute__((noinline))
static Val call_module_fn(Val *fv2, Node *n, Env *env){
    Node *fd=fv2->fn_node;
    Env *ce=(fv2->fn_env)?((Env*)fv2->fn_env):env;
    Env *fe=env_new(ce);
    int arg_start=(n->argc>fd->argc)?1:0;
    for(int i=0;i<fd->argc&&(i+arg_start)<n->argc;i++){
        Val arg=eval_node(n->args[i+arg_start],env);
        env_def(fe,fd->field_names[i],arg);
    }
    g_returning=0;
    int saved=envidx;
    static Val _mod_result;
    CALL_GUARD_ENTER();
    { Val _tmp=eval_block(fd->body,fe);
      memcpy(&_mod_result,&_tmp,sizeof(Val)); }
    CALL_GUARD_LEAVE();
    env_restore(saved);
    if(g_returning){ memcpy(&_mod_result,&g_return_val,sizeof(Val)); }
    g_returning=0;
    return _mod_result;
}

static char *build_qualified_name(Node *left_chain, const char *tail_name, char *out, int outsz){
    Node *chain[8]; int depth=0;
    Node *cur2=left_chain;
    while(cur2&&depth<8){
        chain[depth++]=cur2;
        if(cur2->kind==ND_DOT) cur2=cur2->left;
        else break;
    }
    int qi=0;
    for(int ci=depth-1;ci>=0;ci--){
        const char *seg=chain[ci]->name;
        int si=0; while(seg[si]&&qi<outsz-2){out[qi++]=seg[si++];}
        out[qi++]='.';
    }
    int mi=0; while(tail_name[mi]&&qi<outsz-1){out[qi++]=tail_name[mi++];}
    out[qi]=0;
    return out;
}

__attribute__((noinline)) Val eval_node(Node *n,Env *env){
    if(!n) return make_nil();
    switch(n->kind){

    case ND_INT:   return make_int(n->ival);
    case ND_FLOAT: return make_float(n->fval);
    case ND_BOOL:  return make_bool((int)n->ival);
    case ND_STR:{
        /* raw string: sentinel \x01 prefix — skip interpolation, return content after sentinel */
        if(n->sval[0]=='\x01') return make_str(n->sval+1);
        /* check for {expr} interpolation */
        int _has_interp=0;
        for(int _i=0;n->sval[_i];_i++) if(n->sval[_i]=='{'){_has_interp=1;break;}
        if(_has_interp) return eval_interp_str(n->sval,env);
        return make_str(n->sval);
    }

    case ND_IDENT:{
        Val *v=env_get(env,n->name);
        if(v) return *v;
        if(strcmp_u(n->name,"nil")==0 || strcmp_u(n->name,"null")==0) return make_nil();
        /* builtin namespace prefixes are not variables */
        { static const char *ns[]={"y","process","sys","cap","gc",NULL};
          for(int _k=0;ns[_k];_k++) if(strcmp(n->name,ns[_k])==0) return make_nil(); }
       
        char suggest[64]=""; int best=99;
        Env *se=env;
        while(se){
            for(int _i=0;_i<se->count;_i++){
                int d=lev_dist(n->name,se->names[_i]);
                if(d>0 && d<best && d<=3){
                    best=d;
                    snprintf(suggest,64,"%s",se->names[_i]);
                }
            }
            se=se->parent;
        }
        char errmsg[256];
        if(suggest[0])
            snprintf(errmsg,sizeof(errmsg),"undefined '%s' — did you mean '%s'?",n->name,suggest);
        else
            snprintf(errmsg,sizeof(errmsg),"undefined '%s'",n->name);
        ys_error(g_cur_line,0,errmsg);
        return make_nil();
    }

    case ND_LET: case ND_VAR:{
        Val v=make_nil();
        if(n->right){
            /* Write result to g_return_val first, then read from it */
            Val _tmp=eval_node(n->right,env);
            if(g_returning==2){
                /* match result */
                memcpy(&v,&g_return_val,sizeof(Val));
                g_returning=0;
            } else if(g_returning==1){
                /* function return propagates up */
                memcpy(&v,&g_return_val,sizeof(Val));
            } else {
                memcpy(&v,&_tmp,sizeof(Val));
                if(v.type==YS_NIL && g_return_val.type!=YS_NIL)
                    memcpy(&v,&g_return_val,sizeof(Val));
            }
        }
        env_def(env,n->name,v); return v;
    }

    case ND_ASSIGN:{
        Val v=eval_node(n->right,env);
        if(n->left&&n->left->kind==ND_IDENT){
            env_set(env,n->left->name,v);
        } else if(n->left&&n->left->kind==ND_INDEX){
           
            Val arr=eval_node(n->left->left,env);
            Val idx=eval_node(n->left->right,env);
            int64_t i64=val_int(idx);
            if(arr.type==YS_ARR){
                if(!arr.arr_data||i64<0||i64>=arr.arr_len) return ys_throw_msg("index out of range");
                arr.arr_data[i64]=v;
            }
            if(n->left->left->kind==ND_IDENT)
                env_set(env,n->left->left->name,arr);
        } else if(n->left&&n->left->kind==ND_DOT){
           
            Val obj=eval_node(n->left->left,env);
            if(obj.type==YS_STRUCT){
                for(int i=0;i<obj.st_obj->field_count;i++){
                    if(strcmp_u(obj.st_obj->field_names[i],n->left->name)==0){
                        obj.st_obj->field_vals[i]=v;
                        break;
                    }
                }
                if(n->left->left->kind==ND_IDENT)
                    env_set(env,n->left->left->name,obj);
            }
        }
        return v;
    }

    /*  Array literal  */
    case ND_ARRAY:{
        int nc = (n->stmtc > 0) ? n->stmtc : n->argc;
       
        int cap = nc > 0 ? nc * 2 : 4;
        Val v=make_nil(); v.type=YS_ARR;
        v.arr_len=nc; v.arr_cap=cap;
        v.arr_data=alloc_arr(cap);
        for(int i=0;i<nc;i++){
            Node *el = (n->stmtc > 0) ? n->stmts[i] : n->args[i];
            v.arr_data[i]=eval_node(el,env);
            if(g_throwing) break;
        }
        return v;
    }

    /*  Array index read  */
    /* struct field access: point.x */
    case ND_DOT:{
       
        {
            char qname[128];
            build_qualified_name(n->left,n->name,qname,sizeof(qname));
            if(strcmp_u(qname,"y.math.pi")==0) return make_float(3.14159265358979323846);
        }
        Val obj=eval_node(n->left,env);
        if(obj.type==YS_STRUCT){
            for(int i=0;i<obj.st_obj->field_count;i++){
                if(strcmp_u(obj.st_obj->field_names[i],n->name)==0)
                    return obj.st_obj->field_vals[i];
            }
            ys_error(g_cur_line,0,"unknown struct field");
            return make_nil();
        }
       
        if(obj.type==YS_ENUM && obj.sval && obj.sval[0]=='e' && obj.sval[1]=='n'
           && obj.sval[2]=='u' && obj.sval[3]=='m' && obj.sval[4]==':'){
            /* look up "EnumName.Variant" in env */
            char qname[128];
            snprintf(qname,sizeof(qname),"%.60s.%.60s",&obj.sval[5],n->name);
            Val *ev=env_get(env,qname);
            if(ev) return *ev;
            return make_nil();
        }
        /* dot on non-struct/non-enum: treat as builtin namespace */
        return make_nil();
    }

    case ND_INDEX:{
        Val arr=eval_node(n->left,env);
        Val idx=eval_node(n->right,env);
        int i=(int)val_int(idx);
        /* struct field access via index */
        if(arr.type==YS_STRUCT){
            const char *fname=n->right->sval;
            for(int j=0;j<arr.st_obj->field_count;j++)
                if(strcmp_u(arr.st_obj->field_names[j],fname)==0)
                    return arr.st_obj->field_vals[j];
            return make_nil();
        }
        if(arr.type!=YS_ARR||!arr.arr_data) return make_nil();
        if(i<0||i>=arr.arr_len) return make_nil();
        return arr.arr_data[i];
    }

    /*  Array index write  */
    case ND_INDEX_SET:{
        Val arr=eval_node(n->left->left,env);
        Val idx=eval_node(n->left->right,env);
        Val val=eval_node(n->right,env);
        int i=(int)val_int(idx);
        if(arr.type==YS_ARR&&arr.arr_data&&i>=0&&i<arr.arr_len)
            arr.arr_data[i]=val;
        if(n->left->left->kind==ND_IDENT)
            env_set(env,n->left->left->name,arr);
        return val;
    }

    /*  Struct definition  */

    case ND_TEST:
        /* In normal interpreter mode, test blocks are skipped.
           Use  ys test file.y  to run them. */
        return make_nil();

    case ND_VM_VALUE:
       
        return *(Val*)(void*)(n->left);

    case ND_ENUM:{
       
        for(int i=0;i<n->stmtc;i++){
            Node *v=n->stmts[i];
            char qname[128];
            snprintf(qname,sizeof(qname),"%s.%s",n->name,v->name);
            Val ev=make_nil(); ev.type=YS_ENUM;
            /* qname doubles as both the env key and the display string */
            ev.slen=(int)strlen(qname);
            ev.sval=gc_strdup(qname);
            env_def(env,qname,ev);
        }
        /* sentinel: env["Direction"] = YS_ENUM with sval="enum:Direction" */
        Val meta=make_nil(); meta.type=YS_ENUM;
        char mbuf[160];
        snprintf(mbuf,sizeof(mbuf),"enum:%s",n->name);
        meta.slen=(int)strlen(mbuf);
        meta.sval=gc_strdup(mbuf);
        env_def(env,n->name,meta);
        return make_nil();
    }
    case ND_STRUCT:{
        if(nstructs<MAX_STRUCTS){
            int si=nstructs++;
            int ni=0;
            while(n->name[ni]&&ni<31){structs[si].name[ni]=n->name[ni];ni++;}
            structs[si].name[ni]=0;
            structs[si].nfields=n->stmtc;
            for(int i=0;i<n->stmtc&&i<8;i++){
                int fi=0;
                const char *fn=n->stmts[i]->name;
                while(fn[fi]&&fi<31){structs[si].fields[i][fi]=fn[fi];fi++;}
                structs[si].fields[i][fi]=0;
            }
        }
        return make_nil();
    }

    /*  Struct literal  */
    case ND_STRUCT_LIT:{
        Val v = make_struct_val(n->name, 0);
        v.st_obj->field_count=n->argc;
        v.st_obj->field_vals=alloc_fld(n->argc);
        {   const char *nm[64]; int nn=n->argc<64?n->argc:64;
            for(int i=0;i<nn;i++) nm[i]=n->field_names[i];
            v.st_obj->field_names=ys_intern_names(nm,nn);
        }
        for(int i=0;i<n->argc;i++) v.st_obj->field_vals[i]=eval_node(n->args[i],env);
        return v;
    }

    /*  impl block — register methods for a struct  */
    case ND_IMPL:{
        for(int i=0;i<n->stmtc;i++){
            Node *fn=n->stmts[i];
            if(fn&&fn->kind==ND_FN&&nmethods<MAX_METHODS){
                int si=nmethods++;
                /* struct name */
                int ni=0;
                while(n->name[ni]&&ni<31){methods[si].struct_name[ni]=n->name[ni];ni++;}
                methods[si].struct_name[ni]=0;
                /* method name */
                int mi=0;
                while(fn->name[mi]&&mi<31){methods[si].method_name[mi]=fn->name[mi];mi++;}
                methods[si].method_name[mi]=0;
                methods[si].fn_node=fn;
            }
        }
        return make_nil();
    }

    case ND_BINOP:{
        /* Short-circuit value-preserving evaluation for OR / AND */
        if(n->op == TK_OR){
            Val L = eval_node(n->left, env);
            int is_err = (L.type==YS_ERR) || (L.type==YS_STRUCT && strcmp_u(L.st_obj->name,"Error")==0);
            if(!is_err && val_bool(L)) return L;
            return eval_node(n->right, env);
        }
        if(n->op == TK_AND){
            Val L = eval_node(n->left, env);
            if(!val_bool(L)) return L;
            return eval_node(n->right, env);
        }
        Val L=eval_node(n->left,env);
        Val R=eval_node(n->right,env);
        int use_f=(L.type==YS_FLOAT||R.type==YS_FLOAT);
        switch(n->op){
        case TK_PLUS:
            if(L.type==YS_STR){
               
                int llen=L.slen, rlen=R.slen;
                Val r=make_nil(); r.type=YS_STR;
                r.sval=gc_alloc_str(llen+rlen+1);
                memcpy(r.sval, L.sval, (size_t)llen);
                memcpy(r.sval+llen, R.sval, (size_t)rlen);
                r.sval[llen+rlen]=0;
                r.slen=llen+rlen;
                return r;
            }
            return use_f?make_float(val_float(L)+val_float(R)):make_int(ys_add(val_int(L),val_int(R)));
        case TK_MINUS:
            return use_f?make_float(val_float(L)-val_float(R))
                        :make_int(ys_sub(val_int(L),val_int(R)));
        case TK_STAR:
            return use_f?make_float(val_float(L)*val_float(R))
                        :make_int(ys_mul(val_int(L),val_int(R)));
        case TK_SLASH:{
            if(use_f){ double dd=val_float(R); if(dd==0.0) return ys_throw_msg("division by zero");
                       return make_float(val_float(L)/dd); }
            int64_t d=val_int(R);
            if(d==0)  return ys_throw_msg("division by zero");
            if(d==-1) return make_int(ys_neg(val_int(L)));      /* INT64_MIN / -1 traps (SIGFPE) on x86 */
            return make_int(val_int(L)/d);}
        case TK_PERCENT:{int64_t d=val_int(R);
            if(d==0)  return ys_throw_msg("modulo by zero");
            if(d==-1) return make_int(0);
            return make_int(val_int(L)%d);}
        case TK_EQEQ: return make_bool(ys_vals_equal(L,R));
        case TK_NEQ:  return make_bool(!ys_vals_equal(L,R));
        case TK_LT:
            if(L.type==YS_STR&&R.type==YS_STR) return make_bool(strcmp_u(L.sval,R.sval)<0);
            return make_bool(use_f?val_float(L)<val_float(R):val_int(L)<val_int(R));
        case TK_GT:
            if(L.type==YS_STR&&R.type==YS_STR) return make_bool(strcmp_u(L.sval,R.sval)>0);
            return make_bool(use_f?val_float(L)>val_float(R):val_int(L)>val_int(R));
        case TK_LTE:
            if(L.type==YS_STR&&R.type==YS_STR) return make_bool(strcmp_u(L.sval,R.sval)<=0);
            return make_bool(use_f?val_float(L)<=val_float(R):val_int(L)<=val_int(R));
        case TK_GTE:
            if(L.type==YS_STR&&R.type==YS_STR) return make_bool(strcmp_u(L.sval,R.sval)>=0);
            return make_bool(use_f?val_float(L)>=val_float(R):val_int(L)>=val_int(R));
        case TK_AND:  return make_bool(val_bool(L)&&val_bool(R));
        case TK_OR:   return make_bool(val_bool(L)||val_bool(R));
        case TK_AMP:   return make_int(val_int(L) &  val_int(R));
        case TK_PIPE:  return make_int(val_int(L) |  val_int(R));
        case TK_CARET: return make_int(val_int(L) ^  val_int(R));
        case TK_SHL:   return make_int(ys_shl(val_int(L),val_int(R)));
        case TK_SHR:   return make_int(ys_shr(val_int(L),val_int(R)));
        default: return make_nil();
        }
    }

    case ND_UNOP:{
        Val v=eval_node(n->left,env);
        if(n->op==TK_MINUS)
            return v.type==YS_FLOAT?make_float(-v.fval):make_int(ys_neg(val_int(v)));
        if(n->op==TK_BANG) return make_bool(!val_bool(v));
        if(n->op==TK_TILDE) return make_int(~val_int(v));
        return v;
    }

    case ND_IF:{
        Val c=eval_node(n->cond,env);
        if(val_bool(c)) return eval_block(n->then,env);
        if(n->els){
            /* else if produces a nested ND_IF, not a block */
            if(n->els->kind==ND_IF) return eval_node(n->els,env);
            return eval_block(n->els,env);
        }
        return make_nil();
    }

    case ND_WHILE:{
        Val last=make_nil();
        while(val_bool(eval_node(n->cond,env))){
            last=eval_block(n->body,env);
            if(g_continuing){ g_continuing=0; continue; }
            if(g_breaking)  { g_breaking=0;   break; }
            if((g_returning&&g_returning!=2)||g_throwing) break;
        }
        return last;
    }

    /* for item in arr   /   for i in start..end */
    case ND_FOR:{
        Val last=make_nil();
        /* range: check AST shape BEFORE evaluating */
        if(n->cond && n->cond->kind==ND_BINOP && n->cond->op==TK_DOTDOT){
            int64_t lo=val_int(eval_node(n->cond->left,env));
            int64_t hi=val_int(eval_node(n->cond->right,env));
            for(int64_t idx=lo; idx<hi; idx++){
                Env *fe=env_new(env);
                env_def(fe,n->name,make_int(idx));
                last=eval_block(n->body,fe);
                if(g_continuing){ g_continuing=0; continue; }
                if(g_breaking)  { g_breaking=0;   break; }
                if(g_returning||g_throwing) break;
            }
        } else {
            Val iter=eval_node(n->cond,env);
            if(iter.type==YS_ARR){
                for(int idx=0;idx<iter.arr_len;idx++){
                    Env *fe=env_new(env);
                    env_def(fe,n->name,iter.arr_data[idx]);
                    last=eval_block(n->body,fe);
                    if(g_continuing){ g_continuing=0; continue; }
                    if(g_breaking)  { g_breaking=0;   break; }
                    if(g_returning||g_throwing) break;
                }
            } else if(iter.type==YS_STR){
                int slen=str_len_u(iter.sval);
                for(int idx=0;idx<slen;idx++){
                    char ch[2]; ch[0]=iter.sval[idx]; ch[1]=0;
                    Env *fe=env_new(env);
                    env_def(fe,n->name,make_str(ch));
                    last=eval_block(n->body,fe);
                    if(g_continuing){ g_continuing=0; continue; }
                    if(g_breaking)  { g_breaking=0;   break; }
                    if(g_returning||g_throwing) break;
                }
            }
        }
        return last;
    }

    case ND_MATCH:{
        Val subject=eval_node(n->cond,env);
        for(int i=0;i<n->argc;i++){
            Node *arm_node=n->arg_data[i];
            if(!arm_node) continue;
            /* support both old-style (pat/body in i*2 slots) and new ND_MATCH_ARM */
            Node *pat, *body, *guard;
            if(arm_node->kind==ND_MATCH_ARM){
                pat=arm_node->left; guard=arm_node->cond; body=arm_node->right;
            } else {
                /* fallback: shouldn't happen but be safe */
                pat=arm_node; guard=NULL; body=NULL;
            }
            if(!pat||!body) continue;
            int matched=0;

            /* wildcard _ */
            if(pat->kind==ND_IDENT && pat->name[0]=='_' && pat->name[1]==0){
                matched=1;
            }
            /* named binding: bare ident (not a known variable) — binds subject */
            else if(pat->kind==ND_IDENT){
                /* always matches and binds subject to this name in a child env */
                matched=1;
            }
            /* range pattern: a..b */
            else if(pat->kind==ND_BINOP && pat->op==TK_DOTDOT){
                int64_t lo=val_int(eval_node(pat->left, env));
                int64_t hi=val_int(eval_node(pat->right,env));
                int64_t sv=val_int(subject);
                matched=(sv>=lo && sv<hi);
            }
            /* literal patterns */
            else {
                Val pv=eval_node(pat,env);
                if(subject.type==YS_INT   && pv.type==YS_INT)  matched=(subject.ival==pv.ival);
                else if(subject.type==YS_FLOAT && pv.type==YS_FLOAT) matched=(subject.fval==pv.fval);
                else if(subject.type==YS_BOOL  && pv.type==YS_BOOL)  matched=(subject.bval==pv.bval);
                else if(subject.type==YS_STR   && pv.type==YS_STR)   matched=(strcmp_u(subject.sval,pv.sval)==0);
                else if(subject.type==YS_ENUM  && pv.type==YS_ENUM)  matched=(strcmp_u(subject.sval,pv.sval)==0);
                else if(subject.type==YS_INT   && pv.type==YS_FLOAT) matched=((double)subject.ival==pv.fval);
                else matched=0;
            }

            if(matched){
                /* create arm env and bind name if pattern is a named ident */
                Env *arm_env=env;
                int is_binding=(pat->kind==ND_IDENT && !(pat->name[0]=='_' && pat->name[1]==0));
                if(is_binding || guard){
                    arm_env=env_new(env);
                    if(is_binding) env_def(arm_env,pat->name,subject);
                }
                /* guard: evaluate in arm_env so binding is visible */
                if(guard && !val_bool(eval_node(guard,arm_env))){
                    /* guard failed — keep looking */
                    matched=0;
                    continue;
                }
                Val _mv;
                if(body->kind==ND_BLOCK) _mv=eval_block(body,arm_env);
                else _mv=eval_node(body,arm_env);
                if(g_returning==1) return g_return_val;
                if(g_returning==2){ memcpy(&_mv,&g_return_val,sizeof(Val)); g_returning=0; }
                return _mv;
            }
        }
        return make_nil(); /* no arm matched */
    }

    case ND_THROW:{
        Val thrown = n->right ? eval_node(n->right,env) : make_nil();
        /* store message in stable global string */
        if(thrown.type==YS_STRUCT){
            /* Error struct — extract .message field */
            for(int _fi=0;_fi<thrown.st_obj->field_count;_fi++){
                if(thrown.st_obj->field_names[_fi][0]=='m'&&thrown.st_obj->field_names[_fi][1]=='e'){
                    Val _mv=thrown.st_obj->field_vals[_fi];
                    int ci=0; while(_mv.sval[ci]&&ci<510){g_throw_msg[ci]=_mv.sval[ci];ci++;}
                    g_throw_msg[ci]=0; break;
                }
            }
            g_throw_val=thrown; /* keep struct for catch */
            g_throwing=1; return g_throw_val;
        } else if(thrown.type==YS_STR||thrown.type==YS_ERR){
            int ci=0; while(thrown.sval[ci]&&ci<510){g_throw_msg[ci]=thrown.sval[ci];ci++;}
            g_throw_msg[ci]=0;
        } else if(thrown.type==YS_INT){
            /* convert int to string */
            int64_t v=thrown.ival; int neg=v<0; if(neg)v=-v;
            char tb[32]; int ti=0;
            do{tb[ti++]=(char)('0'+(v%10));v/=10;}while(v>0);
            int ci=0; if(neg)g_throw_msg[ci++]='-';
            while(ti>0&&ci<510) g_throw_msg[ci++]=tb[--ti];
            g_throw_msg[ci]=0;
        } else {
            g_throw_msg[0]='e';g_throw_msg[1]='r';g_throw_msg[2]='r';g_throw_msg[3]=0;
        }
        g_throw_val=make_err(g_throw_msg);
        g_throwing=1;
        return g_throw_val;
    }

    case ND_TRY:{
        /* run try body; catch any throw */
        g_throwing=0;
        Val result=eval_block(n->then,env);
        if(g_throwing){
            g_throwing=0;
            if(n->els){
                Env *ce=env_new(env);
                if(n->name[0]){
                    /* pass struct error directly, else wrap as string */
                    if(g_throw_val.type==YS_STRUCT)
                        env_def(ce,n->name,g_throw_val);
                    else
                        env_def(ce,n->name,make_str(g_throw_msg));
                }
                int saved=envidx;
                result=eval_block(n->els,ce);
                env_restore(saved);
            }
        }
        return result;
    }

    case ND_SPAWN:
        ys_spawn_block(n->body, env);
        return make_nil();

    case ND_BLOCK: return eval_block(n,env);

    case ND_FN_LIT:{
        Val v=make_nil(); v.type=YS_FN; v.fn_node=n;
        v.fn_env=(void*)env; /* capture current environment */
        return v;
    }

    case ND_FN:{
        Val v=make_nil(); v.type=YS_FN; v.fn_node=n;
        /* annotation info lives in fn_node->type and fn_node->sval */
        env_def(env,n->name,v); return v;
    }

    case ND_CALL:{
       
        int is_deep_chain = (n->left && n->left->kind==ND_DOT);
        if(!is_deep_chain && (
            n->name[0]=='@'
            ||strcmp_u(n->name,"y.print")==0 ||strcmp_u(n->name,"print")==0
            ||strcmp_u(n->name,"y.println")==0||strcmp_u(n->name,"println")==0
            ||strcmp_u(n->name,"y.input")==0  ||strcmp_u(n->name,"input")==0
            ||strcmp_u(n->name,"y.input_int")==0
            ||strcmp_u(n->name,"y.input_float")==0
            ||strcmp_u(n->name,"y.len")==0    ||strcmp_u(n->name,"len")==0
            ||strcmp_u(n->name,"y.abs")==0    ||strcmp_u(n->name,"abs")==0
            ||strcmp_u(n->name,"y.str")==0    ||strcmp_u(n->name,"str")==0
            ||strcmp_u(n->name,"y.int")==0    ||strcmp_u(n->name,"int")==0
            ||strcmp_u(n->name,"y.float")==0  ||strcmp_u(n->name,"float")==0
            ||strcmp_u(n->name,"y.bool")==0   ||strcmp_u(n->name,"bool")==0
            ||strcmp_u(n->name,"y.push")==0   ||strcmp_u(n->name,"push")==0
            ||strcmp_u(n->name,"y.pop")==0    ||strcmp_u(n->name,"pop")==0
            ||strcmp_u(n->name,"y.sort")==0   ||strcmp_u(n->name,"sort")==0
            ||strcmp_u(n->name,"y.range")==0  ||strcmp_u(n->name,"range")==0
            ||strcmp_u(n->name,"y.zip")==0    ||strcmp_u(n->name,"zip")==0
            ||strcmp_u(n->name,"y.flatten")==0||strcmp_u(n->name,"flatten")==0
            ||strcmp_u(n->name,"y.sum")==0    ||strcmp_u(n->name,"sum")==0
            ||strcmp_u(n->name,"y.map")==0    ||strcmp_u(n->name,"map")==0
            ||strcmp_u(n->name,"y.filter")==0 ||strcmp_u(n->name,"filter")==0
            ||strcmp_u(n->name,"y.reduce")==0 ||strcmp_u(n->name,"reduce")==0
            ||strcmp_u(n->name,"y.each")==0   ||strcmp_u(n->name,"each")==0
            ||strcmp_u(n->name,"y.min_arr")==0||strcmp_u(n->name,"y.max_arr")==0
            ||strcmp_u(n->name,"y.exit")==0   ||strcmp_u(n->name,"exit")==0
            ||strcmp_u(n->name,"or")==0       ||strcmp_u(n->name,"default")==0
           
            ||strcmp_u(n->name,"assert")==0
            ||strcmp_u(n->name,"assert_eq")==0
            ||strcmp_u(n->name,"assert_neq")==0
            ||strcmp_u(n->name,"assert_true")==0
            ||strcmp_u(n->name,"assert_false")==0
            ||strcmp_u(n->name,"assert_nil")==0))
            return call_builtin(n->name,n->args,n->argc,env);

        /* dot calls — build fully qualified name (handles y.math.sqrt etc) */
        if(n->left){
            char qname[128];
            Node *chain[8]; int depth=0;
            Node *cur2=n->left;
            while(cur2&&depth<8){
                chain[depth++]=cur2;
                if(cur2->kind==ND_DOT) cur2=cur2->left;
                else break;
            }
            int qi=0;
            for(int ci=depth-1;ci>=0;ci--){
                const char *seg=chain[ci]->name;
                int si=0; while(seg[si]&&qi<120){qname[qi++]=seg[si++];}
                qname[qi++]='.';
            }
            const char *mth=n->name;
            int mi=0; while(mth[mi]&&qi<126){qname[qi++]=mth[mi++];}
            qname[qi]=0;
            if(strncmp(qname,"y.",2)==0||strncmp(qname,"chan.",5)==0||qname[0]=='@')
                return call_builtin(qname,n->args,n->argc,env);
            Val obj_val=eval_node(n->left,env);
            if(obj_val.type==YS_STRUCT && strcmp_u(obj_val.st_obj->name,"Chan")==0){
                return ys_chan_method(obj_val,n->name,n->args,n->argc,env);
            }
            /* impl method call: look up method in registry */
            if(obj_val.type==YS_STRUCT){
                for(int mi2=0;mi2<nmethods;mi2++){
                    if(strcmp_u(methods[mi2].struct_name,obj_val.st_obj->name)==0
                    && strcmp_u(methods[mi2].method_name,n->name)==0){
                        Node *fd=methods[mi2].fn_node;
                        Env *fe=env_new(env);
                        /* in a dot call: args[0]=obj, args[1..]=explicit args
                           fn params: field_names[0]="self", field_names[1..]=rest */
                        if(fd->argc>0 && strcmp_u(fd->field_names[0],"self")==0){
                            env_def(fe,"self",obj_val);
                            /* explicit args start at n->args[1] (args[0] is obj) */
                            for(int pi=1;pi<fd->argc&&pi<n->argc;pi++){
                                Val arg=eval_node(n->args[pi],env);
                                env_def(fe,fd->field_names[pi],arg);
                            }
                        } else {
                            /* no self param — bind explicit args starting at args[1] */
                            for(int pi=0;pi<fd->argc&&(pi+1)<n->argc;pi++){
                                Val arg=eval_node(n->args[pi+1],env);
                                env_def(fe,fd->field_names[pi],arg);
                            }
                        }
                        g_returning=0; g_breaking=0; g_continuing=0;
                        int saved=envidx;
                        CALL_GUARD_ENTER();
                        Val result=eval_block(fd->body,fe);
                        CALL_GUARD_LEAVE();
                        env_restore(saved);
                        if(g_returning){ memcpy(&result,&g_return_val,sizeof(Val)); }
                        g_returning=0;
                        return result;
                    }
                }
                /* field access or field fn call */
                for(int fi=0;fi<obj_val.st_obj->field_count;fi++){
                    if(strcmp_u(obj_val.st_obj->field_names[fi],n->name)==0){
                        Val fv2=obj_val.st_obj->field_vals[fi];
                        if(fv2.type==YS_FN&&fv2.fn_node){
                            return call_module_fn(&fv2,n,env);
                        }
                        return obj_val.st_obj->field_vals[fi];
                    }
                }
            }
            return call_builtin(qname,n->args,n->argc,env);
        }

        /* user function */
        Val *fv=env_get(env,n->name);
        if(fv&&fv->type==YS_FN&&fv->fn_node){
            Node *fn_def=fv->fn_node;
            /* use captured env for closures, call-site env for named fns */
            Env *closure_env=(fv->fn_env)?((Env*)fv->fn_env):env;

            /* reset return signal before any annotation side effects */
            g_returning=0;

            /* fire annotation only on outermost call, not recursive re-entry */
            {
                const char *ann_t = fn_def->type; /* annotation type from AST */
                const char *ann_a = fn_def->sval; /* annotation arg from AST */
                if(g_ann_depth==0 && ann_t[0]){
                    /*  @intent → stderr  */
                    if(ann_t[0]=='i'&&ann_t[1]=='n'){
                        fputs("[scheduler] intent=",stderr);
                        fputs(ann_a[0]?ann_a:"unspecified",stderr);
                        fputs(" fn=",stderr); fputs(n->name,stderr); fputs("\n",stderr);
                        fflush(stderr);
                    }
                    /*  @audit → stderr  */
                    else if(ann_t[0]=='a'&&ann_t[1]=='u'){
                        fputs("[audit] tag=",stderr);
                        fputs(ann_a[0]?ann_a:"untagged",stderr);
                        fputs(" fn=",stderr); fputs(n->name,stderr);
                        fputs(" args=",stderr);
                        char ac[2]; ac[0]=(char)('0'+(n->argc<9?n->argc:9)); ac[1]=0;
                        fputs(ac,stderr); fputs("\n",stderr);
                        fflush(stderr);
                    }
                    /*  @cap → enforce, don't just log  */
                    else if(ann_t[0]=='c'&&ann_t[1]=='a'){
                        char missing[64]; missing[0]=0;
                        char buf[64]; int bl=0;
                        for(int ci=0;;ci++){
                            char c=ann_a[ci];
                            if(c==';'||c==0){
                                buf[bl]=0;
                                if(bl>0 && !cap_is_granted(buf)){
                                    if(missing[0]) { size_t ml=strlen(missing); if(ml<62) missing[ml]=',',missing[ml+1]=0; }
                                    size_t ml2=strlen(missing);
                                    int bi=0; while(buf[bi]&&ml2<62){ missing[ml2++]=buf[bi++]; }
                                    missing[ml2]=0;
                                }
                                bl=0;
                                if(c==0) break;
                            } else if(bl<62){ buf[bl++]=c; }
                        }
                        if(missing[0]){
                            g_throwing=1;
                            snprintf(g_throw_msg,sizeof(g_throw_msg),
                                "capability denied: fn '%.40s' requires '%.60s' (not granted)",
                                n->name, missing);
                        }
                    }
                }
            }
            if(g_throwing) return make_nil(); /* @cap denial set this above — don't run the body */

            Env *fe=env_new(closure_env);
            for(int i=0;i<fn_def->argc&&i<n->argc;i++){
                Val arg=eval_node(n->args[i],env);
                env_def(fe,fn_def->field_names[i],arg);
            }
            g_returning=0;
            g_breaking=0;   /* break/continue must not leak out of a function call */
            g_continuing=0;
            /* don't reset g_throwing — let it propagate to try/catch */
            if(fn_def->type[0]) g_ann_depth++;
            CALL_GUARD_ENTER();
            Val result=eval_block(fn_def->body,fe);
            CALL_GUARD_LEAVE();
            if(fn_def->type[0]) g_ann_depth--;
            if(!g_throwing) g_returning=0; /* preserve throw signal */
            return result;
        }
        return make_nil();
    }

    case ND_MODULE:{
        /* import "file.y" as name — run file, collect fns into namespace struct */
        FILE *mf=fopen(n->sval,"r");
        if(!mf){
            /* try relative to source dir */
            char rel[640]; int di=0;
            while(g_src_dir[di]&&di<510){rel[di]=g_src_dir[di];di++;}
            int si=0; while(n->sval[si]&&di<638){rel[di++]=n->sval[si++];} rel[di]=0;
            mf=fopen(rel,"r");
        }
        if(!mf){ ys_error(g_cur_line,0,"cannot open module file"); return make_nil(); }
        int msz=0; char *mod_src=ys_slurp(mf,&msz);
        fclose(mf);
        if(!mod_src){ ys_error(g_cur_line,0,"out of memory"); return make_nil(); }
        ys_keep_src(mod_src);
        /* parse and eval in isolated env */
        Lexer ml; lex_init(&ml,mod_src,msz);
        int mperr0=ys_parse_error_count();
        Node *mprog=parse_program(&ml);
        if(ys_parse_error_count()>mperr0) return ys_throw_msg("syntax error in imported module");
        Env *menv=env_new(NULL); /* isolated namespace */
        for(int i=0;i<mprog->stmtc;i++) eval_node(mprog->stmts[i],menv);
        /* collect all definitions into a module Val (YS_STRUCT) */
        Val mod = make_struct_val(n->name, 0);
        mod.st_obj->field_count=menv->count;
        mod.st_obj->field_vals=alloc_fld(menv->count+1);
        mod.st_obj->field_names=alloc_nm(menv->count+1);
        for(int i=0;i<menv->count;i++){
            for(int j=0;j<32;j++) mod.st_obj->field_names[i][j]=menv->names[i][j];
            mod.st_obj->field_vals[i]=menv->vals[i];
           
            if(mod.st_obj->field_vals[i].type==YS_FN && !mod.st_obj->field_vals[i].fn_env)
                mod.st_obj->field_vals[i].fn_env=(void*)menv;
        }
        env_def(env,n->name,mod);
        return mod;
    }

    case ND_IMPORT:{
        char resolved[512]; iresolve(n->sval,resolved,sizeof(resolved));
        if(icached(resolved)) return make_nil();
        if(icirc(resolved)){ys_error(g_cur_line,0,"circular import");return make_nil();}
        ipush(resolved);
       
        FILE *impf=fopen(resolved,"r");
        if(!impf){char em[300];snprintf(em,sizeof(em),"cannot import: %s",resolved);
                  ys_error(g_cur_line,0,em);ipop();return make_nil();}
        int sz=0; char *import_src=ys_slurp(impf,&sz);
        fclose(impf);
        if(!import_src){ys_error(g_cur_line,0,"out of memory");ipop();return make_nil();}
        ys_keep_src(import_src);
        extern char g_src_dir[512];
        char odir[512],ofile[512];
        snprintf(odir,512,"%s",g_src_dir);snprintf(ofile,512,"%s",g_src_file);
        {int last=-1,rl=(int)strlen(resolved);
         for(int i=0;i<rl;i++){char ch=resolved[i];if(ch==47||ch==92)last=i;}
         if(last>=0){strncpy(g_src_dir,resolved,last);g_src_dir[last]=0;}
         strncpy(g_src_file,resolved,511); g_src_file[511]=0;}
        Lexer il; lex_init(&il,import_src,sz);
        int perr0=ys_parse_error_count();
        Node *iprog=parse_program(&il);
        if(ys_parse_error_count()>perr0){
            snprintf(g_src_dir,512,"%s",odir);snprintf(g_src_file,512,"%s",ofile);
            ipop();
            return ys_throw_msg("syntax error in imported file");
        }
        eval_program(iprog,env);
        snprintf(g_src_dir,512,"%s",odir);snprintf(g_src_file,512,"%s",ofile);
        iadd(resolved);ipop();
        return make_nil();
    }

    case ND_RETURN:{
        if(n->right){
            Val _rv=eval_node(n->right,env);
            memcpy(&g_return_val,&_rv,sizeof(Val));
        } else {
            memset(&g_return_val,0,sizeof(Val));
        }
       
        if(!g_throwing) g_returning=1;
        return g_return_val;
    }

    case ND_BREAK:
        g_breaking=1;
        return make_nil();

    case ND_CONTINUE:
        g_continuing=1;
        return make_nil();

    default: return make_nil();
    }
}

Val eval_block(Node *b,Env *parent){
    if(!b) return make_nil();
    Env *e=env_new(parent);
    Val last=make_nil();
    for(int i=0;i<b->stmtc;i++){
        gc_maybe();   
        last=eval_node(b->stmts[i],e);
        if(g_returning==2){ memcpy(&last,&g_return_val,sizeof(Val)); g_returning=0; }
        if((g_returning&&g_returning!=2)||g_throwing||g_breaking||g_continuing) break;
    }
   
    int escaped = 0;
    if(last.type==YS_FN && last.fn_env==(void*)e){
        escaped = 1;
    } else if(last.type==YS_ARR){
        for(int i=0;i<last.arr_len;i++)
            if(last.arr_data[i].type==YS_FN && last.arr_data[i].fn_env==(void*)e){ escaped=1; break; }
    } else if(last.type==YS_STRUCT){
        for(int i=0;i<last.st_obj->field_count;i++)
            if(last.st_obj->field_vals[i].type==YS_FN && last.st_obj->field_vals[i].fn_env==(void*)e){ escaped=1; break; }
    }
    if(!escaped) env_free(e);  
    return last;
}

/*  Builtins  */

void ys_sqlite_query_row_cb(void *user_data, int ncol, char **vals, char **names){
    Val *result=(Val*)user_data;
    if(result->arr_len>=255) return; /* matches the max_rows cap passed below; shouldn't trigger */
    Val row=make_nil(); row.type=YS_MAP;
    ys_map_init(&row,8);
    for(int i=0;i<ncol;i++){
        Val k=make_str(names[i]?names[i]:"");
        Val v=vals[i]?make_str(vals[i]):make_nil();
        ys_map_set(&row,k,v);
    }
    result->arr_data[result->arr_len++]=row;
}
Val eval_program(Node *prog,Env *env){
    Val last=make_nil();
    for(int i=0;i<prog->stmtc;i++){
        gc_maybe();                         
        last=eval_node(prog->stmts[i],env);
    }
    Val *mf=env_get(env,"main");
    if(mf&&mf->type==YS_FN&&mf->fn_node){
        Env *fe=env_new(env);
        return eval_block(mf->fn_node->body,fe);
    }
    return last;
}

Val call_builtin_public(const char *name, Val *argv, int argc){
    enum { MAX_BRIDGE_ARGS = 17 }; /* +1 for the synthetic receiver slot */
    Node nodes[MAX_BRIDGE_ARGS];
    Node *args[MAX_BRIDGE_ARGS];
   
    static Val dummy_receiver;
    dummy_receiver=make_nil();
    memset(&nodes[0],0,sizeof(Node));
    nodes[0].kind=ND_VM_VALUE;
    nodes[0].left=(Node*)(void*)&dummy_receiver;
    args[0]=&nodes[0];

    int n = argc>MAX_BRIDGE_ARGS-1 ? MAX_BRIDGE_ARGS-1 : argc;
    for(int i=0;i<n;i++){
        memset(&nodes[i+1],0,sizeof(Node));
        nodes[i+1].kind=ND_VM_VALUE;
        nodes[i+1].left=(Node*)(void*)&argv[i];
        args[i+1]=&nodes[i+1];
    }
    static Env *bridge_env=NULL;
    if(!bridge_env) bridge_env=env_new(NULL);
    return call_builtin(name, args, n+1, bridge_env);
}

Val call_closure_public(Node *fd, Env *ce, Val *argv, int argc){
    Env *fe=env_new(ce);
    for(int i=0;i<fd->argc && i<argc;i++) env_def(fe,fd->field_names[i],argv[i]);
    g_returning=0;
    CALL_GUARD_ENTER();
    Val r=eval_block(fd->body,fe);
    CALL_GUARD_LEAVE();
    if(g_returning){ memcpy(&r,&g_return_val,sizeof(Val)); g_returning=0; }
    return r;
}

void register_impl_methods_public(Node *impl_node){
    for(int i=0;i<impl_node->stmtc;i++){
        Node *fn=impl_node->stmts[i];
        if(fn && fn->kind==ND_FN && nmethods<MAX_METHODS){
            int si=nmethods++;
            int ni=0;
            while(impl_node->name[ni] && ni<31){ methods[si].struct_name[ni]=impl_node->name[ni]; ni++; }
            methods[si].struct_name[ni]=0;
            int mi=0;
            while(fn->name[mi] && mi<31){ methods[si].method_name[mi]=fn->name[mi]; mi++; }
            methods[si].method_name[mi]=0;
            methods[si].fn_node=fn;
        }
    }
}

Val call_method_public(Val obj, const char *method_name, Val *argv, int argc){
    if(obj.type==YS_STRUCT){
        for(int mi=0; mi<nmethods; mi++){
            if(strcmp_u(methods[mi].struct_name,obj.st_obj->name)==0
            && strcmp_u(methods[mi].method_name,method_name)==0){
                Node *fd=methods[mi].fn_node;
                Env *fe=env_new(NULL);
                if(fd->argc>0 && strcmp_u(fd->field_names[0],"self")==0){
                    env_def(fe,"self",obj);
                    for(int pi=1; pi<fd->argc && (pi-1)<argc; pi++)
                        env_def(fe,fd->field_names[pi],argv[pi-1]);
                } else {
                    for(int pi=0; pi<fd->argc && pi<argc; pi++)
                        env_def(fe,fd->field_names[pi],argv[pi]);
                }
                g_returning=0;
                Val result=eval_block(fd->body,fe);
                if(g_returning){ memcpy(&result,&g_return_val,sizeof(Val)); g_returning=0; }
                return result;
            }
        }
       
        for(int fi=0; fi<obj.st_obj->field_count; fi++){
            if(strcmp_u(obj.st_obj->field_names[fi],method_name)==0){
                Val fv=obj.st_obj->field_vals[fi];
                if(fv.type==YS_FN && fv.fn_node && fv.fn_env)
                    return call_closure_public((Node*)fv.fn_node,(Env*)fv.fn_env,argv,argc);
                return fv;
            }
        }
    }
    return make_nil();
}

Val eval_module_public(const char *raw_path, const char *ns_name){
    static char mod_src[65536];
    FILE *mf=fopen(raw_path,"r");
    if(!mf){
        char rel[640]; int di=0;
        while(g_src_dir[di]&&di<510){ rel[di]=g_src_dir[di]; di++; }
        int si=0; while(raw_path[si]&&di<638){ rel[di++]=raw_path[si++]; } rel[di]=0;
        mf=fopen(rel,"r");
    }
    if(!mf) return make_nil();
    int msz=(int)fread(mod_src,1,sizeof(mod_src)-1,mf);
    fclose(mf); mod_src[msz]=0;
    Lexer ml; lex_init(&ml,mod_src,msz);
    Node *mprog=parse_program(&ml);
    Env *menv=env_new(NULL); /* isolated namespace */
    for(int i=0;i<mprog->stmtc;i++) eval_node(mprog->stmts[i],menv);
    Val mod = make_struct_val(ns_name, 0);
    mod.st_obj->field_count=menv->count;
    mod.st_obj->field_vals=alloc_fld(menv->count+1);
    mod.st_obj->field_names=alloc_nm(menv->count+1);
    for(int i=0;i<menv->count;i++){
        for(int j=0;j<32;j++) mod.st_obj->field_names[i][j]=menv->names[i][j];
        mod.st_obj->field_vals[i]=menv->vals[i];
       
        if(mod.st_obj->field_vals[i].type==YS_FN && !mod.st_obj->field_vals[i].fn_env)
            mod.st_obj->field_vals[i].fn_env=(void*)menv;
    }
    return mod;
}