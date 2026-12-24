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
        case ND_STR:
            fputs("ys_str(", out);
            emit_c_str_lit(out, n->sval);
            fputc(')', out);
            break;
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

static const char *C_PREAMBLE =
    "#define MEGH_IMPLEMENTATION\n"
    "#include \"megh.h\"\n"
    "#include <math.h>\n"
    "#include <setjmp.h>\n"
    "#include <stdarg.h>\n"
    "#include <stdint.h>\n"
    "#include <stdio.h>\n"
    "#include <stdlib.h>\n"
    "#include <string.h>\n\n"
    "static MeghArena *g_arena = NULL;\n\n"
    "typedef enum {\n"
    "    YK_NIL = 0, YK_INT, YK_FLOAT, YK_BOOL, YK_STR, YK_ARR, YK_TENSOR, YK_BUF, YK_MAP, YK_STRUCT, YK_FN\n"
    "} YsKind;\n\n"
    "typedef struct YsVal YsVal;\n"
    "typedef YsVal (*YsFnPtr)(void *env, int argc, YsVal *argv);\n"
    "typedef struct { YsFnPtr fn; void *env; } YsClosure;\n"
    "typedef struct { const char *name; YsVal *vals; const char **keys; int count; } YsStruct;\n"
    "typedef struct { YsVal *keys; YsVal *vals; int len; int cap; } YsMap;\n"
    "struct YsVal {\n"
    "    YsKind kind;\n"
    "    union {\n"
    "        int64_t i;\n"
    "        double f;\n"
    "        const char *s;\n"
    "        struct { YsVal *data; int len; int cap; } arr;\n"
    "        struct { float *data; int len; } ten;\n"
    "        struct { uint8_t *data; int len; } buf;\n"
    "        YsMap *map;\n"
    "        YsStruct *st;\n"
    "        YsClosure cls;\n"
    "    };\n"
    "};\n\n"
    "static jmp_buf *g_try_stack[64];\n"
    "static int g_try_top = 0;\n"
    "static YsVal g_throw_val = {0};\n\n"
    "static inline YsVal ys_nil(void) { YsVal v = {0}; return v; }\n"
    "static inline YsVal ys_int(int64_t x) { YsVal v = {0}; v.kind = YK_INT; v.i = x; return v; }\n"
    "static inline YsVal ys_float(double x) { YsVal v = {0}; v.kind = YK_FLOAT; v.f = x; return v; }\n"
    "static inline YsVal ys_bool(int x) { YsVal v = {0}; v.kind = YK_BOOL; v.i = x ? 1 : 0; return v; }\n"
    "static inline YsVal ys_str(const char *s) { YsVal v = {0}; v.kind = YK_STR; v.s = s ? s : \"\"; return v; }\n"
    "static inline YsVal ys_fn_val(YsFnPtr fn, void *env) { YsVal v = {0}; v.kind = YK_FN; v.cls.fn = fn; v.cls.env = env; return v; }\n"
    "static YsVal ys_call_val(YsVal f, int argc, ...) {\n"
    "    if (f.kind != YK_FN || !f.cls.fn) return ys_nil();\n"
    "    YsVal args[16]; int n = argc < 16 ? argc : 16;\n"
    "    va_list ap; va_start(ap, argc);\n"
    "    for (int i = 0; i < n; i++) args[i] = va_arg(ap, YsVal);\n"
    "    va_end(ap);\n"
    "    return f.cls.fn(f.cls.env, n, args);\n"
    "}\n"
    "static YsVal ys_dispatch_method(YsVal recv, const char *method, int argc, ...);\n\n"
    "static void ys_throw(YsVal v) {\n"
    "    g_throw_val = v;\n"
    "    if (g_try_top > 0) longjmp(*g_try_stack[g_try_top - 1], 1);\n"
    "    fprintf(stderr, \"uncaught error: %s\\n\", v.kind == YK_STR ? v.s : \"error\");\n"
    "    exit(1);\n"
    "}\n\n"
    "static void *ys_xalloc(size_t n) {\n"
    "    if (!g_arena) ys_throw(ys_str(\"out of memory: arena not initialized\"));\n"
    "    void *p = megh_arena_alloc(g_arena, n ? n : 1);\n"
    "    if (!p) ys_throw(ys_str(\"out of memory\"));\n"
    "    return p;\n"
    "}\n\n"
    "static inline int64_t ys_as_int(YsVal v) {\n"
    "    if (v.kind == YK_INT || v.kind == YK_BOOL) return v.i;\n"
    "    if (v.kind == YK_FLOAT) return (int64_t)v.f;\n"
    "    return 0;\n"
    "}\n"
    "static inline double ys_as_float(YsVal v) {\n"
    "    if (v.kind == YK_FLOAT) return v.f;\n"
    "    if (v.kind == YK_INT || v.kind == YK_BOOL) return (double)v.i;\n"
    "    return 0.0;\n"
    "}\n"
    "static inline void *ys_as_ptr(YsVal v) {\n"
    "    if (v.kind == YK_BUF) return (void *)v.buf.data;\n"
    "    if (v.kind == YK_TENSOR) return (void *)v.ten.data;\n"
    "    if (v.kind == YK_STR) return (void *)v.s;\n"
    "    if (v.kind == YK_INT) return (void *)(uintptr_t)v.i;\n"
    "    return NULL;\n"
    "}\n"
    "static inline YsVal ys_ptr(void *p) { return ys_int((int64_t)(uintptr_t)p); }\n"
    "static inline int ys_truthy(YsVal v) {\n"
    "    if (v.kind == YK_NIL) return 0;\n"
    "    if (v.kind == YK_BOOL || v.kind == YK_INT) return v.i != 0;\n"
    "    if (v.kind == YK_FLOAT) return v.f != 0.0;\n"
    "    if (v.kind == YK_STR) return v.s && v.s[0] != 0;\n"
    "    if (v.kind == YK_ARR) return v.arr.len > 0;\n"
    "    if (v.kind == YK_TENSOR) return v.ten.len > 0;\n"
    "    if (v.kind == YK_BUF) return v.buf.len > 0;\n"
    "    if (v.kind == YK_MAP) return v.map && v.map->len > 0;\n"
    "    if (v.kind == YK_STRUCT) return v.st != NULL;\n"
    "    return 0;\n"
    "}\n\n"
    "static YsVal ys_op_add(YsVal a, YsVal b) {\n"
    "    if (a.kind == YK_FLOAT || b.kind == YK_FLOAT) return ys_float(ys_as_float(a) + ys_as_float(b));\n"
    "    if (a.kind == YK_STR && b.kind == YK_STR) {\n"
    "        size_t la = strlen(a.s), lb = strlen(b.s);\n"
    "        char *p = (char *)ys_xalloc(la + lb + 1);\n"
    "        memcpy(p, a.s, la); memcpy(p + la, b.s, lb); p[la + lb] = 0;\n"
    "        return ys_str(p);\n"
    "    }\n"
    "    return ys_int((int64_t)((uint64_t)ys_as_int(a) + (uint64_t)ys_as_int(b)));\n"
    "}\n"
    "static YsVal ys_op_sub(YsVal a, YsVal b) {\n"
    "    if (a.kind == YK_FLOAT || b.kind == YK_FLOAT) return ys_float(ys_as_float(a) - ys_as_float(b));\n"
    "    return ys_int((int64_t)((uint64_t)ys_as_int(a) - (uint64_t)ys_as_int(b)));\n"
    "}\n"
    "static YsVal ys_op_mul(YsVal a, YsVal b) {\n"
    "    if (a.kind == YK_FLOAT || b.kind == YK_FLOAT) return ys_float(ys_as_float(a) * ys_as_float(b));\n"
    "    return ys_int((int64_t)((uint64_t)ys_as_int(a) * (uint64_t)ys_as_int(b)));\n"
    "}\n"
    "static YsVal ys_op_div(YsVal a, YsVal b) {\n"
    "    if (a.kind == YK_FLOAT || b.kind == YK_FLOAT) {\n"
    "        double d = ys_as_float(b);\n"
    "        if (d == 0.0) ys_throw(ys_str(\"division by zero\"));\n"
    "        return ys_float(ys_as_float(a) / d);\n"
    "    }\n"
    "    int64_t x = ys_as_int(a), y = ys_as_int(b);\n"
    "    if (y == 0) ys_throw(ys_str(\"division by zero\"));\n"
    "    if (x == INT64_MIN && y == -1) return ys_int(INT64_MIN);\n"
    "    return ys_int(x / y);\n"
    "}\n"
    "static YsVal ys_op_mod(YsVal a, YsVal b) {\n"
    "    int64_t x = ys_as_int(a), y = ys_as_int(b);\n"
    "    if (y == 0) ys_throw(ys_str(\"modulo by zero\"));\n"
    "    if (x == INT64_MIN && y == -1) return ys_int(0);\n"
    "    return ys_int(x % y);\n"
    "}\n"
    "static YsVal ys_op_neg(YsVal a) {\n"
    "    if (a.kind == YK_FLOAT) return ys_float(-a.f);\n"
    "    return ys_int((int64_t)(-(uint64_t)ys_as_int(a)));\n"
    "}\n"
    "static YsVal ys_op_not(YsVal a) { return ys_bool(!ys_truthy(a)); }\n"
    "static YsVal ys_op_bnot(YsVal a) { return ys_int(~ys_as_int(a)); }\n"
    "static YsVal ys_op_band(YsVal a, YsVal b) { return ys_int(ys_as_int(a) & ys_as_int(b)); }\n"
    "static YsVal ys_op_bor(YsVal a, YsVal b) { return ys_int(ys_as_int(a) | ys_as_int(b)); }\n"
    "static YsVal ys_op_bxor(YsVal a, YsVal b) { return ys_int(ys_as_int(a) ^ ys_as_int(b)); }\n"
    "static YsVal ys_op_shl(YsVal a, YsVal b) { uint64_t s = (uint64_t)ys_as_int(b) & 63u; return ys_int((int64_t)((uint64_t)ys_as_int(a) << s)); }\n"
    "static YsVal ys_op_shr(YsVal a, YsVal b) { uint64_t s = (uint64_t)ys_as_int(b) & 63u; return ys_int(ys_as_int(a) >> s); }\n"
    "static int ys_eq_raw(YsVal a, YsVal b) {\n"
    "    if (a.kind != b.kind) {\n"
    "        if ((a.kind == YK_INT && b.kind == YK_FLOAT) || (a.kind == YK_FLOAT && b.kind == YK_INT))\n"
    "            return ys_as_float(a) == ys_as_float(b);\n"
    "        return 0;\n"
    "    }\n"
    "    switch (a.kind) {\n"
    "        case YK_NIL: return 1;\n"
    "        case YK_INT: case YK_BOOL: return a.i == b.i;\n"
    "        case YK_FLOAT: return a.f == b.f;\n"
    "        case YK_STR: return strcmp(a.s, b.s) == 0;\n"
    "        default: return 0;\n"
    "    }\n"
    "}\n"
    "static YsVal ys_op_eq(YsVal a, YsVal b) { return ys_bool(ys_eq_raw(a, b)); }\n"
    "static YsVal ys_op_neq(YsVal a, YsVal b) { return ys_bool(!ys_eq_raw(a, b)); }\n"
    "static YsVal ys_op_lt(YsVal a, YsVal b) {\n"
    "    if (a.kind == YK_STR && b.kind == YK_STR) return ys_bool(strcmp(a.s, b.s) < 0);\n"
    "    if (a.kind == YK_FLOAT || b.kind == YK_FLOAT) return ys_bool(ys_as_float(a) < ys_as_float(b));\n"
    "    return ys_bool(ys_as_int(a) < ys_as_int(b));\n"
    "}\n"
    "static YsVal ys_op_lte(YsVal a, YsVal b) {\n"
    "    if (a.kind == YK_STR && b.kind == YK_STR) return ys_bool(strcmp(a.s, b.s) <= 0);\n"
    "    if (a.kind == YK_FLOAT || b.kind == YK_FLOAT) return ys_bool(ys_as_float(a) <= ys_as_float(b));\n"
    "    return ys_bool(ys_as_int(a) <= ys_as_int(b));\n"
    "}\n"
    "static YsVal ys_op_gt(YsVal a, YsVal b) { return ys_op_lt(b, a); }\n"
    "static YsVal ys_op_gte(YsVal a, YsVal b) { return ys_op_lte(b, a); }\n"
    "static YsVal ys_op_and(YsVal a, YsVal b) { return ys_bool(ys_truthy(a) && ys_truthy(b)); }\n"
    "static YsVal ys_op_or(YsVal a, YsVal b) { return ys_bool(ys_truthy(a) || ys_truthy(b)); }\n\n"
    "static YsVal ys_arr_new(int n) {\n"
    "    if (n < 0) ys_throw(ys_str(\"negative array size\"));\n"
    "    YsVal v = {0}; v.kind = YK_ARR; v.arr.len = n; v.arr.cap = n > 0 ? n : 1;\n"
    "    v.arr.data = (YsVal *)ys_xalloc((size_t)v.arr.cap * sizeof(YsVal));\n"
    "    return v;\n"
    "}\n"
    "static YsVal ys_arr_of(int n, ...) {\n"
    "    YsVal v = ys_arr_new(n); va_list ap; va_start(ap, n);\n"
    "    for (int i = 0; i < n; i++) v.arr.data[i] = va_arg(ap, YsVal);\n"
    "    va_end(ap); return v;\n"
    "}\n"
    "static YsVal ys_arr_get(YsVal a, YsVal idx) {\n"
    "    int64_t i = ys_as_int(idx);\n"
    "    if (a.kind != YK_ARR || i < 0 || i >= a.arr.len) return ys_nil();\n"
    "    return a.arr.data[i];\n"
    "}\n"
    "static void ys_arr_set(YsVal a, YsVal idx, YsVal val) {\n"
    "    int64_t i = ys_as_int(idx);\n"
    "    if (a.kind == YK_ARR && i >= 0 && i < a.arr.len) a.arr.data[i] = val;\n"
    "}\n"
    "static YsVal ys_len(YsVal a) {\n"
    "    if (a.kind == YK_ARR) return ys_int(a.arr.len);\n"
    "    if (a.kind == YK_TENSOR) return ys_int(a.ten.len);\n"
    "    if (a.kind == YK_BUF) return ys_int(a.buf.len);\n"
    "    if (a.kind == YK_MAP) return ys_int(a.map ? a.map->len : 0);\n"
    "    if (a.kind == YK_STR) return ys_int((int64_t)strlen(a.s));\n"
    "    return ys_int(0);\n"
    "}\n"
    "static YsVal ys_buf_new(YsVal lv) {\n"
    "    int64_t n64 = ys_as_int(lv);\n"
    "    if (n64 < 0 || n64 > 67108864) ys_throw(ys_str(\"y.buf.new: invalid size\"));\n"
    "    int n = (int)n64; YsVal v = {0}; v.kind = YK_BUF; v.buf.len = n;\n"
    "    if (n > 0) v.buf.data = (uint8_t *)ys_xalloc((size_t)n);\n"
    "    return v;\n"
    "}\n"
    "static YsVal ys_buf_get(YsVal b, YsVal idx) {\n"
    "    int64_t i = ys_as_int(idx);\n"
    "    if (b.kind != YK_BUF || i < 0 || i >= b.buf.len) ys_throw(ys_str(\"y.buf.get: index out of range\"));\n"
    "    return ys_int(b.buf.data[i]);\n"
    "}\n"
    "static YsVal ys_buf_set(YsVal b, YsVal idx, YsVal val) {\n"
    "    int64_t i = ys_as_int(idx);\n"
    "    if (b.kind != YK_BUF || i < 0 || i >= b.buf.len) ys_throw(ys_str(\"y.buf.set: index out of range\"));\n"
    "    b.buf.data[i] = (uint8_t)(ys_as_int(val) & 0xFF);\n"
    "    return ys_nil();\n"
    "}\n"
    "static YsVal ys_buf_from_str(YsVal s) {\n"
    "    const char *p = (s.kind == YK_STR) ? s.s : \"\";\n"
    "    int n = (int)strlen(p); YsVal v = ys_buf_new(ys_int(n));\n"
    "    if (n > 0) memcpy(v.buf.data, p, (size_t)n);\n"
    "    return v;\n"
    "}\n"
    "static YsVal ys_buf_to_str(YsVal b) {\n"
    "    if (b.kind != YK_BUF || b.buf.len <= 0) return ys_str(\"\");\n"
    "    char *p = (char *)ys_xalloc((size_t)b.buf.len + 1);\n"
    "    memcpy(p, b.buf.data, (size_t)b.buf.len); p[b.buf.len] = 0;\n"
    "    return ys_str(p);\n"
    "}\n"
    "static YsVal ys_map_new(void) {\n"
    "    YsVal v = {0}; v.kind = YK_MAP;\n"
    "    v.map = (YsMap *)ys_xalloc(sizeof(YsMap));\n"
    "    v.map->cap = 16;\n"
    "    v.map->keys = (YsVal *)ys_xalloc(16 * sizeof(YsVal));\n"
    "    v.map->vals = (YsVal *)ys_xalloc(16 * sizeof(YsVal));\n"
    "    return v;\n"
    "}\n"
    "static YsVal ys_map_set(YsVal m, YsVal k, YsVal val) {\n"
    "    if (m.kind != YK_MAP || !m.map) return ys_nil();\n"
    "    for (int i = 0; i < m.map->len; i++) {\n"
    "        if (ys_eq_raw(m.map->keys[i], k)) { m.map->vals[i] = val; return ys_nil(); }\n"
    "    }\n"
    "    if (m.map->len == m.map->cap) {\n"
    "        int nc = m.map->cap * 2;\n"
    "        YsVal *nk = (YsVal *)ys_xalloc((size_t)nc * sizeof(YsVal));\n"
    "        YsVal *nv = (YsVal *)ys_xalloc((size_t)nc * sizeof(YsVal));\n"
    "        memcpy(nk, m.map->keys, (size_t)m.map->len * sizeof(YsVal));\n"
    "        memcpy(nv, m.map->vals, (size_t)m.map->len * sizeof(YsVal));\n"
    "        m.map->keys = nk; m.map->vals = nv; m.map->cap = nc;\n"
    "    }\n"
    "    m.map->keys[m.map->len] = k; m.map->vals[m.map->len] = val; m.map->len++;\n"
    "    return ys_nil();\n"
    "}\n"
    "static YsVal ys_map_get(YsVal m, YsVal k) {\n"
    "    if (m.kind != YK_MAP || !m.map) return ys_nil();\n"
    "    for (int i = 0; i < m.map->len; i++) if (ys_eq_raw(m.map->keys[i], k)) return m.map->vals[i];\n"
    "    return ys_nil();\n"
    "}\n"
    "static YsVal ys_map_has(YsVal m, YsVal k) {\n"
    "    if (m.kind != YK_MAP || !m.map) return ys_bool(0);\n"
    "    for (int i = 0; i < m.map->len; i++) if (ys_eq_raw(m.map->keys[i], k)) return ys_bool(1);\n"
    "    return ys_bool(0);\n"
    "}\n"
    "static YsVal ys_map_delete(YsVal m, YsVal k) {\n"
    "    if (m.kind != YK_MAP || !m.map) return ys_bool(0);\n"
    "    for (int i = 0; i < m.map->len; i++) {\n"
    "        if (ys_eq_raw(m.map->keys[i], k)) {\n"
    "            m.map->keys[i] = m.map->keys[m.map->len - 1];\n"
    "            m.map->vals[i] = m.map->vals[m.map->len - 1];\n"
    "            m.map->len--; return ys_bool(1);\n"
    "        }\n"
    "    }\n"
    "    return ys_bool(0);\n"
    "}\n"
    "static YsVal ys_struct_of(const char *name, int count, ...) {\n"
    "    YsVal v = {0}; v.kind = YK_STRUCT;\n"
    "    v.st = (YsStruct *)ys_xalloc(sizeof(YsStruct));\n"
    "    v.st->name = name; v.st->count = count;\n"
    "    if (count > 0) {\n"
    "        v.st->keys = (const char **)ys_xalloc((size_t)count * sizeof(const char *));\n"
    "        v.st->vals = (YsVal *)ys_xalloc((size_t)count * sizeof(YsVal));\n"
    "        va_list ap; va_start(ap, count);\n"
    "        for (int i = 0; i < count; i++) {\n"
    "            v.st->keys[i] = va_arg(ap, const char *);\n"
    "            v.st->vals[i] = va_arg(ap, YsVal);\n"
    "        }\n"
    "        va_end(ap);\n"
    "    }\n"
    "    return v;\n"
    "}\n"
    "static YsVal ys_struct_get(YsVal s, const char *key) {\n"
    "    if (s.kind != YK_STRUCT || !s.st) return ys_nil();\n"
    "    for (int i = 0; i < s.st->count; i++) if (strcmp(s.st->keys[i], key) == 0) return s.st->vals[i];\n"
    "    return ys_nil();\n"
    "}\n"
    "static void ys_struct_set(YsVal s, const char *key, YsVal val) {\n"
    "    if (s.kind != YK_STRUCT || !s.st) return;\n"
    "    for (int i = 0; i < s.st->count; i++) {\n"
    "        if (strcmp(s.st->keys[i], key) == 0) { s.st->vals[i] = val; return; }\n"
    "    }\n"
    "}\n"
    "static YsVal ys_print(YsVal v) {\n"
    "    if (v.kind == YK_INT) printf(\"%lld\", (long long)v.i);\n"
    "    else if (v.kind == YK_FLOAT) {\n"
    "        if (floor(v.f) == v.f && fabs(v.f) < 1e15) printf(\"%.1f\", v.f);\n"
    "        else printf(\"%.6g\", v.f);\n"
    "    } else if (v.kind == YK_BOOL) printf(\"%s\", v.i ? \"true\" : \"false\");\n"
    "    else if (v.kind == YK_STR) fputs(v.s, stdout);\n"
    "    else printf(\"nil\");\n"
    "    return ys_nil();\n"
    "}\n"
    "static YsVal ys_println(YsVal v) { ys_print(v); putchar('\\n'); return ys_nil(); }\n\n"
    "static YsVal ys_tensor_new(YsVal lv) {\n"
    "    int64_t n64 = ys_as_int(lv);\n"
    "    if (n64 < 0 || n64 > 16777216) ys_throw(ys_str(\"y.tensor.new: invalid size\"));\n"
    "    int n = (int)n64; YsVal v = {0}; v.kind = YK_TENSOR; v.ten.len = n;\n"
    "    if (n > 0) v.ten.data = (float *)ys_xalloc((size_t)n * sizeof(float));\n"
    "    return v;\n"
    "}\n"
    "static YsVal ys_tensor_from_array(YsVal a) {\n"
    "    if (a.kind != YK_ARR) return ys_nil();\n"
    "    YsVal v = ys_tensor_new(ys_int(a.arr.len));\n"
    "    for (int i = 0; i < a.arr.len; i++) v.ten.data[i] = (float)ys_as_float(a.arr.data[i]);\n"
    "    return v;\n"
    "}\n"
    "static YsVal ys_tensor_get(YsVal t, YsVal idx) {\n"
    "    int64_t i = ys_as_int(idx);\n"
    "    if (t.kind != YK_TENSOR || i < 0 || i >= t.ten.len) return ys_nil();\n"
    "    return ys_float((double)t.ten.data[i]);\n"
    "}\n"
    "static YsVal ys_tensor_set(YsVal t, YsVal idx, YsVal val) {\n"
    "    int64_t i = ys_as_int(idx);\n"
    "    if (t.kind == YK_TENSOR && i >= 0 && i < t.ten.len) t.ten.data[i] = (float)ys_as_float(val);\n"
    "    return ys_nil();\n"
    "}\n"
    "static YsVal ys_tensor_dot(YsVal a, YsVal b) {\n"
    "    if (a.kind != YK_TENSOR || b.kind != YK_TENSOR) return ys_float(0.0);\n"
    "    double acc = 0.0; int n = a.ten.len < b.ten.len ? a.ten.len : b.ten.len;\n"
    "    for (int i = 0; i < n; i++) acc += (double)a.ten.data[i] * (double)b.ten.data[i];\n"
    "    return ys_float(acc);\n"
    "}\n"
    "static YsVal ys_tensor_add(YsVal a, YsVal b) {\n"
    "    if (a.kind != YK_TENSOR || b.kind != YK_TENSOR) return ys_nil();\n"
    "    YsVal out = ys_tensor_new(ys_int(a.ten.len));\n"
    "    for (int i = 0; i < a.ten.len && i < b.ten.len; i++) out.ten.data[i] = a.ten.data[i] + b.ten.data[i];\n"
    "    return out;\n"
    "}\n"
    "static YsVal ys_tensor_scale(YsVal a, YsVal s) {\n"
    "    if (a.kind != YK_TENSOR) return ys_nil();\n"
    "    float sc = (float)ys_as_float(s); YsVal out = ys_tensor_new(ys_int(a.ten.len));\n"
    "    for (int i = 0; i < a.ten.len; i++) out.ten.data[i] = a.ten.data[i] * sc;\n"
    "    return out;\n"
    "}\n"
    "static YsVal ys_tensor_relu(YsVal a) {\n"
    "    if (a.kind != YK_TENSOR) return ys_nil();\n"
    "    YsVal out = ys_tensor_new(ys_int(a.ten.len));\n"
    "    for (int i = 0; i < a.ten.len; i++) out.ten.data[i] = a.ten.data[i] > 0.0f ? a.ten.data[i] : 0.0f;\n"
    "    return out;\n"
    "}\n"
    "static YsVal ys_tensor_sum(YsVal a) {\n"
    "    if (a.kind != YK_TENSOR) return ys_float(0.0);\n"
    "    double acc = 0.0; for (int i = 0; i < a.ten.len; i++) acc += (double)a.ten.data[i];\n"
    "    return ys_float(acc);\n"
    "}\n"
    "static YsVal ys_tensor_softmax(YsVal a) {\n"
    "    if (a.kind != YK_TENSOR) return ys_nil();\n"
    "    YsVal out = ys_tensor_new(ys_int(a.ten.len));\n"
    "    if (a.ten.len == 0) return out;\n"
    "    float mx = a.ten.data[0]; for (int i = 1; i < a.ten.len; i++) if (a.ten.data[i] > mx) mx = a.ten.data[i];\n"
    "    double denom = 0.0;\n"
    "    for (int i = 0; i < a.ten.len; i++) { out.ten.data[i] = expf(a.ten.data[i] - mx); denom += out.ten.data[i]; }\n"
    "    if (denom > 0.0) for (int i = 0; i < a.ten.len; i++) out.ten.data[i] = (float)(out.ten.data[i] / denom);\n"
    "    return out;\n"
    "}\n"
    "static YsVal ys_tensor_matmul(YsVal a, YsVal b, YsVal mv, YsVal kv, YsVal nv) {\n"
    "    if (a.kind != YK_TENSOR || b.kind != YK_TENSOR) return ys_nil();\n"
    "    int64_t m = ys_as_int(mv), k = ys_as_int(kv), n = ys_as_int(nv);\n"
    "    if (m <= 0 || k <= 0 || n <= 0 || m > 65536 || k > 65536 || n > 65536) ys_throw(ys_str(\"y.tensor.matmul: invalid dims\"));\n"
    "    if (m * k > a.ten.len || k * n > b.ten.len) ys_throw(ys_str(\"y.tensor.matmul: shape out of bounds\"));\n"
    "    YsVal out = ys_tensor_new(ys_int(m * n));\n"
    "    for (int64_t i = 0; i < m; i++)\n"
    "        for (int64_t p = 0; p < k; p++) {\n"
    "            float aik = a.ten.data[i * k + p];\n"
    "            for (int64_t j = 0; j < n; j++) out.ten.data[i * n + j] += aik * b.ten.data[p * n + j];\n"
    "        }\n"
    "    return out;\n"
    "}\n"
    "static YsVal ys_fs_read(YsVal path) {\n"
    "    if (path.kind != YK_STR || !path.s[0]) ys_throw(ys_str(\"y.fs.read: invalid path\"));\n"
    "    FILE *f = fopen(path.s, \"rb\");\n"
    "    if (!f) ys_throw(ys_str(\"y.fs.read: cannot open file\"));\n"
    "    fseek(f, 0, SEEK_END); long sz = ftell(f); fseek(f, 0, SEEK_SET);\n"
    "    if (sz < 0) { fclose(f); ys_throw(ys_str(\"y.fs.read: seek failed\")); }\n"
    "    char *buf = (char *)ys_xalloc((size_t)sz + 1);\n"
    "    if (sz > 0) { size_t n = fread(buf, 1, (size_t)sz, f); buf[n] = 0; } else { buf[0] = 0; }\n"
    "    fclose(f);\n"
    "    return ys_str(buf);\n"
    "}\n"
    "static YsVal ys_fs_write(YsVal path, YsVal content) {\n"
    "    if (path.kind != YK_STR || !path.s[0]) ys_throw(ys_str(\"y.fs.write: invalid path\"));\n"
    "    const char *s = (content.kind == YK_STR) ? content.s : \"\";\n"
    "    FILE *f = fopen(path.s, \"wb\");\n"
    "    if (!f) ys_throw(ys_str(\"y.fs.write: cannot open file\"));\n"
    "    size_t len = strlen(s);\n"
    "    if (len > 0) fwrite(s, 1, len, f);\n"
    "    fclose(f);\n"
    "    return ys_bool(1);\n"
    "}\n"
    "static YsVal ys_fs_append(YsVal path, YsVal content) {\n"
    "    if (path.kind != YK_STR || !path.s[0]) ys_throw(ys_str(\"y.fs.append: invalid path\"));\n"
    "    const char *s = (content.kind == YK_STR) ? content.s : \"\";\n"
    "    FILE *f = fopen(path.s, \"ab\");\n"
    "    if (!f) ys_throw(ys_str(\"y.fs.append: cannot open file\"));\n"
    "    size_t len = strlen(s);\n"
    "    if (len > 0) fwrite(s, 1, len, f);\n"
    "    fclose(f);\n"
    "    return ys_bool(1);\n"
    "}\n"
    "static YsVal ys_fs_exists(YsVal path) {\n"
    "    if (path.kind != YK_STR || !path.s[0]) return ys_bool(0);\n"
    "    FILE *f = fopen(path.s, \"rb\");\n"
    "    if (f) { fclose(f); return ys_bool(1); }\n"
    "    return ys_bool(0);\n"
    "}\n"
    "static YsVal ys_fs_delete(YsVal path) {\n"
    "    if (path.kind != YK_STR || !path.s[0]) return ys_bool(0);\n"
    "    return ys_bool(remove(path.s) == 0);\n"
    "}\n"
    "static YsVal ys_to_str(YsVal v) {\n"
    "    if (v.kind == YK_STR) return v;\n"
    "    char *b = (char *)ys_xalloc(64);\n"
    "    if (v.kind == YK_INT) snprintf(b, 64, \"%lld\", (long long)v.i);\n"
    "    else if (v.kind == YK_FLOAT) snprintf(b, 64, \"%.6g\", v.f);\n"
    "    else if (v.kind == YK_BOOL) snprintf(b, 64, \"%s\", v.i ? \"true\" : \"false\");\n"
    "    else snprintf(b, 64, \"nil\");\n"
    "    return ys_str(b);\n"
    "}\n"
    "static YsVal ys_to_int(YsVal v) {\n"
    "    if (v.kind == YK_STR) return ys_int(strtoll(v.s, NULL, 10));\n"
    "    return ys_int(ys_as_int(v));\n"
    "}\n"
    "static YsVal ys_to_float(YsVal v) {\n"
    "    if (v.kind == YK_STR) return ys_float(strtod(v.s, NULL));\n"
    "    return ys_float(ys_as_float(v));\n"
    "}\n"
    "static YsVal ys_math_sqrt(YsVal v) { return ys_float(sqrt(ys_as_float(v))); }\n"
    "static YsVal ys_math_abs(YsVal v) {\n"
    "    if (v.kind == YK_INT) return ys_int(v.i < 0 ? -v.i : v.i);\n"
    "    return ys_float(fabs(ys_as_float(v)));\n"
    "}\n"
    "static YsVal ys_math_floor(YsVal v) { return ys_float(floor(ys_as_float(v))); }\n"
    "static YsVal ys_math_ceil(YsVal v) { return ys_float(ceil(ys_as_float(v))); }\n"
    "static YsVal ys_math_sin(YsVal v) { return ys_float(sin(ys_as_float(v))); }\n"
    "static YsVal ys_math_cos(YsVal v) { return ys_float(cos(ys_as_float(v))); }\n"
    "static YsVal ys_math_pow(YsVal a, YsVal b) { return ys_float(pow(ys_as_float(a), ys_as_float(b))); }\n"
    "static YsVal ys_str_contains(YsVal s, YsVal sub) {\n"
    "    if (s.kind != YK_STR || sub.kind != YK_STR) return ys_bool(0);\n"
    "    return ys_bool(strstr(s.s, sub.s) != NULL);\n"
    "}\n"
    "static YsVal ys_str_starts(YsVal s, YsVal pfx) {\n"
    "    if (s.kind != YK_STR || pfx.kind != YK_STR) return ys_bool(0);\n"
    "    size_t n = strlen(pfx.s);\n"
    "    return ys_bool(strncmp(s.s, pfx.s, n) == 0);\n"
    "}\n"
    "static YsVal ys_str_ends(YsVal s, YsVal sfx) {\n"
    "    if (s.kind != YK_STR || sfx.kind != YK_STR) return ys_bool(0);\n"
    "    size_t sl = strlen(s.s), pl = strlen(sfx.s);\n"
    "    return ys_bool(sl >= pl && memcmp(s.s + sl - pl, sfx.s, pl) == 0);\n"
    "}\n"
    "static YsVal ys_str_trim(YsVal s) {\n"
    "    if (s.kind != YK_STR) return ys_str(\"\");\n"
    "    const char *a = s.s;\n"
    "    while (*a == ' ' || *a == '\\t' || *a == '\\n' || *a == '\\r') a++;\n"
    "    size_t len = strlen(a);\n"
    "    while (len > 0 && (a[len-1] == ' ' || a[len-1] == '\\t' || a[len-1] == '\\n' || a[len-1] == '\\r')) len--;\n"
    "    char *out = (char *)ys_xalloc(len + 1);\n"
    "    memcpy(out, a, len); out[len] = 0;\n"
    "    return ys_str(out);\n"
    "}\n"
    "static YsVal ys_from_megh_json(const MeghJsonVal *v, int depth) {\n"
    "    if (!v || depth > 128) return ys_nil();\n"
    "    switch (v->type) {\n"
    "        case MEGH_JSON_NULL: return ys_nil();\n"
    "        case MEGH_JSON_BOOL: return ys_bool(v->as.boolean ? 1 : 0);\n"
    "        case MEGH_JSON_NUMBER: {\n"
    "            double d = v->as.number;\n"
    "            if (isfinite(d) && floor(d) == d && fabs(d) <= 9.0e15) return ys_int((int64_t)d);\n"
    "            return ys_float(d);\n"
    "        }\n"
    "        case MEGH_JSON_STRING: {\n"
    "            char *p = (char *)ys_xalloc(v->as.str.len + 1);\n"
    "            if (v->as.str.len > 0) memcpy(p, v->as.str.data, v->as.str.len);\n"
    "            p[v->as.str.len] = 0;\n"
    "            return ys_str(p);\n"
    "        }\n"
    "        case MEGH_JSON_ARRAY: {\n"
    "            size_t n = megh_vec_len(v->as.arr);\n"
    "            YsVal arr = ys_arr_new((int)n);\n"
    "            for (size_t i = 0; i < n; i++) arr.arr.data[i] = ys_from_megh_json(v->as.arr[i], depth + 1);\n"
    "            return arr;\n"
    "        }\n"
    "        case MEGH_JSON_OBJECT: {\n"
    "            size_t n = megh_vec_len(v->as.obj);\n"
    "            YsVal st = {0}; st.kind = YK_STRUCT;\n"
    "            st.st = (YsStruct *)ys_xalloc(sizeof(YsStruct));\n"
    "            st.st->name = \"\"; st.st->count = (int)n;\n"
    "            if (n > 0) {\n"
    "                st.st->keys = (const char **)ys_xalloc(n * sizeof(const char *));\n"
    "                st.st->vals = (YsVal *)ys_xalloc(n * sizeof(YsVal));\n"
    "                for (size_t i = 0; i < n; i++) {\n"
    "                    MeghStr8 k = v->as.obj[i].key;\n"
    "                    char *ks = (char *)ys_xalloc(k.len + 1);\n"
    "                    if (k.len > 0) memcpy(ks, k.data, k.len);\n"
    "                    ks[k.len] = 0;\n"
    "                    st.st->keys[i] = ks;\n"
    "                    st.st->vals[i] = ys_from_megh_json(v->as.obj[i].val, depth + 1);\n"
    "                }\n"
    "            }\n"
    "            return st;\n"
    "        }\n"
    "        default: return ys_nil();\n"
    "    }\n"
    "}\n"
    "static YsVal ys_json_parse(YsVal s) {\n"
    "    if (s.kind != YK_STR) return ys_nil();\n"
    "    MeghArena *a = megh_arena_create(16 * 1024);\n"
    "    if (!a) ys_throw(ys_str(\"y.json.parse: out of memory\"));\n"
    "    MeghStr8 inp = {(const uint8_t *)s.s, strlen(s.s)};\n"
    "    bool ok = false;\n"
    "    MeghJsonVal *parsed = megh_json_parse(a, inp, &ok);\n"
    "    YsVal out = (ok && parsed) ? ys_from_megh_json(parsed, 0) : ys_nil();\n"
    "    megh_arena_destroy(a);\n"
    "    return out;\n"
    "}\n"
    "typedef struct { char *data; size_t len; size_t cap; } YsJBuf;\n"
    "static void ys_jb_push(YsJBuf *b, const char *s, size_t n) {\n"
    "    if (b->len + n + 1 > b->cap) {\n"
    "        size_t nc = b->cap ? b->cap * 2 : 256;\n"
    "        while (nc < b->len + n + 1) nc *= 2;\n"
    "        char *nb = (char *)ys_xalloc(nc);\n"
    "        if (b->len > 0) memcpy(nb, b->data, b->len);\n"
    "        b->data = nb; b->cap = nc;\n"
    "    }\n"
    "    if (n > 0) memcpy(b->data + b->len, s, n);\n"
    "    b->len += n; b->data[b->len] = 0;\n"
    "}\n"
    "static void ys_jb_esc(YsJBuf *b, const char *s) {\n"
    "    ys_jb_push(b, \"\\\"\", 1);\n"
    "    for (; s && *s; s++) {\n"
    "        if (*s == '\"') ys_jb_push(b, \"\\\\\\\"\", 2);\n"
    "        else if (*s == '\\\\') ys_jb_push(b, \"\\\\\\\\\", 2);\n"
    "        else if (*s == '\\n') ys_jb_push(b, \"\\\\n\", 2);\n"
    "        else if (*s == '\\t') ys_jb_push(b, \"\\\\t\", 2);\n"
    "        else if (*s == '\\r') ys_jb_push(b, \"\\\\r\", 2);\n"
    "        else ys_jb_push(b, s, 1);\n"
    "    }\n"
    "    ys_jb_push(b, \"\\\"\", 1);\n"
    "}\n"
    "static void ys_json_emit_val(YsJBuf *b, YsVal v, int depth) {\n"
    "    if (depth > 64) { ys_jb_push(b, \"null\", 4); return; }\n"
    "    char tmp[64];\n"
    "    if (v.kind == YK_STR) ys_jb_esc(b, v.s);\n"
    "    else if (v.kind == YK_INT) { int n = snprintf(tmp, sizeof(tmp), \"%lld\", (long long)v.i); ys_jb_push(b, tmp, (size_t)n); }\n"
    "    else if (v.kind == YK_FLOAT) { int n = snprintf(tmp, sizeof(tmp), \"%g\", v.f); ys_jb_push(b, tmp, (size_t)n); }\n"
    "    else if (v.kind == YK_BOOL) ys_jb_push(b, v.i ? \"true\" : \"false\", v.i ? 4 : 5);\n"
    "    else if (v.kind == YK_ARR) {\n"
    "        ys_jb_push(b, \"[\", 1);\n"
    "        for (int i = 0; i < v.arr.len; i++) { if (i > 0) ys_jb_push(b, \", \", 2); ys_json_emit_val(b, v.arr.data[i], depth + 1); }\n"
    "        ys_jb_push(b, \"]\", 1);\n"
    "    } else if (v.kind == YK_STRUCT && v.st) {\n"
    "        ys_jb_push(b, \"{\", 1);\n"
    "        for (int i = 0; i < v.st->count; i++) {\n"
    "            if (i > 0) ys_jb_push(b, \", \", 2);\n"
    "            ys_jb_esc(b, v.st->keys[i]); ys_jb_push(b, \": \", 2); ys_json_emit_val(b, v.st->vals[i], depth + 1);\n"
    "        }\n"
    "        ys_jb_push(b, \"}\", 1);\n"
    "    } else if (v.kind == YK_MAP && v.map) {\n"
    "        ys_jb_push(b, \"{\", 1);\n"
    "        for (int i = 0; i < v.map->len; i++) {\n"
    "            if (i > 0) ys_jb_push(b, \", \", 2);\n"
    "            ys_jb_esc(b, v.map->keys[i].kind == YK_STR ? v.map->keys[i].s : \"\");\n"
    "            ys_jb_push(b, \": \", 2); ys_json_emit_val(b, v.map->vals[i], depth + 1);\n"
    "        }\n"
    "        ys_jb_push(b, \"}\", 1);\n"
    "    } else ys_jb_push(b, \"null\", 4);\n"
    "}\n"
    "static YsVal ys_json_stringify(YsVal v) {\n"
    "    YsJBuf b = {0}; ys_json_emit_val(&b, v, 0);\n"
    "    return ys_str(b.data ? b.data : \"\");\n"
    "}\n\n";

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
