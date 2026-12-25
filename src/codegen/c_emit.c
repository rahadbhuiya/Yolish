#include "yolish.h"
#include <stdio.h>
#include <string.h>

typedef struct {
    char names[256][64];
    int  count;
    int  in_fn;
} CScope;

static void cscope_reset(CScope *s, int in_fn) { s->count = 0; s->in_fn = in_fn; }

static int cscope_has(const CScope *s, const char *name) {
    for (int i = 0; i < s->count; i++) {
        if (strcmp(s->names[i], name) == 0) return 1;
    }
    return 0;
}

static void cscope_add(CScope *s, const char *name) {
    if (!cscope_has(s, name) && s->count < 256) {
        snprintf(s->names[s->count++], 64, "%s", name);
    }
}

typedef struct {
    char enum_name[64];
    char var_name[64];
    int  val;
} CEnumEntry;

typedef struct {
    char struct_name[64];
    char method_name[64];
    Node *fn;
} CImplEntry;

static CEnumEntry g_enums[256];
static int        g_enum_count = 0;
static CImplEntry g_impls[128];
static int        g_impl_count = 0;
static CScope     g_top_fns;
static Node      *g_fnlits[128];
static CScope     g_fnlit_caps[128];
static int        g_fnlit_count = 0;

static int find_enum_val(const char *ename, const char *vname, int *out_val) {
    for (int i = 0; i < g_enum_count; i++) {
        if (strcmp(g_enums[i].enum_name, ename) == 0 &&
            strcmp(g_enums[i].var_name, vname) == 0) {
            *out_val = g_enums[i].val;
            return 1;
        }
    }
    return 0;
}

static int has_impl_method(const char *mname) {
    for (int i = 0; i < g_impl_count; i++) {
        if (strcmp(g_impls[i].method_name, mname) == 0) return 1;
    }
    return 0;
}

static int find_fnlit_id(Node *n) {
    for (int i = 0; i < g_fnlit_count; i++) {
        if (g_fnlits[i] == n) return i;
    }
    return -1;
}

static void collect_fnlits_scoped(Node *n, CScope *sc, int depth) {
    if (!n || depth > 96) return;
    if (n->kind == ND_FN_LIT && find_fnlit_id(n) < 0 && g_fnlit_count < 128) {
        int id = g_fnlit_count++;
        g_fnlits[id] = n;
        cscope_reset(&g_fnlit_caps[id], 1);
        if (sc) {
            for (int i = 0; i < sc->count; i++) {
                int is_param = 0;
                for (int p = 0; p < n->argc && p < 8; p++) {
                    if (strcmp(sc->names[i], n->field_names[p]) == 0) {
                        is_param = 1;
                        break;
                    }
                }
                if (!is_param) cscope_add(&g_fnlit_caps[id], sc->names[i]);
            }
        }
        int saved = sc ? sc->count : 0;
        if (sc) {
            for (int p = 0; p < n->argc && p < 8; p++) {
                if (n->field_names[p][0]) cscope_add(sc, n->field_names[p]);
            }
        }
        collect_fnlits_scoped(n->body, sc, depth + 1);
        if (sc) sc->count = saved;
        return;
    }
    if (n->kind == ND_FN) {
        CScope fn_sc;
        cscope_reset(&fn_sc, 1);
        for (int p = 0; p < n->argc && p < 8; p++) {
            if (n->field_names[p][0]) cscope_add(&fn_sc, n->field_names[p]);
        }
        collect_fnlits_scoped(n->body, &fn_sc, depth + 1);
        return;
    }
    if (n->kind == ND_IMPL) {
        for (int i = 0; i < n->stmtc; i++) collect_fnlits_scoped(n->stmts[i], sc, depth + 1);
        return;
    }
    if (n->kind == ND_LET || n->kind == ND_VAR) {
        collect_fnlits_scoped(n->left ? n->left : n->right, sc, depth + 1);
        if (sc && n->name[0]) cscope_add(sc, n->name);
        return;
    }
    if (n->kind == ND_ASSIGN && n->left && n->left->kind == ND_IDENT) {
        collect_fnlits_scoped(n->right, sc, depth + 1);
        if (sc && n->left->name[0]) cscope_add(sc, n->left->name);
        return;
    }
    if (n->kind == ND_BLOCK) {
        int saved = sc ? sc->count : 0;
        for (int i = 0; i < n->stmtc; i++) collect_fnlits_scoped(n->stmts[i], sc, depth + 1);
        if (sc) sc->count = saved;
        return;
    }
    if (n->kind == ND_TRY) {
        int saved = sc ? sc->count : 0;
        collect_fnlits_scoped(n->then, sc, depth + 1);
        if (sc) sc->count = saved;
        if (sc && n->name[0]) cscope_add(sc, n->name);
        collect_fnlits_scoped(n->els, sc, depth + 1);
        if (sc) sc->count = saved;
        return;
    }
    if (n->kind == ND_IF) {
        collect_fnlits_scoped(n->cond, sc, depth + 1);
        int saved = sc ? sc->count : 0;
        collect_fnlits_scoped(n->then, sc, depth + 1);
        if (sc) sc->count = saved;
        collect_fnlits_scoped(n->els, sc, depth + 1);
        if (sc) sc->count = saved;
        return;
    }
    if (n->kind == ND_WHILE) {
        collect_fnlits_scoped(n->cond, sc, depth + 1);
        int saved = sc ? sc->count : 0;
        collect_fnlits_scoped(n->body, sc, depth + 1);
        if (sc) sc->count = saved;
        return;
    }
    if (n->kind == ND_FOR) {
        collect_fnlits_scoped(n->left, sc, depth + 1);
        int saved = sc ? sc->count : 0;
        if (sc && n->name[0]) cscope_add(sc, n->name);
        collect_fnlits_scoped(n->body, sc, depth + 1);
        if (sc) sc->count = saved;
        return;
    }
    collect_fnlits_scoped(n->left, sc, depth + 1);
    collect_fnlits_scoped(n->right, sc, depth + 1);
    collect_fnlits_scoped(n->cond, sc, depth + 1);
    collect_fnlits_scoped(n->then, sc, depth + 1);
    collect_fnlits_scoped(n->els, sc, depth + 1);
    collect_fnlits_scoped(n->body, sc, depth + 1);
    if (n->args) {
        for (int i = 0; i < n->argc && i < 16; i++) collect_fnlits_scoped(n->args[i], sc, depth + 1);
    }
    if (n->stmts) {
        for (int i = 0; i < n->stmtc; i++) collect_fnlits_scoped(n->stmts[i], sc, depth + 1);
    }
}

static void emit_c_str_lit(FILE *out, const char *s) {
    fputc('"', out);
    if (s) {
        for (const char *p = s; *p; p++) {
            unsigned char c = (unsigned char)*p;
            if (c == '"') fputs("\\\"", out);
            else if (c == '\\') fputs("\\\\", out);
            else if (c == '\n') fputs("\\n", out);
            else if (c == '\r') fputs("\\r", out);
            else if (c == '\t') fputs("\\t", out);
            else if (c < 0x20 || c >= 0x7f) fprintf(out, "\\x%02x", c);
            else fputc(c, out);
        }
    }
    fputc('"', out);
}

