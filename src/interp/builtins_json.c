#define MEGH_IMPLEMENTATION
#include "megh.h"
#include "eval_internal.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

void ys_sb_init(YsStrBuf *sb) {
    sb->cap = 256;
    sb->len = 0;
    sb->data = (char *)malloc((size_t)sb->cap);
    if (sb->data) sb->data[0] = 0;
    else sb->cap = 0;
}

void ys_sb_grow(YsStrBuf *sb, int need) {
    if (need <= sb->cap || !sb->data) return;
    int nc = sb->cap;
    while (nc < need) {
        if (nc > (1 << 29)) return;
        nc *= 2;
    }
    char *nb = (char *)realloc(sb->data, (size_t)nc);
    if (nb) { sb->data = nb; sb->cap = nc; }
}

void ys_sb_chr(YsStrBuf *sb, char c) {
    ys_sb_grow(sb, sb->len + 2);
    if (sb->data && sb->len + 1 < sb->cap) {
        sb->data[sb->len++] = c;
        sb->data[sb->len] = 0;
    }
}

void ys_sb_str(YsStrBuf *sb, const char *p) {
    if (!p) return;
    int n = (int)strlen(p);
    ys_sb_grow(sb, sb->len + n + 1);
    if (sb->data && sb->len + n < sb->cap) {
        memcpy(sb->data + sb->len, p, (size_t)n);
        sb->len += n;
        sb->data[sb->len] = 0;
    }
}

void ys_sb_free(YsStrBuf *sb) {
    free(sb->data);
    sb->data = NULL; sb->len = 0; sb->cap = 0;
}

static void json_write_escaped(YsStrBuf *sb, const char *s) {
    ys_sb_chr(sb, '"');
    if (s) {
        for (int i = 0; s[i]; i++) {
            unsigned char c = (unsigned char)s[i];
            if (c == '"') ys_sb_str(sb, "\\\"");
            else if (c == '\\') ys_sb_str(sb, "\\\\");
            else if (c == '\n') ys_sb_str(sb, "\\n");
            else if (c == '\t') ys_sb_str(sb, "\\t");
            else if (c == '\r') ys_sb_str(sb, "\\r");
            else ys_sb_chr(sb, (char)c);
        }
    }
    ys_sb_chr(sb, '"');
}

static void ys_json_write_val(YsStrBuf *sb, Val v, int depth) {
    if (depth > 64) { ys_sb_str(sb, "null"); return; }
    if (v.type == YS_STR) {
        json_write_escaped(sb, v.sval);
    } else if (v.type == YS_INT) {
        char tmp[32]; snprintf(tmp, sizeof(tmp), "%lld", (long long)v.ival);
        ys_sb_str(sb, tmp);
    } else if (v.type == YS_FLOAT) {
        char tmp[32]; snprintf(tmp, sizeof(tmp), "%g", v.fval);
        ys_sb_str(sb, tmp);
    } else if (v.type == YS_BOOL) {
        ys_sb_str(sb, v.bval ? "true" : "false");
    } else if (v.type == YS_ARR) {
        ys_sb_chr(sb, '[');
        for (int i = 0; i < v.arr_len; i++) {
            if (i > 0) ys_sb_str(sb, ", ");
            ys_json_write_val(sb, v.arr_data[i], depth + 1);
        }
        ys_sb_chr(sb, ']');
    } else if (v.type == YS_STRUCT) {
        ys_sb_chr(sb, '{');
        for (int i = 0; i < v.field_count; i++) {
            if (i > 0) ys_sb_str(sb, ", ");
            json_write_escaped(sb, v.field_names[i]);
            ys_sb_str(sb, ": ");
            ys_json_write_val(sb, v.field_vals[i], depth + 1);
        }
        ys_sb_chr(sb, '}');
    } else if (v.type == YS_MAP) {
        ys_sb_chr(sb, '{');
        for (int i = 0; i < v.map_len; i++) {
            if (i > 0) ys_sb_str(sb, ", ");
            json_write_escaped(sb, v.map_keys[i].type == YS_STR ? v.map_keys[i].sval : "");
            ys_sb_str(sb, ": ");
            ys_json_write_val(sb, v.map_vals[i], depth + 1);
        }
        ys_sb_chr(sb, '}');
    } else {
        ys_sb_str(sb, "null");
    }
}

static Val megh_json_to_ys(const MeghJsonVal *v, int depth) {
    if (!v || depth > 128) return make_nil();
    switch (v->type) {
        case MEGH_JSON_NULL:
            return make_nil();
        case MEGH_JSON_BOOL:
            return make_bool(v->as.boolean ? 1 : 0);
        case MEGH_JSON_NUMBER: {
            double d = v->as.number;
            if (isfinite(d) && floor(d) == d && fabs(d) <= 9.0e15) {
                return make_int((int64_t)d);
            }
            return make_float(d);
        }
        case MEGH_JSON_STRING:
            return make_str_n((const char *)v->as.str.data, (int)v->as.str.len);
        case MEGH_JSON_ARRAY: {
            size_t n = megh_vec_len(v->as.arr);
            int cap = (n > 0) ? (int)n : 1;
            Val r = make_nil();
            r.type = YS_ARR;
            r.arr_data = alloc_arr(cap);
            r.arr_len = (int)n;
            r.arr_cap = cap;
            for (size_t i = 0; i < n; i++) {
                r.arr_data[i] = megh_json_to_ys(v->as.arr[i], depth + 1);
            }
            return r;
        }
        case MEGH_JSON_OBJECT: {
            size_t n = megh_vec_len(v->as.obj);
            int fc = (int)n;
            Val r = make_nil();
            r.type = YS_STRUCT;
            r.struct_name[0] = 0;
            r.field_count = fc;
            if (fc > 0) {
                r.field_vals = alloc_fld(fc);
                r.field_names = alloc_nm(fc);
                for (int i = 0; i < fc; i++) {
                    MeghStr8 k = v->as.obj[i].key;
                    size_t kl = k.len < 31 ? k.len : 31;
                    if (k.data && kl > 0) memcpy(r.field_names[i], k.data, kl);
                    r.field_names[i][kl] = 0;
                    r.field_vals[i] = megh_json_to_ys(v->as.obj[i].val, depth + 1);
                }
            }
            return r;
        }
        default:
            return make_nil();
    }
}

Val ys_json_builtin(const char *name, Node **args, int argc, Env *env, int *handled) {
    *handled = 1;

    if (strcmp_u(name, "y.json.stringify") == 0) {
        int s = (argc > 1) ? 1 : 0;
        Val v = eval_node(args[s], env);
        if (g_throwing) return make_nil();
        YsStrBuf sb; ys_sb_init(&sb);
        ys_json_write_val(&sb, v, 0);
        Val out = make_str_n(sb.data ? sb.data : "", sb.len);
        ys_sb_free(&sb);
        return out;
    }

    if (strcmp_u(name, "y.json.parse") == 0) {
        int s = (argc > 1) ? 1 : 0;
        Val src_v = eval_node(args[s], env);
        if (g_throwing) return make_nil();
        if (src_v.type != YS_STR) return make_nil();
        MeghArena *arena = megh_arena_create(16 * 1024);
        if (!arena) return ys_throw_msg("y.json.parse: out of memory");
        MeghStr8 input = {(const uint8_t *)src_v.sval, (size_t)src_v.slen};
        bool ok = false;
        MeghJsonVal *parsed = megh_json_parse(arena, input, &ok);
        Val res = (ok && parsed) ? megh_json_to_ys(parsed, 0) : make_nil();
        megh_arena_destroy(arena);
        return res;
    }

    *handled = 0;
    return make_nil();
}
