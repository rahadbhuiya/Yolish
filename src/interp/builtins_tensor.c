#include "eval_internal.h"
#include <math.h>
#include <string.h>

Val ys_tensor_buf_builtin(const char *name, Node **args, int argc, Env *env, int *handled) {
    *handled = 1;

    if (strcmp_u(name, "y.buf.new") == 0) {
        int s = (argc > 1) ? 1 : 0;
        Val lv = eval_node(args[s], env);
        if (g_throwing) return make_nil();
        int64_t n = val_int(lv);
        if (n < 0 || n > YS_MAX_STR_BYTES) return ys_throw_msg("y.buf.new: size out of range");
        return make_buf((int)n);
    }
    if (strcmp_u(name, "y.buf.len") == 0) {
        int s = (argc > 1) ? 1 : 0;
        Val bv = eval_node(args[s], env);
        if (g_throwing) return make_nil();
        if (bv.type != YS_BUF) return ys_throw_msg("y.buf.len: expected buffer");
        return make_int(bv.buf_len);
    }
    if (strcmp_u(name, "y.buf.get") == 0) {
        int s = (argc > 2) ? 1 : 0;
        Val bv = eval_node(args[s], env);
        Val iv = (argc > s + 1) ? eval_node(args[s + 1], env) : make_int(-1);
        if (g_throwing) return make_nil();
        if (bv.type != YS_BUF) return ys_throw_msg("y.buf.get: expected buffer");
        int64_t idx = val_int(iv);
        if (!bv.buf_data || idx < 0 || idx >= bv.buf_len) return ys_throw_msg("y.buf.get: index out of range");
        return make_int(bv.buf_data[idx]);
    }
    if (strcmp_u(name, "y.buf.set") == 0) {
        int s = (argc > 3) ? 1 : 0;
        Val bv = eval_node(args[s], env);
        Val iv = (argc > s + 1) ? eval_node(args[s + 1], env) : make_int(-1);
        Val vv = (argc > s + 2) ? eval_node(args[s + 2], env) : make_int(0);
        if (g_throwing) return make_nil();
        if (bv.type != YS_BUF) return ys_throw_msg("y.buf.set: expected buffer");
        int64_t idx = val_int(iv);
        if (!bv.buf_data || idx < 0 || idx >= bv.buf_len) return ys_throw_msg("y.buf.set: index out of range");
        bv.buf_data[idx] = (uint8_t)(val_int(vv) & 0xFF);
        return make_nil();
    }
    if (strcmp_u(name, "y.buf.from_str") == 0) {
        int s = (argc > 1) ? 1 : 0;
        Val sv = eval_node(args[s], env);
        if (g_throwing) return make_nil();
        if (sv.type != YS_STR) return ys_throw_msg("y.buf.from_str: expected string");
        Val b = make_buf(sv.slen);
        if (g_throwing) return make_nil();
        if (sv.slen > 0 && b.buf_data) memcpy(b.buf_data, sv.sval, (size_t)sv.slen);
        return b;
    }
    if (strcmp_u(name, "y.buf.to_str") == 0) {
        int s = (argc > 1) ? 1 : 0;
        Val bv = eval_node(args[s], env);
        if (g_throwing) return make_nil();
        if (bv.type != YS_BUF) return ys_throw_msg("y.buf.to_str: expected buffer");
        return make_str_n((const char *)bv.buf_data, bv.buf_len);
    }

    if (strcmp_u(name, "y.tensor.new") == 0) {
        int s = (argc > 1) ? 1 : 0;
        Val lv = eval_node(args[s], env);
        if (g_throwing) return make_nil();
        int64_t n = val_int(lv);
        if (n < 0 || n * (int64_t)sizeof(float) > YS_MAX_STR_BYTES)
            return ys_throw_msg("y.tensor.new: size out of range");
        return make_tensor((int)n);
    }
    if (strcmp_u(name, "y.tensor.from_array") == 0) {
        int s = (argc > 1) ? 1 : 0;
        Val av = eval_node(args[s], env);
        if (g_throwing) return make_nil();
        if (av.type != YS_ARR) return ys_throw_msg("y.tensor.from_array: expected array");
        Val t = make_tensor(av.arr_len);
        if (g_throwing) return make_nil();
        for (int i = 0; i < av.arr_len; i++) t.ten_data[i] = (float)val_float(av.arr_data[i]);
        return t;
    }
    if (strcmp_u(name, "y.tensor.len") == 0) {
        int s = (argc > 1) ? 1 : 0;
        Val tv = eval_node(args[s], env);
        if (g_throwing) return make_nil();
        if (tv.type != YS_TENSOR) return ys_throw_msg("y.tensor.len: expected tensor");
        return make_int(tv.ten_len);
    }
    if (strcmp_u(name, "y.tensor.get") == 0) {
        int s = (argc > 2) ? 1 : 0;
        Val tv = eval_node(args[s], env);
        Val iv = (argc > s + 1) ? eval_node(args[s + 1], env) : make_int(-1);
        if (g_throwing) return make_nil();
        if (tv.type != YS_TENSOR) return ys_throw_msg("y.tensor.get: expected tensor");
        int64_t idx = val_int(iv);
        if (!tv.ten_data || idx < 0 || idx >= tv.ten_len) return ys_throw_msg("y.tensor.get: index out of range");
        return make_float((double)tv.ten_data[idx]);
    }
    if (strcmp_u(name, "y.tensor.set") == 0) {
        int s = (argc > 3) ? 1 : 0;
        Val tv = eval_node(args[s], env);
        Val iv = (argc > s + 1) ? eval_node(args[s + 1], env) : make_int(-1);
        Val vv = (argc > s + 2) ? eval_node(args[s + 2], env) : make_float(0.0);
        if (g_throwing) return make_nil();
        if (tv.type != YS_TENSOR) return ys_throw_msg("y.tensor.set: expected tensor");
        int64_t idx = val_int(iv);
        if (!tv.ten_data || idx < 0 || idx >= tv.ten_len) return ys_throw_msg("y.tensor.set: index out of range");
        tv.ten_data[idx] = (float)val_float(vv);
        return make_nil();
    }
    if (strcmp_u(name, "y.tensor.dot") == 0) {
        int s = (argc > 2) ? 1 : 0;
        Val a = eval_node(args[s], env);
        Val b = (argc > s + 1) ? eval_node(args[s + 1], env) : make_nil();
        if (g_throwing) return make_nil();
        if (a.type != YS_TENSOR || b.type != YS_TENSOR) return ys_throw_msg("y.tensor.dot: expected tensors");
        if (a.ten_len != b.ten_len) return ys_throw_msg("y.tensor.dot: length mismatch");
        double acc = 0.0;
        for (int i = 0; i < a.ten_len; i++) acc += (double)a.ten_data[i] * (double)b.ten_data[i];
        return make_float(acc);
    }
    if (strcmp_u(name, "y.tensor.add") == 0) {
        int s = (argc > 2) ? 1 : 0;
        Val a = eval_node(args[s], env);
        Val b = (argc > s + 1) ? eval_node(args[s + 1], env) : make_nil();
        if (g_throwing) return make_nil();
        if (a.type != YS_TENSOR || b.type != YS_TENSOR) return ys_throw_msg("y.tensor.add: expected tensors");
        if (a.ten_len != b.ten_len) return ys_throw_msg("y.tensor.add: length mismatch");
        Val out = make_tensor(a.ten_len);
        if (g_throwing) return make_nil();
        for (int i = 0; i < a.ten_len; i++) out.ten_data[i] = a.ten_data[i] + b.ten_data[i];
        return out;
    }
    if (strcmp_u(name, "y.tensor.scale") == 0) {
        int s = (argc > 2) ? 1 : 0;
        Val a = eval_node(args[s], env);
        Val sv = (argc > s + 1) ? eval_node(args[s + 1], env) : make_float(1.0);
        if (g_throwing) return make_nil();
        if (a.type != YS_TENSOR) return ys_throw_msg("y.tensor.scale: expected tensor");
        float sc = (float)val_float(sv);
        Val out = make_tensor(a.ten_len);
        if (g_throwing) return make_nil();
        for (int i = 0; i < a.ten_len; i++) out.ten_data[i] = a.ten_data[i] * sc;
        return out;
    }
    if (strcmp_u(name, "y.tensor.relu") == 0) {
        int s = (argc > 1) ? 1 : 0;
        Val a = eval_node(args[s], env);
        if (g_throwing) return make_nil();
        if (a.type != YS_TENSOR) return ys_throw_msg("y.tensor.relu: expected tensor");
        Val out = make_tensor(a.ten_len);
        if (g_throwing) return make_nil();
        for (int i = 0; i < a.ten_len; i++) {
            float v = a.ten_data[i];
            out.ten_data[i] = (v > 0.0f) ? v : 0.0f;
        }
        return out;
    }
    if (strcmp_u(name, "y.tensor.sum") == 0) {
        int s = (argc > 1) ? 1 : 0;
        Val a = eval_node(args[s], env);
        if (g_throwing) return make_nil();
        if (a.type != YS_TENSOR) return ys_throw_msg("y.tensor.sum: expected tensor");
        double acc = 0.0;
        for (int i = 0; i < a.ten_len; i++) acc += (double)a.ten_data[i];
        return make_float(acc);
    }
    if (strcmp_u(name, "y.tensor.softmax") == 0) {
        int s = (argc > 1) ? 1 : 0;
        Val a = eval_node(args[s], env);
        if (g_throwing) return make_nil();
        if (a.type != YS_TENSOR) return ys_throw_msg("y.tensor.softmax: expected tensor");
        Val out = make_tensor(a.ten_len);
        if (g_throwing || a.ten_len == 0) return out;
        float mx = a.ten_data[0];
        for (int i = 1; i < a.ten_len; i++) if (a.ten_data[i] > mx) mx = a.ten_data[i];
        double denom = 0.0;
        for (int i = 0; i < a.ten_len; i++) {
            float e = expf(a.ten_data[i] - mx);
            out.ten_data[i] = e;
            denom += (double)e;
        }
        if (denom > 0.0) {
            for (int i = 0; i < a.ten_len; i++) out.ten_data[i] = (float)((double)out.ten_data[i] / denom);
        }
        return out;
    }
    if (strcmp_u(name, "y.tensor.matmul") == 0) {
        int s = (argc > 5) ? 1 : 0;
        Val a = eval_node(args[s], env);
        Val b = (argc > s + 1) ? eval_node(args[s + 1], env) : make_nil();
        int64_t m = (argc > s + 2) ? val_int(eval_node(args[s + 2], env)) : 0;
        int64_t k = (argc > s + 3) ? val_int(eval_node(args[s + 3], env)) : 0;
        int64_t n = (argc > s + 4) ? val_int(eval_node(args[s + 4], env)) : 0;
        if (g_throwing) return make_nil();
        if (a.type != YS_TENSOR || b.type != YS_TENSOR) return ys_throw_msg("y.tensor.matmul: expected tensors");
        if (m <= 0 || k <= 0 || n <= 0 || m * k != a.ten_len || k * n != b.ten_len)
            return ys_throw_msg("y.tensor.matmul: dimension mismatch");
        if (m * n * (int64_t)sizeof(float) > YS_MAX_STR_BYTES)
            return ys_throw_msg("y.tensor.matmul: output too large");
        Val out = make_tensor((int)(m * n));
        if (g_throwing) return make_nil();
        for (int64_t i = 0; i < m; i++) {
            for (int64_t p = 0; p < k; p++) {
                float aik = a.ten_data[i * k + p];
                for (int64_t j = 0; j < n; j++) {
                    out.ten_data[i * n + j] += aik * b.ten_data[p * n + j];
                }
            }
        }
        return out;
    }

    *handled = 0;
    return make_nil();
}