static void emit_ident(FILE *out, const char *name) {
    fputs("ys_v_", out);
    for (const char *p = name; *p; p++) {
        char c = *p;
        if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
            (c >= '0' && c <= '9') || c == '_') {
            fputc(c, out);
        } else {
            fputc('_', out);
        }
    }
}

static void emit_indent(FILE *out, int ind) {
    for (int i = 0; i < ind; i++) fputs("    ", out);
}

static void emit_expr(FILE *out, Node *n);
static void emit_stmt(FILE *out, Node *n, CScope *sc, int ind);

static const char *binop_helper(int op) {
    switch (op) {
        case TK_PLUS:    return "ys_op_add";
        case TK_MINUS:   return "ys_op_sub";
        case TK_STAR:    return "ys_op_mul";
        case TK_SLASH:   return "ys_op_div";
        case TK_PERCENT: return "ys_op_mod";
        case TK_EQEQ:    return "ys_op_eq";
        case TK_NEQ:     return "ys_op_neq";
        case TK_LT:      return "ys_op_lt";
        case TK_LTE:     return "ys_op_lte";
        case TK_GT:      return "ys_op_gt";
        case TK_GTE:     return "ys_op_gte";
        case TK_AND:     return "ys_op_and";
        case TK_OR:      return "ys_op_or";
        case TK_AMP:     return "ys_op_band";
        case TK_PIPE:    return "ys_op_bor";
        case TK_CARET:   return "ys_op_bxor";
        case TK_SHL:     return "ys_op_shl";
        case TK_SHR:     return "ys_op_shr";
        default:         return NULL;
    }
}

static void callee_name(Node *c, char *buf, size_t cap) {
    if (!c) { buf[0] = 0; return; }
    if (c->kind == ND_IDENT) {
        snprintf(buf, cap, "%s", c->name);
    } else if (c->kind == ND_DOT) {
        char left[128] = {0};
        callee_name(c->left, left, sizeof(left));
        if (left[0]) snprintf(buf, cap, "%s.%s", left, c->name);
        else snprintf(buf, cap, "%s", c->name);
    } else {
        buf[0] = 0;
    }
}

static void emit_call(FILE *out, Node *n) {
    char cname[192] = {0};
    if (n->left) {
        char recv[128] = {0};
        callee_name(n->left, recv, sizeof(recv));
        if (recv[0] && n->name[0] && strcmp(recv, n->name) != 0)
            snprintf(cname, sizeof(cname), "%s.%s", recv, n->name);
        else if (recv[0]) snprintf(cname, sizeof(cname), "%s", recv);
        else snprintf(cname, sizeof(cname), "%s", n->name);
    } else {
        snprintf(cname, sizeof(cname), "%s", n->name);
    }
    int start = (n->left != NULL && n->argc > 0 && n->args[0] == n->left) ? 1 : 0;

    if (strcmp(cname, "y.println") == 0 || strcmp(cname, "println") == 0) {
        if (n->argc <= start) {
            fputs("(putchar('\\n'), ys_nil())", out);
        } else {
            fputs("ys_println(", out);
            emit_expr(out, n->args[start]);
            fputc(')', out);
        }
        return;
    }
    if (strcmp(cname, "y.print") == 0 || strcmp(cname, "print") == 0) {
        if (n->argc <= start) {
            fputs("ys_nil()", out);
        } else {
            fputs("ys_print(", out);
            emit_expr(out, n->args[start]);
            fputc(')', out);
        }
        return;
    }
    if (strcmp(cname, "y.len") == 0 || strcmp(cname, "len") == 0) {
        fputs("ys_len(", out);
        if (n->argc > start) emit_expr(out, n->args[start]);
        else fputs("ys_nil()", out);
        fputc(')', out);
        return;
    }

    struct { const char *ys; const char *cfn; int arity; } builtins[] = {
        {"y.buf.new",           "ys_buf_new",           1},
        {"y.buf.len",           "ys_len",               1},
        {"y.buf.get",           "ys_buf_get",           2},
        {"y.buf.set",           "ys_buf_set",           3},
        {"y.buf.from_str",      "ys_buf_from_str",      1},
        {"y.buf.to_str",        "ys_buf_to_str",        1},
        {"y.map.new",           "ys_map_new",           0},
        {"y.map.set",           "ys_map_set",           3},
        {"y.map.get",           "ys_map_get",           2},
        {"y.map.has",           "ys_map_has",           2},
        {"y.map.delete",        "ys_map_delete",        2},
        {"y.map.len",           "ys_len",               1},
        {"y.tensor.new",        "ys_tensor_new",        1},
        {"y.tensor.from_array", "ys_tensor_from_array", 1},
        {"y.tensor.len",        "ys_len",               1},
        {"y.tensor.get",        "ys_tensor_get",        2},
        {"y.tensor.set",        "ys_tensor_set",        3},
        {"y.tensor.dot",        "ys_tensor_dot",        2},
        {"y.tensor.add",        "ys_tensor_add",        2},
        {"y.tensor.scale",      "ys_tensor_scale",      2},
        {"y.tensor.relu",       "ys_tensor_relu",       1},
        {"y.tensor.sum",        "ys_tensor_sum",        1},
        {"y.tensor.softmax",    "ys_tensor_softmax",    1},
        {"y.tensor.matmul",     "ys_tensor_matmul",     5},
        {"y.fs.read",           "ys_fs_read",           1},
        {"y.fs.write",          "ys_fs_write",          2},
        {"y.fs.append",         "ys_fs_append",         2},
        {"y.fs.exists",         "ys_fs_exists",         1},
        {"y.fs.delete",         "ys_fs_delete",         1},
        {"y.str",               "ys_to_str",            1},
        {"str",                 "ys_to_str",            1},
        {"y.int",               "ys_to_int",            1},
        {"int",                 "ys_to_int",            1},
        {"y.float",             "ys_to_float",          1},
        {"float",               "ys_to_float",          1},
        {"y.math.sqrt",         "ys_math_sqrt",         1},
        {"y.math.abs",          "ys_math_abs",          1},
        {"y.math.floor",        "ys_math_floor",        1},
        {"y.math.ceil",         "ys_math_ceil",         1},
        {"y.math.sin",          "ys_math_sin",          1},
        {"y.math.cos",          "ys_math_cos",          1},
        {"y.math.pow",          "ys_math_pow",          2},
        {"y.string.contains",   "ys_str_contains",      2},
        {"y.contains",          "ys_str_contains",      2},
        {"y.string.starts_with","ys_str_starts",        2},
        {"y.starts_with",       "ys_str_starts",        2},
        {"y.string.ends_with",  "ys_str_ends",          2},
        {"y.ends_with",         "ys_str_ends",          2},
        {"y.string.trim",       "ys_str_trim",          1},
        {"y.trim",              "ys_str_trim",          1},
        {"y.json.parse",        "ys_json_parse",        1},
        {"y.json.stringify",    "ys_json_stringify",    1},
        {"y.array.push",        "ys_arr_push",          2},
        {"y.push",              "ys_arr_push",          2},
        {"push",                "ys_arr_push",          2},
        {"y.array.pop",         "ys_arr_pop",           1},
        {"y.pop",               "ys_arr_pop",           1},
        {"pop",                 "ys_arr_pop",           1},
        {"y.array.slice",       "ys_arr_slice",         3},
        {"y.array.reverse",     "ys_arr_reverse",       1},
        {"y.reverse",           "ys_arr_reverse",       1},
        {"y.array.join",        "ys_arr_join",          2},
        {"y.join",              "ys_arr_join",          2},
        {"y.net.connect",       "ys_net_connect",       2},
        {"y.net.listen",        "ys_net_listen",        2},
        {"y.net.accept",        "ys_net_accept",        1},
        {"y.net.send",          "ys_net_send",          2},
        {"y.net.recv",          "ys_net_recv",          2},
        {"y.net.close",         "ys_net_close",         1},
        {"y.net.last_error",    "ys_net_last_error",    0},
        {"y.http.get",          "ys_http_get",          1},
        {"y.http.post",         "ys_http_post",         3},
    };
    for (size_t i = 0; i < sizeof(builtins) / sizeof(builtins[0]); i++) {
        if (strcmp(cname, builtins[i].ys) == 0) {
            fprintf(out, "%s(", builtins[i].cfn);
            for (int a = 0; a < builtins[i].arity; a++) {
                if (a > 0) fputs(", ", out);
                if (start + a < n->argc) emit_expr(out, n->args[start + a]);
                else fputs("ys_nil()", out);
            }
            fputc(')', out);
            return;
        }
    }

    if (n->left && n->name[0] && has_impl_method(n->name)) {
        int nargs = n->argc - start;
        if (nargs < 0) nargs = 0;
        fputs("ys_dispatch_method(", out);
        emit_expr(out, n->left);
        fputs(", ", out);
        emit_c_str_lit(out, n->name);
        fprintf(out, ", %d", nargs);
        for (int i = start; i < n->argc; i++) {
            fputs(", ", out);
            emit_expr(out, n->args[i]);
        }
        fputc(')', out);
        return;
    }

    if (!n->left && n->name[0] && !cscope_has(&g_top_fns, n->name)) {
        int nargs = n->argc - start;
        if (nargs < 0) nargs = 0;
        fputs("ys_call_val(", out);
        emit_ident(out, n->name);
        fprintf(out, ", %d", nargs);
        for (int i = start; i < n->argc; i++) {
            fputs(", ", out);
            emit_expr(out, n->args[i]);
        }
        fputc(')', out);
        return;
    }

    fputs("ys_fn_", out);
    for (const char *p = cname; *p; p++) {
        fputc((*p == '.') ? '_' : *p, out);
    }
    fputc('(', out);
    for (int i = start; i < n->argc; i++) {
        if (i > start) fputs(", ", out);
        emit_expr(out, n->args[i]);
    }
    fputc(')', out);
}

