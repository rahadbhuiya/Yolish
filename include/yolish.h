#pragma once
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Platform */
static inline void ys_puts(const char *s){ fputs(s,stdout); fflush(stdout); }
#define puts(s) ys_puts(s)
static inline void ys_print(const char *s){ fputs(s,stdout); fflush(stdout); }

static inline int strcmp_u(const char *a,const char *b){
    if(!a) a="";
    if(!b) b="";
    return strcmp(a,b);
}
static inline int str_len_u(const char *s){ if(!s) return 0; int n=0; while(s[n])n++; return n; }

/* Capability permissions */
#define CAP_READ  1
#define CAP_WRITE 2
#define CAP_EXEC  4

/* Token types */
typedef enum {
    TK_EOF, TK_NL,
    TK_INT, TK_FLOAT, TK_STR, TK_IDENT, TK_BOOL,
    TK_FN, TK_LET, TK_VAR, TK_IF, TK_ELSE, TK_WHILE,
    TK_FOR, TK_IN, TK_RETURN, TK_STRUCT, TK_IMPL,
    TK_MATCH, TK_UNSAFE, TK_TRUE, TK_FALSE, TK_IMPORT,
    TK_TRY, TK_CATCH, TK_THROW, TK_AS,
    TK_BREAK, TK_CONTINUE, TK_ENUM, TK_TEST, TK_SPAWN, TK_EXTERN,
    TK_PLUS, TK_MINUS, TK_STAR, TK_SLASH, TK_PERCENT,
    TK_EQ, TK_EQEQ, TK_NEQ, TK_LT, TK_GT, TK_LTE, TK_GTE,
    TK_AND, TK_OR, TK_NOT, TK_ARROW, TK_FAT_ARROW, TK_DOTDOT, TK_DOT,
    TK_AMP, TK_PIPE, TK_CARET, TK_BANG, TK_SHL, TK_SHR, TK_TILDE,
    TK_LPAREN, TK_RPAREN, TK_LBRACE, TK_RBRACE,
    TK_LBRACKET, TK_RBRACKET, TK_COMMA, TK_COLON,
    TK_SEMICOLON, TK_AT,
} TokenKind;

typedef struct {
    TokenKind   kind;
    const char *start;
    int         len;
    int64_t     ival;
    double      fval;
    int         line;
    int         column;
} Token;

/* AST node types */
typedef enum {
    ND_INT, ND_FLOAT, ND_STR, ND_BOOL, ND_IDENT,
    ND_BINOP, ND_UNOP, ND_ASSIGN, ND_LET, ND_VAR,
    ND_CALL, ND_DOT, ND_INDEX, ND_INDEX_SET,
    ND_IF, ND_WHILE, ND_FOR, ND_RETURN, ND_BLOCK,
    ND_FN, ND_FN_LIT, ND_STRUCT, ND_STRUCT_LIT, ND_MATCH, ND_IMPORT,
    ND_TRY, ND_THROW, ND_MODULE,
    ND_ARRAY,
    ND_BREAK, ND_CONTINUE,
    ND_IMPL,
    ND_MATCH_ARM,
    ND_ENUM, 
    ND_TEST, ND_SPAWN, ND_EXTERN,
    ND_VM_VALUE,
} NodeKind;

typedef struct Node Node;
struct Node {
    NodeKind  kind;
    int64_t   ival;
    double    fval;
    char     *sval;   
    int       op;
    Node     *left;
    Node     *right;
    Node     *cond;
    Node     *then;
    Node     *els;
    Node     *body;
    Node     *arg_data[16];
    Node    **args;
    int       argc;
    Node    **stmts;
    int       stmtc;
    char      name[64];
    char      type[32];
    int       is_mut;
    char      field_names[8][32];
    int       line;  
    int       column;
};

/* Value forward declaration */
typedef struct Val Val;

typedef struct {
    int64_t fd;
    int     perm;
    char    path[128];
} YsCapObj;

typedef struct {
    char  name[32];
    Val  *field_vals;
    char (*field_names)[32];
    int   field_count;
} YsStructObj;

typedef struct {
    Val *keys;
    Val *vals;
    int  len;
    int  cap;
} YsMapObj;

/* Array storage */
#define MAX_ARR 512
struct Val {
    int type;
    union {
        int64_t ival;
        int     bval;
        double  fval;
        struct { char *sval; int slen; };
        struct { Node *fn_node; void *fn_env; };
        struct { Val *arr_data; int arr_len; int arr_cap; };
        struct { uint8_t *buf_data; int buf_len; };
        struct { float *ten_data; int ten_len; };
        YsCapObj    *cap_obj;
        YsStructObj *st_obj;
        YsMapObj    *map_obj;
    };
};

