#include "eval_internal.h"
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

static void json_write_val(YsStrBuf *sb, Val v, int depth) {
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
            json_write_val(sb, v.arr_data[i], depth + 1);
        }
        ys_sb_chr(sb, ']');
    } else if (v.type == YS_STRUCT) {
        ys_sb_chr(sb, '{');
        for (int i = 0; i < v.field_count; i++) {
            if (i > 0) ys_sb_str(sb, ", ");
            json_write_escaped(sb, v.field_names[i]);
            ys_sb_str(sb, ": ");
            json_write_val(sb, v.field_vals[i], depth + 1);
        }
        ys_sb_chr(sb, '}');
    } else if (v.type == YS_MAP) {
        ys_sb_chr(sb, '{');
        for (int i = 0; i < v.map_len; i++) {
            if (i > 0) ys_sb_str(sb, ", ");
            json_write_escaped(sb, v.map_keys[i].type == YS_STR ? v.map_keys[i].sval : "");
            ys_sb_str(sb, ": ");
            json_write_val(sb, v.map_vals[i], depth + 1);
        }
        ys_sb_chr(sb, '}');
    } else {
        ys_sb_str(sb, "null");
    }
}

Val ys_json_builtin(const char *name, Node **args, int argc, Env *env, int *handled) {
    *handled = 1;

    if (strcmp_u(name, "y.json.stringify") == 0) {
        int s = (argc > 1) ? 1 : 0;
        Val v = eval_node(args[s], env);
        if (g_throwing) return make_nil();
        YsStrBuf sb; ys_sb_init(&sb);
        json_write_val(&sb, v, 0);
        Val out = make_str_n(sb.data ? sb.data : "", sb.len);
        ys_sb_free(&sb);
        return out;
    }

    if (strcmp_u(name, "y.json.parse") == 0) {
        int s = (argc > 1) ? 1 : 0;
        Val src_v = eval_node(args[s], env);
        if (g_throwing) return make_nil();
        const char *js = src_v.sval;
        int jp = 0;

        #define JP_SKIP while(js[jp]==' '||js[jp]=='\t'||js[jp]=='\n'||js[jp]=='\r')jp++
        JP_SKIP;

        if (js[jp] == '"') {
            jp++;
            YsStrBuf sb; ys_sb_init(&sb);
            while (js[jp] && js[jp] != '"') {
                if (js[jp] == '\\' && js[jp + 1]) {
                    jp++;
                    if (js[jp] == 'n') ys_sb_chr(&sb, '\n');
                    else if (js[jp] == 't') ys_sb_chr(&sb, '\t');
                    else if (js[jp] == 'r') ys_sb_chr(&sb, '\r');
                    else ys_sb_chr(&sb, js[jp]);
                } else {
                    ys_sb_chr(&sb, js[jp]);
                }
                jp++;
            }
            Val out = make_str_n(sb.data ? sb.data : "", sb.len);
            ys_sb_free(&sb);
            #undef JP_SKIP
            return out;
        }
        if (js[jp] == 't' && js[jp + 1] == 'r' && js[jp + 2] == 'u' && js[jp + 3] == 'e') return make_bool(1);
        if (js[jp] == 'f' && js[jp + 1] == 'a' && js[jp + 2] == 'l' && js[jp + 3] == 's' && js[jp + 4] == 'e') return make_bool(0);
        if (js[jp] == 'n' && js[jp + 1] == 'u' && js[jp + 2] == 'l' && js[jp + 3] == 'l') return make_nil();

        if (js[jp] == '-' || (js[jp] >= '0' && js[jp] <= '9')) {
            int neg = 0; if (js[jp] == '-') { neg = 1; jp++; }
            int64_t iv = 0;
            while (js[jp] >= '0' && js[jp] <= '9') { iv = iv * 10 + (js[jp] - '0'); jp++; }
            if (js[jp] == '.') {
                jp++;
                double fv = (double)iv, div = 1.0;
                while (js[jp] >= '0' && js[jp] <= '9') { fv = fv * 10 + (js[jp] - '0'); div *= 10; jp++; }
                return make_float(neg ? -fv / div : fv / div);
            }
            return make_int(neg ? -iv : iv);
        }

        if (js[jp] == '[') {
            jp++;
            Val result = make_nil(); result.type = YS_ARR;
            result.arr_data = alloc_arr(128); result.arr_len = 0;
            while (js[jp] && js[jp] != ']' && result.arr_len < 127) {
                while (js[jp] == ' ' || js[jp] == '\t' || js[jp] == '\n' || js[jp] == '\r') jp++;
                if (js[jp] == ']') break;
                if (js[jp] == ',') { jp++; continue; }
                Val el = make_nil();
                if (js[jp] == '"') {
                    jp++; static char jab[512]; int jai = 0;
                    while (js[jp] && js[jp] != '"' && jai < 510) jab[jai++] = js[jp++];
                    jab[jai] = 0; if (js[jp] == '"') jp++;
                    el = make_str(jab);
                } else if (js[jp] == '-' || (js[jp] >= '0' && js[jp] <= '9')) {
                    int ng2 = 0; if (js[jp] == '-') { ng2 = 1; jp++; }
                    int64_t n2 = 0;
                    while (js[jp] >= '0' && js[jp] <= '9') { n2 = n2 * 10 + (js[jp] - '0'); jp++; }
                    el = make_int(ng2 ? -n2 : n2);
                } else if (js[jp] == 't') { el = make_bool(1); jp += 4; }
                else if (js[jp] == 'f') { el = make_bool(0); jp += 5; }
                else if (js[jp] == 'n') { jp += 4; }
                else { jp++; continue; }
                result.arr_data[result.arr_len++] = el;
            }
            if (js[jp] == ']') jp++;
            return result;
        }

        if (js[jp] == '{') {
            jp++;
            Val result = make_nil(); result.type = YS_STRUCT;
            result.struct_name[0] = 0; int fc = 0;
            result.field_vals = alloc_fld(32);
            result.field_names = alloc_nm(32);
            while (js[jp] && js[jp] != '}' && fc < 31) {
                while (js[jp] == ' ' || js[jp] == '\t' || js[jp] == '\n' || js[jp] == '\r') jp++;
                if (js[jp] == '}') break;
                if (js[jp] == ',' || js[jp] == ':') { jp++; continue; }
                if (js[jp] != '"') { jp++; continue; }
                jp++; char key[64]; int ki = 0;
                while (js[jp] && js[jp] != '"' && ki < 62) key[ki++] = js[jp++];
                key[ki] = 0; if (js[jp] == '"') jp++;
                while (js[jp] == ' ' || js[jp] == '\t' || js[jp] == '\n' || js[jp] == '\r') jp++;
                if (js[jp] == ':') jp++;
                while (js[jp] == ' ' || js[jp] == '\t' || js[jp] == '\n' || js[jp] == '\r') jp++;
                Val fval_v = make_nil();
                if (js[jp] == '"') {
                    jp++; static char fvb[512]; int fvi = 0;
                    while (js[jp] && js[jp] != '"' && fvi < 510) fvb[fvi++] = js[jp++];
                    fvb[fvi] = 0; if (js[jp] == '"') jp++;
                    fval_v = make_str(fvb);
                } else if (js[jp] == '-' || (js[jp] >= '0' && js[jp] <= '9')) {
                    int fneg = 0; if (js[jp] == '-') { fneg = 1; jp++; }
                    int64_t fn = 0;
                    while (js[jp] >= '0' && js[jp] <= '9') { fn = fn * 10 + (js[jp] - '0'); jp++; }
                    if (js[jp] == '.') {
                        jp++; double ff = (double)fn, fd = 1.0;
                        while (js[jp] >= '0' && js[jp] <= '9') { ff = ff * 10 + (js[jp] - '0'); fd *= 10; jp++; }
                        fval_v = make_float(fneg ? -ff / fd : ff / fd);
                    } else fval_v = make_int(fneg ? -fn : fn);
                } else if (js[jp] == 't') { fval_v = make_bool(1); jp += 4; }
                else if (js[jp] == 'f') { fval_v = make_bool(0); jp += 5; }
                else if (js[jp] == 'n') { jp += 4; }
                else jp++;
                for (int ki2 = 0; ki2 < 31; ki2++) result.field_names[fc][ki2] = key[ki2];
                result.field_names[fc][31] = 0;
                result.field_vals[fc] = fval_v; fc++;
            }
            result.field_count = fc;
            return result;
        }
        return make_nil();
    }

    *handled = 0;
    return make_nil();
}