static int g_emit_depth = 0;

static void emit_expr(FILE *out, Node *n) {
    if (!n) { fputs("ys_nil()", out); return; }
    if (++g_emit_depth > 96) {
        g_emit_depth--;
        fputs("ys_nil()", out);
        return;
    }
    switch (n->kind) {
        case ND_INT:
            fprintf(out, "ys_int(%lldLL)", (long long)n->ival);
            break;
        case ND_FLOAT:
            fprintf(out, "ys_float(%.17g)", n->fval);
            break;
        case ND_BOOL:
            fprintf(out, "ys_bool(%d)", n->ival ? 1 : 0);
            break;
        case ND_STR: {
            const char *sv = n->sval ? n->sval : "";
            if ((unsigned char)sv[0] == 1) {
                fputs("ys_str(", out);
                emit_c_str_lit(out, sv + 1);
                fputc(')', out);
                break;
            }
            if (!strchr(sv, '{')) {
                fputs("ys_str(", out);
                emit_c_str_lit(out, sv);
                fputc(')', out);
                break;
            }
            /* Count segments first so we can emit ys_str_join_n(N, seg0, ...) cleanly */
            int seg_count = 0;
            const char *p = sv;
            while (*p) {
                const char *lb = strchr(p, '{');
                if (!lb) { seg_count++; break; }
                if (lb > p) seg_count++;
                const char *rb = strchr(lb + 1, '}');
                if (!rb) { seg_count++; break; }
                seg_count++;
                p = rb + 1;
            }
            if (seg_count == 0) { fputs("ys_str(\"\")", out); break; }
            fprintf(out, "ys_str_join_n(%d", seg_count);
            p = sv;
            while (*p) {
                const char *lb = strchr(p, '{');
                if (!lb) {
                    fputs(", ys_str(", out);
                    emit_c_str_lit(out, p);
                    fputc(')', out);
                    break;
                }
                if (lb > p) {
                    size_t lit_len = (size_t)(lb - p);
                    char *lit = (char *)malloc(lit_len + 1);
                    if (lit) { memcpy(lit, p, lit_len); lit[lit_len] = 0; }
                    fputs(", ys_str(", out);
                    emit_c_str_lit(out, lit ? lit : "");
                    fputc(')', out);
                    free(lit);
                }
                const char *rb = strchr(lb + 1, '}');
                if (!rb) {
                    fputs(", ys_str(", out);
                    emit_c_str_lit(out, lb);
                    fputc(')', out);
                    break;
                }
                size_t elen = (size_t)(rb - (lb + 1));
                int all_digits = (elen > 0);
                for (size_t di = 0; di < elen; di++) {
                    if (lb[1 + di] < '0' || lb[1 + di] > '9') { all_digits = 0; break; }
                }
                if (all_digits) {
                    fputs(", ys_str(\"{", out);
                    for (size_t di = 0; di < elen; di++) fputc(lb[1 + di], out);
                    fputs("}\")", out);
                    p = rb + 1;
                    continue;
                }
                char *expr_src = (char *)malloc(elen + 1);
                if (expr_src) { memcpy(expr_src, lb + 1, elen); expr_src[elen] = 0; }
                Lexer sub_lex;
                lex_init(&sub_lex, expr_src ? expr_src : "", (int)elen);
                parser_pool_save();
                Node *sub = parse_program(&sub_lex);
                Node *expr_node = (sub && sub->stmtc > 0) ? sub->stmts[0] : NULL;
                fputs(", ", out);
                if (expr_node) emit_expr(out, expr_node);
                else fputs("ys_str(\"\")", out);
                parser_pool_restore();
                free(expr_src);
                p = rb + 1;
            }
            fputc(')', out);
            break;
        }
        case ND_IDENT:
            if (strcmp(n->name, "nil") == 0) fputs("ys_nil()", out);
            else emit_ident(out, n->name);
            break;
        case ND_BINOP: {
            const char *h = binop_helper(n->op);
            if (h) {
                fprintf(out, "%s(", h);
                emit_expr(out, n->left);
                fputs(", ", out);
                emit_expr(out, n->right);
                fputc(')', out);
            } else {
                fputs("ys_nil()", out);
            }
            break;
        }
        case ND_UNOP:
            if (n->op == TK_MINUS) {
                fputs("ys_op_neg(", out); emit_expr(out, n->left); fputc(')', out);
            } else if (n->op == TK_BANG || n->op == TK_NOT) {
                fputs("ys_op_not(", out); emit_expr(out, n->left); fputc(')', out);
            } else if (n->op == TK_TILDE) {
                fputs("ys_op_bnot(", out); emit_expr(out, n->left); fputc(')', out);
            } else {
                emit_expr(out, n->left);
            }
            break;
        case ND_CALL:
            emit_call(out, n);
            break;
        case ND_ARRAY: {
            int nc = (n->stmtc > 0) ? n->stmtc : n->argc;
            if (nc == 0) {
                fputs("ys_arr_new(0)", out);
            } else {
                fprintf(out, "ys_arr_of(%d", nc);
                for (int i = 0; i < nc; i++) {
                    Node *el = (n->stmtc > 0) ? n->stmts[i] : n->args[i];
                    fputs(", ", out);
                    emit_expr(out, el);
                }
                fputc(')', out);
            }
            break;
        }
        case ND_INDEX:
            fputs("ys_arr_get(", out);
            emit_expr(out, n->left);
            fputs(", ", out);
            emit_expr(out, n->right);
            fputc(')', out);
            break;
        case ND_STRUCT_LIT:
            fputs("ys_struct_of(", out);
            emit_c_str_lit(out, n->name);
            fprintf(out, ", %d", n->argc);
            for (int i = 0; i < n->argc; i++) {
                fputs(", ", out);
                emit_c_str_lit(out, n->field_names[i]);
                fputs(", ", out);
                emit_expr(out, n->args[i]);
            }
            fputc(')', out);
            break;
        case ND_DOT:
            if (n->left && n->left->kind == ND_IDENT) {
                int ev = 0;
                if (find_enum_val(n->left->name, n->name, &ev)) {
                    fprintf(out, "ys_int(%dLL)", ev);
                    break;
                }
            }
            fputs("ys_struct_get(", out);
            emit_expr(out, n->left);
            fputs(", ", out);
            emit_c_str_lit(out, n->name);
            fputc(')', out);
            break;
        case ND_FN_LIT: {
            int fid = find_fnlit_id(n);
            if (fid >= 0) {
                if (g_fnlit_caps[fid].count == 0) {
                    fprintf(out, "ys_fn_val(ys_fnlit_%d, NULL)", fid);
                } else {
                    fprintf(out, "ys_mk_fnlit_%d(", fid);
                    for (int c = 0; c < g_fnlit_caps[fid].count; c++) {
                        if (c > 0) fputs(", ", out);
                        emit_ident(out, g_fnlit_caps[fid].names[c]);
                    }
                    fputc(')', out);
                }
            } else {
                fputs("ys_nil()", out);
            }
            break;
        }
        default:
            fputs("ys_nil()", out);
            break;
    }
    g_emit_depth--;
}

