#include "yolish.h"
#include <stdio.h>
#include <string.h>

typedef struct {
    char names[256][64];
    int  count;
} CScope;

static void cscope_reset(CScope *s) { s->count = 0; }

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

static void emit_expr(FILE *out, Node *n) {
    if (!n) { fputs("ys_nil()", out); return; }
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
        default:
            fputs("ys_nil()", out);
            break;
    }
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

static void emit_stmt(FILE *out, Node *n, CScope *sc, int ind) {
    if (!n) return;
    switch (n->kind) {
        case ND_FN:
            break;
        case ND_LET:
        case ND_VAR:
            emit_indent(out, ind);
            if (!cscope_has(sc, n->name)) {
                cscope_add(sc, n->name);
                fputs("YsVal ", out);
            }
            emit_ident(out, n->name);
            fputs(" = ", out);
            emit_expr(out, n->left ? n->left : n->right);
            fputs(";\n", out);
            break;
        case ND_ASSIGN:
            emit_indent(out, ind);
            if (n->left && n->left->kind == ND_IDENT) {
                if (!cscope_has(sc, n->left->name)) {
                    cscope_add(sc, n->left->name);
                    fputs("YsVal ", out);
                }
                emit_ident(out, n->left->name);
                fputs(" = ", out);
                emit_expr(out, n->right);
                fputs(";\n", out);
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
        case ND_RETURN:
            emit_indent(out, ind);
            fputs("return ", out);
            if (n->right || n->left) emit_expr(out, n->right ? n->right : n->left);
            else fputs("ys_nil()", out);
            fputs(";\n", out);
            break;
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
}

static const char *C_PREAMBLE =
    "#define MEGH_IMPLEMENTATION\n"
    "#include \"megh.h\"\n"
    "#include <math.h>\n"
    "#include <stdarg.h>\n"
    "#include <stdint.h>\n"
    "#include <stdio.h>\n"
    "#include <stdlib.h>\n"
    "#include <string.h>\n\n"
    "static MeghArena *g_arena = NULL;\n\n"
    "typedef enum {\n"
    "    YK_NIL = 0, YK_INT, YK_FLOAT, YK_BOOL, YK_STR, YK_ARR, YK_TENSOR\n"
    "} YsKind;\n\n"
    "typedef struct YsVal YsVal;\n"
    "struct YsVal {\n"
    "    YsKind kind;\n"
    "    union {\n"
    "        int64_t i;\n"
    "        double f;\n"
    "        const char *s;\n"
    "        struct { YsVal *data; int len; int cap; } arr;\n"
    "        struct { float *data; int len; } ten;\n"
    "    };\n"
    "};\n\n"
    "static inline YsVal ys_nil(void) { YsVal v = {0}; return v; }\n"
    "static inline YsVal ys_int(int64_t x) { YsVal v = {0}; v.kind = YK_INT; v.i = x; return v; }\n"
    "static inline YsVal ys_float(double x) { YsVal v = {0}; v.kind = YK_FLOAT; v.f = x; return v; }\n"
    "static inline YsVal ys_bool(int x) { YsVal v = {0}; v.kind = YK_BOOL; v.i = x ? 1 : 0; return v; }\n"
    "static inline YsVal ys_str(const char *s) { YsVal v = {0}; v.kind = YK_STR; v.s = s ? s : \"\"; return v; }\n\n"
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
    "static inline int ys_truthy(YsVal v) {\n"
    "    if (v.kind == YK_NIL) return 0;\n"
    "    if (v.kind == YK_BOOL || v.kind == YK_INT) return v.i != 0;\n"
    "    if (v.kind == YK_FLOAT) return v.f != 0.0;\n"
    "    if (v.kind == YK_STR) return v.s && v.s[0] != 0;\n"
    "    if (v.kind == YK_ARR) return v.arr.len > 0;\n"
    "    if (v.kind == YK_TENSOR) return v.ten.len > 0;\n"
    "    return 0;\n"
    "}\n\n"
    "static YsVal ys_op_add(YsVal a, YsVal b) {\n"
    "    if (a.kind == YK_FLOAT || b.kind == YK_FLOAT) return ys_float(ys_as_float(a) + ys_as_float(b));\n"
    "    if (a.kind == YK_STR && b.kind == YK_STR) {\n"
    "        size_t la = strlen(a.s), lb = strlen(b.s);\n"
    "        char *p = (char *)megh_arena_alloc(g_arena, la + lb + 1);\n"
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
    "        if (d == 0.0) { fprintf(stderr, \"division by zero\\n\"); exit(1); }\n"
    "        return ys_float(ys_as_float(a) / d);\n"
    "    }\n"
    "    int64_t x = ys_as_int(a), y = ys_as_int(b);\n"
    "    if (y == 0) { fprintf(stderr, \"division by zero\\n\"); exit(1); }\n"
    "    if (x == INT64_MIN && y == -1) return ys_int(INT64_MIN);\n"
    "    return ys_int(x / y);\n"
    "}\n"
    "static YsVal ys_op_mod(YsVal a, YsVal b) {\n"
    "    int64_t x = ys_as_int(a), y = ys_as_int(b);\n"
    "    if (y == 0) { fprintf(stderr, \"modulo by zero\\n\"); exit(1); }\n"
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
    "    YsVal v = {0}; v.kind = YK_ARR; v.arr.len = n; v.arr.cap = n > 0 ? n : 1;\n"
    "    v.arr.data = (YsVal *)megh_arena_alloc(g_arena, (size_t)v.arr.cap * sizeof(YsVal));\n"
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
    "    if (a.kind == YK_STR) return ys_int((int64_t)strlen(a.s));\n"
    "    return ys_int(0);\n"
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
    "    int n = (int)ys_as_int(lv); YsVal v = {0}; v.kind = YK_TENSOR; v.ten.len = n;\n"
    "    if (n > 0) v.ten.data = (float *)megh_arena_alloc(g_arena, (size_t)n * sizeof(float));\n"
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
    "    double acc = 0.0; int n = a.ten.len < b.ten.len ? a.ten.len : b.ten.len;\n"
    "    for (int i = 0; i < n; i++) acc += (double)a.ten.data[i] * (double)b.ten.data[i];\n"
    "    return ys_float(acc);\n"
    "}\n"
    "static YsVal ys_tensor_add(YsVal a, YsVal b) {\n"
    "    YsVal out = ys_tensor_new(ys_int(a.ten.len));\n"
    "    for (int i = 0; i < a.ten.len && i < b.ten.len; i++) out.ten.data[i] = a.ten.data[i] + b.ten.data[i];\n"
    "    return out;\n"
    "}\n"
    "static YsVal ys_tensor_scale(YsVal a, YsVal s) {\n"
    "    float sc = (float)ys_as_float(s); YsVal out = ys_tensor_new(ys_int(a.ten.len));\n"
    "    for (int i = 0; i < a.ten.len; i++) out.ten.data[i] = a.ten.data[i] * sc;\n"
    "    return out;\n"
    "}\n"
    "static YsVal ys_tensor_relu(YsVal a) {\n"
    "    YsVal out = ys_tensor_new(ys_int(a.ten.len));\n"
    "    for (int i = 0; i < a.ten.len; i++) out.ten.data[i] = a.ten.data[i] > 0.0f ? a.ten.data[i] : 0.0f;\n"
    "    return out;\n"
    "}\n"
    "static YsVal ys_tensor_sum(YsVal a) {\n"
    "    double acc = 0.0; for (int i = 0; i < a.ten.len; i++) acc += (double)a.ten.data[i];\n"
    "    return ys_float(acc);\n"
    "}\n"
    "static YsVal ys_tensor_softmax(YsVal a) {\n"
    "    YsVal out = ys_tensor_new(ys_int(a.ten.len));\n"
    "    if (a.ten.len == 0) return out;\n"
    "    float mx = a.ten.data[0]; for (int i = 1; i < a.ten.len; i++) if (a.ten.data[i] > mx) mx = a.ten.data[i];\n"
    "    double denom = 0.0;\n"
    "    for (int i = 0; i < a.ten.len; i++) { out.ten.data[i] = expf(a.ten.data[i] - mx); denom += out.ten.data[i]; }\n"
    "    if (denom > 0.0) for (int i = 0; i < a.ten.len; i++) out.ten.data[i] = (float)(out.ten.data[i] / denom);\n"
    "    return out;\n"
    "}\n"
    "static YsVal ys_tensor_matmul(YsVal a, YsVal b, YsVal mv, YsVal kv, YsVal nv) {\n"
    "    int64_t m = ys_as_int(mv), k = ys_as_int(kv), n = ys_as_int(nv);\n"
    "    YsVal out = ys_tensor_new(ys_int(m * n));\n"
    "    for (int64_t i = 0; i < m; i++)\n"
    "        for (int64_t p = 0; p < k; p++) {\n"
    "            float aik = a.ten.data[i * k + p];\n"
    "            for (int64_t j = 0; j < n; j++) out.ten.data[i * n + j] += aik * b.ten.data[p * n + j];\n"
    "        }\n"
    "    return out;\n"
    "}\n\n";

int ys_emit_c(Node *prog, const char *outfile) {
    FILE *out = (outfile && strcmp(outfile, "-") == 0) ? stdout : fopen(outfile, "w");
    if (!out) {
        fprintf(stderr, "ys: cannot open '%s' for C emission\n", outfile ? outfile : "");
        return 1;
    }

    fputs(C_PREAMBLE, out);

    int has_main_fn = 0;
    /* Forward declarations for user functions */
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
    fputc('\n', out);

    /* User function bodies */
    for (int i = 0; i < prog->stmtc; i++) {
        Node *st = prog->stmts[i];
        if (st && st->kind == ND_FN) {
            CScope sc;
            cscope_reset(&sc);
            fprintf(out, "static YsVal ys_fn_%s(", st->name);
            if (st->argc == 0) fputs("void", out);
            for (int a = 0; a < st->argc; a++) {
                if (a > 0) fputs(", ", out);
                fputs("YsVal ", out);
                emit_ident(out, st->field_names[a]);
                cscope_add(&sc, st->field_names[a]);
            }
            fputs(") {\n", out);
            emit_block(out, st->body, &sc, 1);
            fputs("    return ys_nil();\n}\n\n", out);
        }
    }

    /* C entry point */
    fputs("int main(void) {\n", out);
    fputs("    g_arena = megh_arena_create(1024 * 1024);\n", out);
    CScope top;
    cscope_reset(&top);
    for (int i = 0; i < prog->stmtc; i++) {
        emit_stmt(out, prog->stmts[i], &top, 1);
    }
    if (has_main_fn) {
        fputs("    (void)ys_fn_main();\n", out);
    }
    fputs("    megh_arena_destroy(g_arena);\n", out);
    fputs("    return 0;\n}\n", out);

    if (out != stdout) fclose(out);
    return 0;
}
