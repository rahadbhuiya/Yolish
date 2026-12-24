

#include "yolish.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define MAX_NAMES 512

typedef struct {
    char names[MAX_NAMES][128];
    int  count;
    int  parent_start; /* index where parent scope starts */
} CheckEnv;

static int  g_check_errors = 0;
static int  g_check_warnings = 0;
static char g_check_file[512];

typedef struct {
    char name[64];
    int  argc;
} CheckFnSig;

static CheckFnSig g_fnsigs[256];
static int        g_fnsig_count = 0;

static void register_fnsig(const char *name, int argc) {
    if (!name || !name[0] || g_fnsig_count >= 256) return;
    for (int i = 0; i < g_fnsig_count; i++) {
        if (strcmp(g_fnsigs[i].name, name) == 0) {
            g_fnsigs[i].argc = argc;
            return;
        }
    }
    snprintf(g_fnsigs[g_fnsig_count].name, 64, "%s", name);
    g_fnsigs[g_fnsig_count].argc = argc;
    g_fnsig_count++;
}

static int find_fnsig_argc(const char *name, int *out_argc) {
    for (int i = 0; i < g_fnsig_count; i++) {
        if (strcmp(g_fnsigs[i].name, name) == 0) {
            *out_argc = g_fnsigs[i].argc;
            return 1;
        }
    }
    return 0;
}

/* Known builtins / namespaces that are always available */
static const char *k_builtins[] = {
    "y","chan","process","sys","gc","assert","assert_eq","assert_neq",
    "assert_true","assert_false","assert_nil",
    "println","print","true","false","nil",
    NULL
};

static int ce_is_builtin(const char *name) {
    for(int i=0; k_builtins[i]; i++)
        if(strcmp(name, k_builtins[i])==0) return 1;
    return 0;
}

static int ce_defined(CheckEnv *ce, const char *name) {
    if(ce_is_builtin(name)) return 1;
    for(int i=0; i<ce->count; i++)
        if(strcmp(ce->names[i], name)==0) return 1;
    return 0;
}

static void ce_define(CheckEnv *ce, const char *name) {
    if(ce->count < MAX_NAMES-1) {
        snprintf(ce->names[ce->count], 128, "%.127s", name); ce->count++;
    }
}

/* check_error reserved for future error reporting */
static void check_error(int line, int col, const char *msg){
    (void)line;(void)col;
    if(g_check_file[0]) fprintf(stderr,"%s:%d:%d: error: %s\n",g_check_file,line,col,msg);
    else fprintf(stderr,"error: %s\n",msg);
    g_check_errors++;
}

static void check_warn(int line, int col, const char *msg) {
    if(g_check_file[0])
        printf("%s:%d:%d: warning: %s\n", g_check_file, line, col, msg);
    else
        printf("warning line %d: %s\n", line, msg);
    g_check_warnings++;
}

static void check_expr(Node *n, CheckEnv *ce);
static void check_stmt(Node *n, CheckEnv *ce);

static void check_expr(Node *n, CheckEnv *ce) {
    if(!n) return;
    switch(n->kind) {
    case ND_IDENT:
        if(!ce_defined(ce, n->name)) {
            char msg[128];
            snprintf(msg, sizeof(msg), "undefined '%s'", n->name);
            check_warn(n->line, n->column, msg);
        }
        break;
    case ND_BINOP:
    case ND_ASSIGN:
        check_expr(n->left,  ce);
        check_expr(n->right, ce);
        break;
    case ND_UNOP:
        check_expr(n->right, ce);
        break;
    case ND_CALL:
        if (n->name[0] == '@' &&
            (strcmp(n->name, "@link") == 0 || strcmp(n->name, "@include") == 0)) {
            break;
        }
        /* check function name (only for non-method calls) */
        if(!n->left && n->name[0] && !ce_defined(ce, n->name)) {
            /* check if it looks like a dotted builtin (y.println etc.) */
            int has_dot=0;
            for(int i=0;n->name[i];i++) if(n->name[i]=='.')has_dot=1;
            if(!has_dot) {
                char msg[128];
                snprintf(msg,sizeof(msg),"possibly undefined function '%s'",n->name);
                check_warn(n->line, n->column, msg);
            }
        }
        if (!n->left && n->name[0]) {
            int expected_argc = 0;
            if (find_fnsig_argc(n->name, &expected_argc) && n->argc != expected_argc) {
                char msg[128];
                snprintf(msg, sizeof(msg), "function '%s' expects %d argument(s), got %d",
                         n->name, expected_argc, n->argc);
                check_error(n->line, n->column, msg);
            }
        }
        /* check args */
        if(n->left) check_expr(n->left, ce);
        for(int i=0; i<n->argc; i++) check_expr(n->args[i], ce);
        break;
    case ND_DOT:
        check_expr(n->left, ce);
        break;
    case ND_INDEX:
        check_expr(n->left,  ce);
        check_expr(n->right, ce);
        break;
    case ND_ARRAY:
        for(int i=0;i<n->stmtc;i++) check_expr(n->stmts[i],ce);
        break;
    case ND_STRUCT_LIT:
        for(int i=0;i<n->argc;i++) check_expr(n->args[i],ce);
        break;
    case ND_IF:
        check_expr(n->cond, ce);
        check_stmt(n->then, ce);
        if(n->els) check_stmt(n->els, ce);
        break;
    case ND_WHILE:
        check_expr(n->cond, ce);
        check_stmt(n->body, ce);
        break;
    case ND_FN_LIT:
        /* closure — params are defined in body scope */
        { CheckEnv inner=*ce;
          for(int i=0;i<n->argc&&i<8;i++)
              if(n->field_names[i][0]) ce_define(&inner,n->field_names[i]);
          if(n->body) check_stmt(n->body,&inner); }
        break;
    case ND_MATCH:
        if (n->cond) check_expr(n->cond, ce);
        for(int i=0;i<n->argc;i++) {
            Node *arm=n->arg_data[i];
            if(arm&&arm->kind==ND_MATCH_ARM){
                CheckEnv inner=*ce;
                if (arm->left && arm->left->kind == ND_IDENT) {
                    if (!(arm->left->name[0] == '_' && arm->left->name[1] == 0)) {
                        ce_define(&inner, arm->left->name);
                    }
                } else if (arm->left) {
                    check_expr(arm->left, ce);
                }
                if(arm->cond) check_expr(arm->cond,&inner);
                if(arm->right) check_stmt(arm->right,&inner);
            }
        }
        break;
    case ND_TRY:
        if(n->body) check_stmt(n->body,ce);
        /* catch block */
        if(n->els){
            CheckEnv inner=*ce;
            if(n->name[0]) ce_define(&inner,n->name);
            check_stmt(n->els,&inner);
        }
        break;
    default: break;
    }
}