static void emit_block(FILE *out, Node *blk, CScope *sc, int ind) {
    if (!blk) return;
    if (blk->kind != ND_BLOCK) {
        emit_stmt(out, blk, sc, ind);
        return;
    }
    for (int i = 0; i < blk->stmtc; i++) {
        emit_stmt(out, blk->stmts[i], sc, ind);
    }
}

static void emit_match_stmt(FILE *out, Node *n, const char *assign_var, int is_ret, CScope *sc, int ind) {
    if (!n || n->kind != ND_MATCH) return;
    emit_indent(out, ind);
    fputs("{\n", out);
    emit_indent(out, ind + 1);
    fputs("YsVal _ys_subj = ", out);
    emit_expr(out, n->cond);
    fputs("; int _ys_matched = 0;\n", out);
    for (int i = 0; i < n->argc; i++) {
        Node *arm = n->arg_data[i];
        if (!arm || arm->kind != ND_MATCH_ARM || !arm->left || !arm->right) continue;
        Node *pat = arm->left;
        Node *guard = arm->cond;
        Node *body = arm->right;
        int is_wild = (pat->kind == ND_IDENT && pat->name[0] == '_' && pat->name[1] == 0);
        int is_bind = (pat->kind == ND_IDENT && !is_wild);
        emit_indent(out, ind + 1);
        fputs("if (!_ys_matched) {\n", out);
        CScope arm_sc = *sc;
        if (is_bind) {
            emit_indent(out, ind + 2);
            if (!cscope_has(&arm_sc, pat->name)) {
                cscope_add(&arm_sc, pat->name);
                fputs("YsVal ", out);
            }
            emit_ident(out, pat->name);
            fputs(" = _ys_subj;\n", out);
        }
        emit_indent(out, ind + 2);
        fputs("if (", out);
        if (is_wild || is_bind) {
            fputs("1", out);
        } else if (pat->kind == ND_BINOP && pat->op == TK_DOTDOT) {
            fputs("(ys_as_int(_ys_subj) >= ys_as_int(", out);
            emit_expr(out, pat->left);
            fputs(") && ys_as_int(_ys_subj) < ys_as_int(", out);
            emit_expr(out, pat->right);
            fputs("))", out);
        } else {
            fputs("ys_eq_raw(_ys_subj, ", out);
            emit_expr(out, pat);
            fputs(")", out);
        }
        if (guard) {
            fputs(" && ys_truthy(", out);
            emit_expr(out, guard);
            fputc(')', out);
        }
        fputs(") {\n", out);
        emit_indent(out, ind + 3);
        fputs("_ys_matched = 1;\n", out);
        if (body->kind == ND_BLOCK) {
            emit_block(out, body, &arm_sc, ind + 3);
        } else if (assign_var) {
            emit_indent(out, ind + 3);
            emit_ident(out, assign_var);
            fputs(" = ", out);
            emit_expr(out, body);
            fputs(";\n", out);
        } else if (is_ret) {
            emit_indent(out, ind + 3);
            if (sc->in_fn) {
                fputs("{ YsVal _rv = ", out);
                emit_expr(out, body);
                fputs("; g_try_top = _saved_try; return _rv; }\n", out);
            } else {
                fputs("return ", out);
                emit_expr(out, body);
                fputs(";\n", out);
            }
        } else {
            emit_stmt(out, body, &arm_sc, ind + 3);
        }
        emit_indent(out, ind + 2);
        fputs("}\n", out);
        emit_indent(out, ind + 1);
        fputs("}\n", out);
    }
    emit_indent(out, ind);
    fputs("}\n", out);
}