/* Value type constants */
#define YS_NIL    0
#define YS_INT    1
#define YS_FLOAT  2
#define YS_BOOL   3
#define YS_STR    4
#define YS_FN     5
#define YS_CAP    6
#define YS_ARR    7
#define YS_STRUCT 8
#define YS_ERR    9
#define YS_MAP    10
#define YS_BUF    11
#define YS_TENSOR 12
#define YS_ENUM   13

/* Environment */

typedef struct Env Env;
struct Env {
    char (*names)[64]; /* heap array, grows via env_grow() */
    Val   *vals;        /* heap array, grows in lockstep with names */
    int    count;
    int    cap;         /* allocated capacity of names/vals */
    Env   *parent;
};

/* Lexer */
typedef struct {
    const char *src;
    int         pos;
    int         len;
    Token       cur;
    int         line;
    int         column;     
    int         line_start; 
} Lexer;

/* Function prototypes */
void  lex_init    (Lexer *l, const char *src, int len);
Token lex_next    (Lexer *l);
Node *parse_program(Lexer *l);
Val   eval_program(Node *prog, Env *env);
Val   eval_node   (Node *n,    Env *env);
Env  *env_new(Env *parent);
Val  *env_get(Env *e, const char *name);
void  env_set(Env *e, const char *name, Val v);
void  env_def(Env *e, const char *name, Val v);
void  env_free(Env *e);
void  ys_print_val(Val v);
void  ys_error(int line, int column, const char *msg);
void  parser_pool_save(void);
void  parser_pool_restore(void);
extern char g_src_dir[512];
/* compiler target — defined in compiler.c */
typedef enum { TARGET_LINUX, TARGET_WINDOWS, TARGET_MACOS, TARGET_EXPLOIDUS } Target;
int ys_compile(Node *prog, Target target, const char *outfile);
int ys_emit_c(Node *prog, const char *outfile);
void ys_collect_link_flags(Node *prog, char *buf, size_t cap);

extern _Thread_local int  g_throwing;
extern _Thread_local int  g_returning;
extern _Thread_local char g_throw_msg[512];
Val eval_block(Node *b, Env *parent);

Val call_builtin_public(const char *name, Val *argv, int argc);

Val call_closure_public(Node *fd, Env *ce, Val *argv, int argc);
Val *vm_global_lookup_public(const char *name);

void register_impl_methods_public(Node *impl_node);
Val call_method_public(Val obj, const char *method_name, Val *argv, int argc);

Val eval_module_public(const char *raw_path, const char *ns_name);

Val     make_nil(void);
Val     make_int(int64_t v);
Val     make_float(double v);
Val     make_bool(int v);
Val     make_str(const char *s);
Val     make_str_n(const char *s, int len);
Val     make_buf(int len);
Val     make_tensor(int len);
int64_t val_int(Val v);
double  val_float(Val v);
int     val_bool(Val v);
Val    *alloc_arr(int n);
Val    *gc_alloc(int n);
char   *gc_alloc_str(int len);
void    ys_print_val(Val v);
extern int  g_assert_count; 

/* Hardening & runtime helpers */
/* Raise a catchable Yolish error from C code (sets g_throwing). Returns nil. */
Val  ys_throw_msg(const char *msg);
/* Single definition of == for every execution tier (interpreter, VM, assert_eq). */
int  ys_vals_equal(Val a, Val b);
/* Parser diagnostics: number of syntax errors seen since last reset. */
int  ys_parse_error_count(void);
void ys_parse_error_reset(void);
extern _Thread_local Val g_throw_val;
/* --sandbox: builtins that touch the outside world need an explicit --grant. */
extern int g_sandbox;
void ys_cap_grant(const char *name);
/* Field-name tables for struct values: one shared, immutable table per distinct layout. */
char (*ys_intern_names(const char **names,int n))[32];
Val make_struct_val(const char *name, int fc);
Val make_map_val(void);
/* Hard limits (raise deliberately, never silently). */
#define YS_MAX_CALL_DEPTH   6000
#define YS_MAX_STR_BYTES    (256LL*1024*1024)
#define YS_MAX_ARRAY_ELEMS  10000000LL

/* Integer arithmetic with defined (two's-complement wrap) overflow semantics.
   Signed overflow is undefined behaviour in C; the language must not inherit it. */
static inline int64_t ys_add(int64_t a,int64_t b){ return (int64_t)((uint64_t)a+(uint64_t)b); }
static inline int64_t ys_sub(int64_t a,int64_t b){ return (int64_t)((uint64_t)a-(uint64_t)b); }
static inline int64_t ys_mul(int64_t a,int64_t b){ return (int64_t)((uint64_t)a*(uint64_t)b); }
static inline int64_t ys_neg(int64_t a){ return (int64_t)(0-(uint64_t)a); }
static inline int64_t ys_shl(int64_t a,int64_t n){ return (n<0||n>63)?0:(int64_t)((uint64_t)a<<n); }
static inline int64_t ys_shr(int64_t a,int64_t n){ if(n<0||n>63) return a<0?-1:0; return a>>n; }

extern char g_src_file[512];