static void check_stmt(Node *n, CheckEnv *ce) {
    if(!n) return;
    switch(n->kind) {
    case ND_LET:
    case ND_VAR: {
        Node *rhs = n->left ? n->left : n->right;
        if(rhs) {
            check_expr(rhs, ce);
            if (n->type[0]) {
                int bad = 0;
                if (strcmp(n->type, "int") == 0 && (rhs->kind == ND_STR || rhs->kind == ND_BOOL || rhs->kind == ND_FLOAT)) bad = 1;
                else if (strcmp(n->type, "float") == 0 && (rhs->kind == ND_STR || rhs->kind == ND_BOOL)) bad = 1;
                else if (strcmp(n->type, "str") == 0 && (rhs->kind == ND_INT || rhs->kind == ND_FLOAT || rhs->kind == ND_BOOL)) bad = 1;
                else if (strcmp(n->type, "bool") == 0 && (rhs->kind == ND_INT || rhs->kind == ND_FLOAT || rhs->kind == ND_STR)) bad = 1;
                if (bad) {
                    char msg[160];
                    snprintf(msg, sizeof(msg), "type mismatch in '%s': annotated as '%s'", n->name, n->type);
                    check_error(n->line, n->column, msg);
                }
            }
        }
        ce_define(ce, n->name);
        break;
    }
    case ND_EXTERN:
        ce_define(ce, n->name);
        register_fnsig(n->name, n->argc);
        break;
    case ND_FN:{
        ce_define(ce, n->name);
        register_fnsig(n->name, n->argc);
        CheckEnv inner = *ce;
        /* function params stored in field_names */
        for(int i=0;i<n->argc&&i<8;i++)
            if(n->field_names[i][0]) ce_define(&inner, n->field_names[i]);
        /* check body */
        if(n->body) check_stmt(n->body, &inner);
        break;
    }
    case ND_STRUCT:
        ce_define(ce, n->name);
        break;
    case ND_ENUM:
        ce_define(ce, n->name);
        for(int i=0;i<n->stmtc;i++){
            char qname[128];
            snprintf(qname,sizeof(qname),"%s.%s",n->name,n->stmts[i]->name);
            ce_define(ce,qname);
            ce_define(ce,n->stmts[i]->name);
        }
        break;
    case ND_IMPL:
        for(int i=0;i<n->stmtc;i++) check_stmt(n->stmts[i],ce);
        break;
    case ND_BLOCK: {
        int terminated = 0;
        for(int i=0;i<n->stmtc;i++) {
            Node *s = n->stmts[i];
            if (terminated && s) {
                check_warn(s->line, s->column, "unreachable code after return/throw");
                terminated = 0;
            }
            check_stmt(s,ce);
            if (s && (s->kind == ND_RETURN || s->kind == ND_THROW)) terminated = 1;
        }
        break;
    }
    case ND_IF:
        check_expr(n->cond, ce);
        if(n->then) check_stmt(n->then, ce);
        if(n->els)  check_stmt(n->els,  ce);
        break;
    case ND_WHILE:
        check_expr(n->cond, ce);
        if(n->body) check_stmt(n->body, ce);
        break;
    case ND_FOR:
        if (n->cond) check_expr(n->cond, ce);
        else if (n->left) check_expr(n->left, ce);
        else if (n->right) check_expr(n->right, ce);
        { CheckEnv inner=*ce; ce_define(&inner,n->name);
          if(n->body) check_stmt(n->body,&inner); }
        break;
    case ND_RETURN:
        if(n->right) check_expr(n->right, ce);
        break;
    case ND_THROW:
        if(n->right) check_expr(n->right, ce);
        break;
    case ND_ASSIGN:
        check_expr(n->right, ce);
        if(n->left) check_expr(n->left, ce);
        break;
    case ND_IMPORT:
        /* nothing to check statically */
        break;
    case ND_TEST:
    case ND_SPAWN:
        /* register test name, check body */
        { CheckEnv inner=*ce;
          if(n->body) check_stmt(n->body,&inner); }
        break;
    default:
        check_expr(n, ce);
        break;
    }
}