static void emit_stmt(FILE *out, Node *n, CScope *sc, int ind) {
    if (!n) return;
    if (++g_emit_depth > 96) {
        g_emit_depth--;
        return;
    }
    if (n->line > 0 && n->kind != ND_FN && n->kind != ND_STRUCT &&
        n->kind != ND_ENUM && n->kind != ND_IMPL && n->kind != ND_EXTERN &&
        n->kind != ND_IMPORT && n->kind != ND_MODULE) {
        fprintf(out, "#line %d\n", n->line);
    }
    switch (n->kind) {
        case ND_FN:
        case ND_STRUCT:
        case ND_ENUM:
        case ND_IMPL:
        case ND_EXTERN:
        case ND_IMPORT:
        case ND_MODULE:
            break;
        case ND_MATCH:
            emit_match_stmt(out, n, NULL, 0, sc, ind);
            break;
        case ND_CALL:
            if (n->name[0] == '@' &&
                (strcmp(n->name, "@link") == 0 || strcmp(n->name, "@include") == 0)) {
                break;
            }
            emit_indent(out, ind);
            fputs("(void)", out);
            emit_expr(out, n);
            fputs(";\n", out);
            break;
        case ND_LET:
        case ND_VAR: {
            Node *rhs = n->left ? n->left : n->right;
            emit_indent(out, ind);
            if (!cscope_has(sc, n->name)) {
                cscope_add(sc, n->name);
                fputs("YsVal ", out);
            }
            emit_ident(out, n->name);
            if (rhs && rhs->kind == ND_MATCH) {
                fputs(" = ys_nil();\n", out);
                emit_match_stmt(out, rhs, n->name, 0, sc, ind);
            } else {
                fputs(" = ", out);
                emit_expr(out, rhs);
                fputs(";\n", out);
            }
            break;
        }
        case ND_ASSIGN:
            emit_indent(out, ind);
            if (n->left && n->left->kind == ND_IDENT) {
                if (!cscope_has(sc, n->left->name)) {
                    cscope_add(sc, n->left->name);
                    fputs("YsVal ", out);
                }
                if (n->right && n->right->kind == ND_MATCH) {
                    emit_ident(out, n->left->name);
                    fputs(" = ys_nil();\n", out);
                    emit_match_stmt(out, n->right, n->left->name, 0, sc, ind);
                } else {
                    emit_ident(out, n->left->name);
                    fputs(" = ", out);
                    emit_expr(out, n->right);
                    fputs(";\n", out);
                }
            } else if (n->left && n->left->kind == ND_DOT) {
                fputs("ys_struct_set(", out);
                emit_expr(out, n->left->left);
                fputs(", ", out);
                emit_c_str_lit(out, n->left->name);
                fputs(", ", out);
                emit_expr(out, n->right);
                fputs(");\n", out);
            } else {
                fputs("(void)", out);
                emit_expr(out, n->right);
                fputs(";\n", out);
            }
            break;
        case ND_INDEX_SET:
            emit_indent(out, ind);
            fputs("ys_arr_set(", out);
            if (n->left && n->left->left) emit_expr(out, n->left->left);
            else fputs("ys_nil()", out);
            fputs(", ", out);
            if (n->left && n->left->right) emit_expr(out, n->left->right);
            else fputs("ys_nil()", out);
            fputs(", ", out);
            emit_expr(out, n->right);
            fputs(");\n", out);
            break;
        case ND_IF:
            emit_indent(out, ind);
            fputs("if (ys_truthy(", out);
            emit_expr(out, n->cond);
            fputs(")) {\n", out);
            emit_block(out, n->then, sc, ind + 1);
            emit_indent(out, ind);
            if (n->els) {
                fputs("} else {\n", out);
                emit_block(out, n->els, sc, ind + 1);
                emit_indent(out, ind);
            }
            fputs("}\n", out);
            break;
        case ND_WHILE:
            emit_indent(out, ind);
            fputs("while (ys_truthy(", out);
            emit_expr(out, n->cond);
            fputs(")) {\n", out);
            emit_block(out, n->body, sc, ind + 1);
            emit_indent(out, ind);
            fputs("}\n", out);
            break;
        case ND_FOR:
            emit_indent(out, ind);
            if (n->left && n->left->kind == ND_BINOP && n->left->op == TK_DOTDOT) {
                fputs("for (int64_t _i = ys_as_int(", out);
                emit_expr(out, n->left->left);
                fputs("), _end = ys_as_int(", out);
                emit_expr(out, n->left->right);
                fputs("); _i < _end; _i++) {\n", out);
                emit_indent(out, ind + 1);
                fputs("YsVal ", out);
                emit_ident(out, n->name);
                fputs(" = ys_int(_i);\n", out);
                CScope inner = *sc;
                cscope_add(&inner, n->name);
                emit_block(out, n->body, &inner, ind + 1);
                emit_indent(out, ind);
                fputs("}\n", out);
            } else {
                fputs("{\n", out);
                emit_indent(out, ind + 1);
                fputs("YsVal _it = ", out);
                emit_expr(out, n->left);
                fputs(";\n", out);
                emit_indent(out, ind + 1);
                fputs("if (_it.kind == YK_ARR) for (int _idx = 0; _idx < _it.arr.len; _idx++) {\n", out);
                emit_indent(out, ind + 2);
                fputs("YsVal ", out);
                emit_ident(out, n->name);
                fputs(" = _it.arr.data[_idx];\n", out);
                CScope inner = *sc;
                cscope_add(&inner, n->name);
                emit_block(out, n->body, &inner, ind + 2);
                emit_indent(out, ind + 1);
                fputs("}\n", out);
                emit_indent(out, ind);
                fputs("}\n", out);
            }
            break;
        case ND_RETURN: {
            Node *rv = n->right ? n->right : n->left;
            if (rv && rv->kind == ND_MATCH) {
                emit_match_stmt(out, rv, NULL, 1, sc, ind);
                break;
            }
            emit_indent(out, ind);
            if (sc->in_fn) {
                fputs("{ YsVal _rv = ", out);
                if (rv) emit_expr(out, rv);
                else fputs("ys_nil()", out);
                fputs("; g_try_top = _saved_try; return _rv; }\n", out);
            } else {
                fputs("return ", out);
                if (rv) emit_expr(out, rv);
                else fputs("ys_nil()", out);
                fputs(";\n", out);
            }
            break;
        }
        case ND_THROW:
            emit_indent(out, ind);
            fputs("ys_throw(", out);
            if (n->right || n->left) emit_expr(out, n->right ? n->right : n->left);
            else fputs("ys_str(\"error\")", out);
            fputs(");\n", out);
            break;
        case ND_TRY: {
            emit_indent(out, ind);
            fputs("if (g_try_top < 64) {\n", out);
            emit_indent(out, ind + 1);
            fputs("jmp_buf _jb; int _st = g_try_top; g_try_stack[g_try_top++] = &_jb;\n", out);
            emit_indent(out, ind + 1);
            fputs("if (setjmp(_jb) == 0) {\n", out);
            emit_block(out, n->then, sc, ind + 2);
            emit_indent(out, ind + 2);
            fputs("g_try_top = _st;\n", out);
            emit_indent(out, ind + 1);
            fputs("} else {\n", out);
            emit_indent(out, ind + 2);
            fputs("g_try_top = _st;\n", out);
            if (n->els) {
                CScope csc = *sc;
                if (n->name[0]) {
                    emit_indent(out, ind + 2);
                    if (!cscope_has(&csc, n->name)) {
                        cscope_add(&csc, n->name);
                        fputs("YsVal ", out);
                    }
                    emit_ident(out, n->name);
                    fputs(" = g_throw_val;\n", out);
                }
                emit_block(out, n->els, &csc, ind + 2);
            }
            emit_indent(out, ind + 1);
            fputs("}\n", out);
            emit_indent(out, ind);
            fputs("}\n", out);
            break;
        }
        case ND_BREAK:
            emit_indent(out, ind);
            fputs("break;\n", out);
            break;
        case ND_CONTINUE:
            emit_indent(out, ind);
            fputs("continue;\n", out);
            break;
        case ND_BLOCK:
            emit_block(out, n, sc, ind);
            break;
        default:
            emit_indent(out, ind);
            fputs("(void)", out);
            emit_expr(out, n);
            fputs(";\n", out);
            break;
    }
    g_emit_depth--;
}

#include "c_runtime_src.h"

static const char *ffi_c_type(const char *t) {
    if (!t || strcmp(t, "int") == 0 || strcmp(t, "i64") == 0) return "int64_t";
    if (strcmp(t, "i32") == 0 || strcmp(t, "c_int") == 0) return "int";
    if (strcmp(t, "usize") == 0 || strcmp(t, "size_t") == 0) return "size_t";
    if (strcmp(t, "float") == 0 || strcmp(t, "f64") == 0) return "double";
    if (strcmp(t, "f32") == 0) return "float";
    if (strcmp(t, "str") == 0) return "const char *";
    if (strcmp(t, "ptr") == 0) return "void *";
    if (strcmp(t, "bool") == 0) return "int";
    if (strcmp(t, "void") == 0) return "void";
    return "int64_t";
}

static void emit_ffi_arg(FILE *out, const char *t, int idx) {
    if (t && (strcmp(t, "float") == 0 || strcmp(t, "f64") == 0))
        fprintf(out, "ys_as_float(a%d)", idx);
    else if (t && strcmp(t, "f32") == 0)
        fprintf(out, "(float)ys_as_float(a%d)", idx);
    else if (t && strcmp(t, "str") == 0)
        fprintf(out, "(a%d.kind == YK_STR ? a%d.s : \"\")", idx, idx);
    else if (t && strcmp(t, "ptr") == 0)
        fprintf(out, "ys_as_ptr(a%d)", idx);
    else if (t && strcmp(t, "bool") == 0)
        fprintf(out, "ys_truthy(a%d)", idx);
    else if (t && (strcmp(t, "i32") == 0 || strcmp(t, "c_int") == 0))
        fprintf(out, "(int)ys_as_int(a%d)", idx);
    else if (t && (strcmp(t, "usize") == 0 || strcmp(t, "size_t") == 0))
        fprintf(out, "(size_t)ys_as_int(a%d)", idx);
    else
        fprintf(out, "ys_as_int(a%d)", idx);
}

static int is_std_c_symbol(const char *name) {
    static const char *std_syms[] = {
        "cos", "sin", "tan", "sqrt", "pow", "exp", "log", "fabs", "floor", "ceil",
        "strlen", "strcmp", "puts", "printf", "malloc", "free", "atoi", "atof", "exit"
    };
    for (size_t i = 0; i < sizeof(std_syms) / sizeof(std_syms[0]); i++) {
        if (strcmp(name, std_syms[i]) == 0) return 1;
    }
    return 0;
}

void ys_collect_link_flags(Node *prog, char *buf, size_t cap) {
    if (!buf || cap == 0) return;
    buf[0] = 0;
    if (!prog) return;
    size_t used = 0;
    for (int i = 0; i < prog->stmtc; i++) {
        Node *st = prog->stmts[i];
        if (!st || st->kind != ND_CALL || strcmp(st->name, "@link") != 0 || st->argc < 1) continue;
        Node *arg = st->args[0];
        if (!arg || arg->kind != ND_STR || !arg->sval || !arg->sval[0]) continue;
        int safe = 1;
        for (const char *p = arg->sval; *p; p++) {
            char c = *p;
            if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
                  (c >= '0' && c <= '9') || c == '_' || c == '-' || c == '+')) {
                safe = 0;
                break;
            }
        }
        if (!safe) continue;
        int n = snprintf(buf + used, cap - used, " -l%s", arg->sval);
        if (n > 0 && used + (size_t)n < cap) used += (size_t)n;
    }
}

static void resolve_import_path(const char *rel, const char *cur_dir, char *out, size_t cap) {
    if (!rel || !rel[0]) { out[0] = 0; return; }
    if (rel[0] == '/' || rel[0] == '\\' || (rel[0] && rel[1] == ':')) {
        snprintf(out, cap, "%s", rel);
    } else if (cur_dir && cur_dir[0]) {
        snprintf(out, cap, "%s/%s", cur_dir, rel);
    } else {
        snprintf(out, cap, "%s", rel);
    }
}

typedef struct {
    Node *stmts[2048];
    int   count;
    char  imported[64][512];
    int   imp_count;
    char *srcs[64];
    int   src_count;
} CFlatProg;

static void flatten_imports(Node *prog, const char *cur_dir, CFlatProg *fp, int depth) {
    if (!prog || depth > 16) return;
    for (int i = 0; i < prog->stmtc && fp->count < 2048; i++) {
        Node *st = prog->stmts[i];
        if (!st) continue;
        if (st->kind == ND_IMPORT && st->sval && st->sval[0]) {
            char resolved[512];
            resolve_import_path(st->sval, cur_dir, resolved, sizeof(resolved));
            int seen = 0;
            for (int k = 0; k < fp->imp_count; k++) {
                if (strcmp(fp->imported[k], resolved) == 0) { seen = 1; break; }
            }
            if (seen || fp->imp_count >= 64 || fp->src_count >= 64) continue;
            FILE *f = fopen(resolved, "rb");
            if (!f) continue;
            fseek(f, 0, SEEK_END);
            long sz = ftell(f);
            fseek(f, 0, SEEK_SET);
            if (sz <= 0 || sz > 1048576) { fclose(f); continue; }
            char *buf = (char *)malloc((size_t)sz + 1);
            if (!buf) { fclose(f); continue; }
            size_t nr = fread(buf, 1, (size_t)sz, f);
            fclose(f);
            buf[nr] = 0;
            snprintf(fp->imported[fp->imp_count++], 512, "%s", resolved);
            fp->srcs[fp->src_count++] = buf;

            char next_dir[512] = {0};
            snprintf(next_dir, sizeof(next_dir), "%s", resolved);
            int last = -1;
            for (int c = 0; next_dir[c]; c++) {
                if (next_dir[c] == '/' || next_dir[c] == '\\') last = c;
            }
            if (last >= 0) next_dir[last] = 0;
            else next_dir[0] = 0;

            Lexer il;
            lex_init(&il, buf, (int)nr);
            int err0 = ys_parse_error_count();
            Node *iprog = parse_program(&il);
            if (iprog && ys_parse_error_count() == err0) {
                flatten_imports(iprog, next_dir, fp, depth + 1);
            }
        } else {
            fp->stmts[fp->count++] = st;
        }
    }
}