static void check_prepopulate(Node *prog, CheckEnv *ce, const char *cur_dir, int depth) {
    if (!prog || depth > 16) return;
    for (int i = 0; i < prog->stmtc; i++) {
        Node *stmt = prog->stmts[i];
        if (!stmt) continue;
        if (stmt->kind == ND_FN)     { ce_define(ce, stmt->name); register_fnsig(stmt->name, stmt->argc); }
        if (stmt->kind == ND_EXTERN) { ce_define(ce, stmt->name); register_fnsig(stmt->name, stmt->argc); }
        if (stmt->kind == ND_STRUCT) ce_define(ce, stmt->name);
        if (stmt->kind == ND_ENUM) {
            ce_define(ce, stmt->name);
            for (int j = 0; j < stmt->stmtc; j++) {
                char q[128];
                snprintf(q, sizeof(q), "%s.%s", stmt->name, stmt->stmts[j]->name);
                ce_define(ce, q);
                ce_define(ce, stmt->stmts[j]->name);
            }
        }
        if (stmt->kind == ND_IMPORT && stmt->sval && stmt->sval[0]) {
            char resolved[512];
            if (stmt->sval[0] == '/' || stmt->sval[0] == '\\' || (stmt->sval[0] && stmt->sval[1] == ':')) {
                snprintf(resolved, sizeof(resolved), "%s", stmt->sval);
            } else if (cur_dir && cur_dir[0]) {
                snprintf(resolved, sizeof(resolved), "%s/%s", cur_dir, stmt->sval);
            } else {
                snprintf(resolved, sizeof(resolved), "%s", stmt->sval);
            }
            FILE *f = fopen(resolved, "rb");
            if (!f) continue;
            fseek(f, 0, SEEK_END);
            long sz = ftell(f);
            fseek(f, 0, SEEK_SET);
            if (sz > 0 && sz <= 1048576) {
                char *buf = (char *)malloc((size_t)sz + 1);
                if (buf) {
                    size_t nr = fread(buf, 1, (size_t)sz, f);
                    buf[nr] = 0;
                    Lexer il;
                    lex_init(&il, buf, (int)nr);
                    int err0 = ys_parse_error_count();
                    Node *iprog = parse_program(&il);
                    if (iprog && ys_parse_error_count() == err0) {
                        char next_dir[512] = {0};
                        snprintf(next_dir, sizeof(next_dir), "%s", resolved);
                        int last = -1;
                        for (int c = 0; next_dir[c]; c++) {
                            if (next_dir[c] == '/' || next_dir[c] == '\\') last = c;
                        }
                        if (last >= 0) next_dir[last] = 0;
                        else next_dir[0] = 0;
                        check_prepopulate(iprog, ce, next_dir, depth + 1);
                    }
                    free(buf);
                }
            }
            fclose(f);
        }
    }
}

int ys_check(Node *prog, const char *filename) {
    (void)check_error; /* suppress unused warning */
    strncpy(g_check_file, filename, 511);
    g_check_errors = 0;
    g_check_warnings = 0;
    g_fnsig_count = 0;

    CheckEnv ce; ce.count=0; ce.parent_start=0;

    char base_dir[512] = {0};
    if (filename) {
        snprintf(base_dir, sizeof(base_dir), "%s", filename);
        int last = -1;
        for (int c = 0; base_dir[c]; c++) {
            if (base_dir[c] == '/' || base_dir[c] == '\\') last = c;
        }
        if (last >= 0) base_dir[last] = 0;
        else base_dir[0] = 0;
    }

    /* Pre-populate with all top-level and imported definitions (two-pass) */
    check_prepopulate(prog, &ce, base_dir, 0);

    /* Second pass: full check */
    for(int i=0; i<prog->stmtc; i++)
        check_stmt(prog->stmts[i], &ce);

    if(g_check_errors==0 && g_check_warnings==0){
        printf("No issues found.\n");
    } else {
        if(g_check_errors>0)   printf("%d error(s) found.\n",   g_check_errors);
        if(g_check_warnings>0) printf("%d warning(s) found.\n", g_check_warnings);
    }
    return g_check_errors+g_check_warnings;
}