int ys_emit_c(Node *prog, const char *outfile) {
    FILE *out = (outfile && strcmp(outfile, "-") == 0) ? stdout : fopen(outfile, "w");
    if (!out) {
        fprintf(stderr, "ys: cannot open '%s' for C emission\n", outfile ? outfile : "");
        return 1;
    }

    extern char g_src_dir[512];
    CFlatProg *fp = (CFlatProg *)calloc(1, sizeof(CFlatProg));
    if (!fp) {
        if (out != stdout) fclose(out);
        return 1;
    }
    flatten_imports(prog, g_src_dir, fp, 0);

    Node flat_node = *prog;
    flat_node.stmts = fp->stmts;
    flat_node.stmtc = fp->count;
    prog = &flat_node;

    g_enum_count = 0;
    g_impl_count = 0;
    g_fnlit_count = 0;
    g_emit_depth = 0;
    cscope_reset(&g_top_fns, 0);
    for (int i = 0; i < prog->stmtc; i++) {
        Node *st = prog->stmts[i];
        if (!st) continue;
        if (st->kind == ND_FN || st->kind == ND_EXTERN) {
            cscope_add(&g_top_fns, st->name);
        } else if (st->kind == ND_ENUM) {
            for (int v = 0; v < st->stmtc && g_enum_count < 256; v++) {
                snprintf(g_enums[g_enum_count].enum_name, 64, "%s", st->name);
                snprintf(g_enums[g_enum_count].var_name, 64, "%s", st->stmts[v]->name);
                g_enums[g_enum_count].val = v;
                g_enum_count++;
            }
        } else if (st->kind == ND_IMPL) {
            for (int m = 0; m < st->stmtc && g_impl_count < 128; m++) {
                Node *mfn = st->stmts[m];
                if (mfn && mfn->kind == ND_FN) {
                    snprintf(g_impls[g_impl_count].struct_name, 64, "%s", st->name);
                    snprintf(g_impls[g_impl_count].method_name, 64, "%s", mfn->name);
                    g_impls[g_impl_count].fn = mfn;
                    g_impl_count++;
                }
            }
        }
    }
    CScope root_sc;
    cscope_reset(&root_sc, 0);
    for (int i = 0; i < prog->stmtc; i++) {
        collect_fnlits_scoped(prog->stmts[i], &root_sc, 0);
    }

    fputs(C_PREAMBLE, out);

    /* Optional @include directives */
    for (int i = 0; i < prog->stmtc; i++) {
        Node *st = prog->stmts[i];
        if (st && st->kind == ND_CALL && strcmp(st->name, "@include") == 0 && st->argc >= 1) {
            Node *arg = st->args[0];
            if (arg && arg->kind == ND_STR && arg->sval && arg->sval[0]) {
                if (arg->sval[0] == '<') fprintf(out, "#include %s\n", arg->sval);
                else fprintf(out, "#include \"%s\"\n", arg->sval);
            }
        }
    }

    /* Native C FFI declarations and wrappers */
    for (int i = 0; i < prog->stmtc; i++) {
        Node *st = prog->stmts[i];
        if (!st || st->kind != ND_EXTERN) continue;
        const char *rt = ffi_c_type(st->type);
        if (!is_std_c_symbol(st->name)) {
            fprintf(out, "extern %s %s(", rt, st->name);
            if (st->argc == 0) fputs("void", out);
            for (int a = 0; a < st->argc; a++) {
                if (a > 0) fputs(", ", out);
                fputs(ffi_c_type(st->field_names[a]), out);
            }
            fputs(");\n", out);
        }
        fprintf(out, "static YsVal ys_fn_%s(", st->name);
        if (st->argc == 0) fputs("void", out);
        for (int a = 0; a < st->argc; a++) {
            if (a > 0) fputs(", ", out);
            fprintf(out, "YsVal a%d", a);
        }
        fputs(") {\n    ", out);
        if (strcmp(st->type, "void") == 0) {
            fprintf(out, "%s(", st->name);
            for (int a = 0; a < st->argc; a++) {
                if (a > 0) fputs(", ", out);
                emit_ffi_arg(out, st->field_names[a], a);
            }
            fputs(");\n    return ys_nil();\n}\n\n", out);
        } else {
            if (strcmp(st->type, "float") == 0 || strcmp(st->type, "f64") == 0 || strcmp(st->type, "f32") == 0)
                fprintf(out, "return ys_float((double)%s(", st->name);
            else if (strcmp(st->type, "str") == 0)
                fprintf(out, "return ys_str(%s(", st->name);
            else if (strcmp(st->type, "ptr") == 0)
                fprintf(out, "return ys_ptr(%s(", st->name);
            else if (strcmp(st->type, "bool") == 0)
                fprintf(out, "return ys_bool(%s(", st->name);
            else
                fprintf(out, "return ys_int((int64_t)%s(", st->name);
            for (int a = 0; a < st->argc; a++) {
                if (a > 0) fputs(", ", out);
                emit_ffi_arg(out, st->field_names[a], a);
            }
            fputs("));\n}\n\n", out);
        }
    }

    int has_main_fn = 0;
    /* Forward declarations for user functions, impl methods, and fn literals */
    for (int i = 0; i < prog->stmtc; i++) {
        Node *st = prog->stmts[i];
        if (st && st->kind == ND_FN) {
            if (strcmp(st->name, "main") == 0) has_main_fn = 1;
            fprintf(out, "static YsVal ys_fn_%s(", st->name);
            if (st->argc == 0) fputs("void", out);
            for (int a = 0; a < st->argc; a++) {
                if (a > 0) fputs(", ", out);
                fputs("YsVal ", out);
                emit_ident(out, st->field_names[a]);
            }
            fputs(");\n", out);
        }
    }
    for (int i = 0; i < g_impl_count; i++) {
        Node *mfn = g_impls[i].fn;
        fprintf(out, "static YsVal ys_impl_%s_%s(", g_impls[i].struct_name, g_impls[i].method_name);
        if (mfn->argc == 0) fputs("void", out);
        for (int a = 0; a < mfn->argc; a++) {
            if (a > 0) fputs(", ", out);
            fputs("YsVal ", out);
            emit_ident(out, mfn->field_names[a]);
        }
        fputs(");\n", out);
    }
    for (int i = 0; i < g_fnlit_count; i++) {
        if (g_fnlit_caps[i].count > 0) {
            fprintf(out, "typedef struct {\n");
            for (int c = 0; c < g_fnlit_caps[i].count; c++) {
                fputs("    YsVal ", out);
                emit_ident(out, g_fnlit_caps[i].names[c]);
                fputs(";\n", out);
            }
            fprintf(out, "} YsEnv_%d;\n", i);
        }
        fprintf(out, "static YsVal ys_fnlit_%d(void *_env, int _argc, YsVal *_argv);\n", i);
        if (g_fnlit_caps[i].count > 0) {
            fprintf(out, "static YsVal ys_mk_fnlit_%d(", i);
            for (int c = 0; c < g_fnlit_caps[i].count; c++) {
                if (c > 0) fputs(", ", out);
                fputs("YsVal ", out);
                emit_ident(out, g_fnlit_caps[i].names[c]);
            }
            fputs(") {\n", out);
            fprintf(out, "    YsEnv_%d *_e = (YsEnv_%d *)ys_xalloc(sizeof(YsEnv_%d));\n", i, i, i);
            for (int c = 0; c < g_fnlit_caps[i].count; c++) {
                fputs("    _e->", out);
                emit_ident(out, g_fnlit_caps[i].names[c]);
                fputs(" = ", out);
                emit_ident(out, g_fnlit_caps[i].names[c]);
                fputs(";\n", out);
            }
            fprintf(out, "    return ys_fn_val(ys_fnlit_%d, _e);\n}\n", i);
        }
    }
    fputc('\n', out);

    /* User function bodies */
    for (int i = 0; i < prog->stmtc; i++) {
        Node *st = prog->stmts[i];
        if (st && st->kind == ND_FN) {
            CScope sc;
            cscope_reset(&sc, 1);
            fprintf(out, "static YsVal ys_fn_%s(", st->name);
            if (st->argc == 0) fputs("void", out);
            for (int a = 0; a < st->argc; a++) {
                if (a > 0) fputs(", ", out);
                fputs("YsVal ", out);
                emit_ident(out, st->field_names[a]);
                cscope_add(&sc, st->field_names[a]);
            }
            fputs(") {\n    int _saved_try = g_try_top;\n", out);
            emit_block(out, st->body, &sc, 1);
            fputs("    g_try_top = _saved_try;\n    return ys_nil();\n}\n\n", out);
        }
    }

    /* Impl method bodies */
    for (int i = 0; i < g_impl_count; i++) {
        Node *mfn = g_impls[i].fn;
        CScope sc;
        cscope_reset(&sc, 1);
        fprintf(out, "static YsVal ys_impl_%s_%s(", g_impls[i].struct_name, g_impls[i].method_name);
        if (mfn->argc == 0) fputs("void", out);
        for (int a = 0; a < mfn->argc; a++) {
            if (a > 0) fputs(", ", out);
            fputs("YsVal ", out);
            emit_ident(out, mfn->field_names[a]);
            cscope_add(&sc, mfn->field_names[a]);
        }
        fputs(") {\n    int _saved_try = g_try_top;\n", out);
        emit_block(out, mfn->body, &sc, 1);
        fputs("    g_try_top = _saved_try;\n    return ys_nil();\n}\n\n", out);
    }

    /* Function literal bodies */
    for (int i = 0; i < g_fnlit_count; i++) {
        Node *fn = g_fnlits[i];
        CScope sc;
        cscope_reset(&sc, 1);
        fprintf(out, "static YsVal ys_fnlit_%d(void *_env, int _argc, YsVal *_argv) {\n", i);
        fputs("    int _saved_try = g_try_top;\n", out);
        if (g_fnlit_caps[i].count > 0) {
            fprintf(out, "    YsEnv_%d *_e = (YsEnv_%d *)_env;\n", i, i);
            for (int c = 0; c < g_fnlit_caps[i].count; c++) {
                fputs("    YsVal ", out);
                emit_ident(out, g_fnlit_caps[i].names[c]);
                fputs(" = _e ? _e->", out);
                emit_ident(out, g_fnlit_caps[i].names[c]);
                fputs(" : ys_nil();\n", out);
                cscope_add(&sc, g_fnlit_caps[i].names[c]);
            }
        } else {
            fputs("    (void)_env;\n", out);
        }
        for (int a = 0; a < fn->argc; a++) {
            fputs("    YsVal ", out);
            emit_ident(out, fn->field_names[a]);
            fprintf(out, " = (%d < _argc) ? _argv[%d] : ys_nil();\n", a, a);
            cscope_add(&sc, fn->field_names[a]);
        }
        emit_block(out, fn->body, &sc, 1);
        fputs("    g_try_top = _saved_try;\n    return ys_nil();\n}\n\n", out);
    }

    /* Runtime method dispatcher for impl blocks */
    fputs("static YsVal ys_dispatch_method(YsVal recv, const char *method, int argc, ...) {\n", out);
    fputs("    YsVal args[16]; int n = argc < 16 ? argc : 16;\n", out);
    fputs("    va_list ap; va_start(ap, argc);\n", out);
    fputs("    for (int i = 0; i < n; i++) args[i] = va_arg(ap, YsVal);\n", out);
    fputs("    va_end(ap);\n", out);
    fputs("    if (recv.kind != YK_STRUCT || !recv.st || !recv.st->name) return ys_nil();\n", out);
    for (int i = 0; i < g_impl_count; i++) {
        Node *mfn = g_impls[i].fn;
        fprintf(out, "    if (strcmp(recv.st->name, \"%s\") == 0 && strcmp(method, \"%s\") == 0) {\n",
                g_impls[i].struct_name, g_impls[i].method_name);
        fprintf(out, "        return ys_impl_%s_%s(", g_impls[i].struct_name, g_impls[i].method_name);
        if (mfn->argc > 0) {
            fputs("recv", out);
            for (int a = 1; a < mfn->argc; a++) {
                fprintf(out, ", (%d < n) ? args[%d] : ys_nil()", a - 1, a - 1);
            }
        }
        fputs(");\n    }\n", out);
    }
    fputs("    return ys_nil();\n}\n\n", out);

    /* C entry point */
    fputs("int main(void) {\n", out);
    fputs("    g_arena = megh_arena_create(1024 * 1024);\n", out);
    fputs("    if (!g_arena) { fprintf(stderr, \"ys: out of memory\\n\"); return 1; }\n", out);
    CScope top;
    cscope_reset(&top, 0);
    for (int i = 0; i < prog->stmtc; i++) {
        emit_stmt(out, prog->stmts[i], &top, 1);
    }
    if (has_main_fn) {
        fputs("    (void)ys_fn_main();\n", out);
    }
    fputs("    megh_arena_destroy(g_arena);\n", out);
    fputs("    return 0;\n}\n", out);

    for (int s = 0; s < fp->src_count; s++) free(fp->srcs[s]);
    free(fp);

    if (out != stdout) fclose(out);
    return 0;
}
