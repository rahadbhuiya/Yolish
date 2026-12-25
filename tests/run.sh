#!/bin/sh
# Yolish regression suite.
#   tests/cases/NAME.y    program
#   tests/cases/NAME.out  expected stdout (exact)
# Optional header comments at the top of NAME.y:
#   -- tiers: interp vm     which execution tiers to run (default: both)
#   -- flags: --sandbox     extra command-line flags
#   -- rc: 2                expected exit status (default 0)
# Usage:  sh tests/run.sh            (uses ./ys)
#         YS=./ys_debug sh tests/run.sh   (sanitizer build)
YS=${YS:-./ys}
DIR=$(dirname "$0")/cases
TMP=$(mktemp -d)
trap 'rm -rf "$TMP"' EXIT
pass=0; fail=0

check() {  # name tier expected_rc expected_out_file cmd...
    name=$1; tier=$2; want_rc=$3; want_out=$4; shift 4
    [ -f "$want_out" ] || want_out=/dev/null   # a missing .out means "no stdout" (empty files do not survive patches)
    timeout 120 "$@" >"$TMP/out" 2>"$TMP/err" </dev/null
    got_rc=$?
    if [ "$got_rc" != "$want_rc" ]; then
        echo "FAIL  $name [$tier]: exit status $got_rc, expected $want_rc"; sed 's/^/      stderr: /' "$TMP/err" | head -5
        fail=$((fail+1)); return
    fi
    if ! cmp -s "$TMP/out" "$want_out"; then
        echo "FAIL  $name [$tier]: stdout differs"; diff "$want_out" "$TMP/out" | head -8 | sed 's/^/      /'
        fail=$((fail+1)); return
    fi
    if grep -qE "ERROR: AddressSanitizer|runtime error:|ERROR: LeakSanitizer" "$TMP/err"; then
        echo "FAIL  $name [$tier]: sanitizer report"; grep -m3 -E "AddressSanitizer|runtime error|LeakSanitizer" "$TMP/err" | sed 's/^/      /'
        fail=$((fail+1)); return
    fi
    pass=$((pass+1))
}

for f in "$DIR"/*.y; do
    name=$(basename "$f" .y)
    tiers=$(sed -n 's/^-- tiers: *//p' "$f" | head -1); [ -z "$tiers" ] && tiers="interp vm"
    flags=$(sed -n 's/^-- flags: *//p' "$f" | head -1)
    rc=$(sed -n 's/^-- rc: *//p' "$f" | head -1);       [ -z "$rc" ] && rc=0
    for tier in $tiers; do
        if [ "$tier" = vm ]; then check "$name" vm "$rc" "${f%.y}.out" $YS $flags vm "$f"
        else                      check "$name" interp "$rc" "${f%.y}.out" $YS $flags "$f"; fi
    done
done

# --- sources larger than 1 MiB used to be truncated silently
{ echo 'y.println("big-ok")'; awk 'BEGIN{for(i=0;i<40000;i++) print "-- padding padding padding padding"}'; echo 'y.println("big-end")'; } >"$TMP/big.y"
printf 'big-ok\nbig-end\n' >"$TMP/big.out"
[ "$(wc -c <"$TMP/big.y")" -gt 1048576 ] || { echo "FAIL  test setup: big.y is not > 1 MiB"; exit 1; }
check big_source interp 0 "$TMP/big.out" $YS "$TMP/big.y"
check big_source vm     0 "$TMP/big.out" $YS vm "$TMP/big.y"

# --- an array literal with > 1024 elements used to hang the parser (and overflow its pool)
{ printf 'let a = ['; awk 'BEGIN{for(i=0;i<1500;i++) printf "%d,", i}'; printf '0]\ny.println(y.len(a))\n'; } >"$TMP/biglit.y"
: >"$TMP/empty0.out"
check array_literal_limit interp 2 "$TMP/empty0.out" $YS "$TMP/biglit.y"
printf '1001\n' >"$TMP/lit1000.out"
{ printf 'let a = ['; awk 'BEGIN{for(i=0;i<1000;i++) printf "%d,", i}'; printf '0]\ny.println(y.len(a))\n'; } >"$TMP/lit1000.y"
check array_literal_1000 interp 0 "$TMP/lit1000.out" $YS "$TMP/lit1000.y"

# --- `ys check` must fail on a syntax error and pass on a clean file
: >"$TMP/empty.out"
check check_syntax_error check 1 "$TMP/empty.out" $YS check "$DIR/parse_error.y"
printf 'y.println(1)\n' >"$TMP/ok.y"
printf 'No issues found.\n' >"$TMP/ok.out"
check check_clean_file   check 0 "$TMP/ok.out" $YS check "$TMP/ok.y"

# --- C11 + megh.h backend (`ys -c --backend c`)
cat >"$TMP/c_mod.y" <<'EOF'
fn mod_mul(a, b) {
    return a * b
}
EOF
cat >"$TMP/c_prog.y" <<'EOF'
import "c_mod.y"
y.println(mod_mul(6, 7))
let base_cap = 100
let add_cap = fn(x) { return base_cap + x }
y.println(add_cap(23))
struct Point { x, y }
fn fib(n) {
    if n <= 1 { return n }
    return fib(n - 1) + fib(n - 2)
}
let t1 = y.tensor.from_array([1.0, 2.0, -3.0, 4.0])
let r = y.tensor.relu(t1)
y.println(fib(10))
y.println(y.tensor.sum(r))
let m1 = y.tensor.from_array([1.0, 2.0, 3.0, 4.0])
let m2 = y.tensor.from_array([5.0, 6.0, 7.0, 8.0])
let prod = y.tensor.matmul(m1, m2, 2, 2, 2)
y.println(y.tensor.get(prod, 3))

let p = Point { x: 10, y: 20 }
p.x = p.x + 5
y.println(p.x + p.y)

let b = y.buf.from_str("megh")
y.buf.set(b, 0, 77)
y.println(y.buf.to_str(b))

let mp = y.map.new()
y.map.set(mp, "k", 42)
y.println(y.map.get(mp, "k"))
y.println(y.map.has(mp, "k"))

try {
    let z = 10 / 0
    y.println(z)
} catch (err) {
    y.println(err)
}
try {
    throw "boom"
} catch (e2) {
    y.println(e2)
}

@link("m")
extern fn cos(x: float) -> float
extern fn strlen(s: str) -> usize
y.println(cos(0.0))
y.println(strlen("yolish-ffi"))

enum Color { Red, Green, Blue }
y.println(Color.Green)

let m = match 3 {
    1 => 10,
    2..5 if true => 20,
    _ => 30
}
y.println(m)

struct Vec2 { x, y }
impl Vec2 {
    fn add_y(self, d) {
        return self.y + d
    }
}
let v2 = Vec2 { x: 2, y: 5 }
y.println(v2.add_y(3))

let inc = fn(x) { return x + 1 }
y.println(inc(9))

let fpath = "/tmp/ys_c11_fs_test.txt"
y.fs.write(fpath, "hello")
y.fs.append(fpath, "-fs")
y.println(y.fs.exists(fpath))
y.println(y.fs.read(fpath))
y.println(y.fs.delete(fpath))

y.println(y.str(99))
y.println(y.int("123") + 1)
y.println(y.math.sqrt(16.0))
y.println(y.string.contains("yolish-c11", "c11"))
y.println(y.string.trim("  ok  "))
let j = y.json.parse(`{"user":{"name":"rahad","score":42}}`)
y.println(j.user.name)
y.println(j.user.score)
y.println(y.json.stringify([1, "two", true]))
var arr = [10, 20]
arr = y.array.push(arr, 30)
arr = y.array.push(arr, 40)
arr = y.array.pop(arr)
let sl = y.array.slice(arr, 1, 3)
y.println(y.array.join(sl, "-"))
let who = "yolish"
y.println("hi {who} #{1 + 2}")
EOF
printf '42\n123\n55\n7.0\n50.0\n35\nMegh\n42\ntrue\ndivision by zero\nboom\n1.0\n10\n1\n20\n8\n10\ntrue\nhello-fs\ntrue\n99\n124\n4.0\ntrue\nok\nrahad\n42\n[1, "two", true]\n20-30\nhi yolish #3\n' >"$TMP/c_prog.out"
if $YS -c --backend c "$TMP/c_prog.y" -o "$TMP/c_prog_bin" >"$TMP/cerr" 2>&1; then
    check c11_megh_backend c11 0 "$TMP/c_prog.out" "$TMP/c_prog_bin"
else
    echo "FAIL  c11_megh_backend [compile]: failed"; cat "$TMP/cerr" | head -8 | sed 's/^/      /'
    fail=$((fail+1))
fi

if $YS check "$TMP/c_prog.y" >"$TMP/chk_out" 2>&1; then
    pass=$((pass+1))
else
    echo "FAIL  checker_valid [check]: unexpected issues"; cat "$TMP/chk_out" | head -8 | sed 's/^/      /'
    fail=$((fail+1))
fi

printf 'fn f(a, b) { return a + b }\nf(1)\n' >"$TMP/bad_arity.y"
if ! $YS check "$TMP/bad_arity.y" >/dev/null 2>&1; then
    pass=$((pass+1))
else
    echo "FAIL  checker_arity [check]: expected arity error"
    fail=$((fail+1))
fi

# --- direct x86-64 native compiler (`ys -c`) on Linux
if [ "$(uname -s)" = "Linux" ]; then
    cat >"$TMP/native_x64.y" <<'EOF'
fn fib(n) {
    if n <= 1 { return n }
    return fib(n - 1) + fib(n - 2)
}
var s = 0
var i = 1
while i <= 5 {
    s = s + i
    i = i + 1
}
y.println(fib(10))
y.println(s)
EOF
    printf '55\n15\n' >"$TMP/native_x64.out"
    if $YS -c "$TMP/native_x64.y" -o "$TMP/native_x64_bin" >"$TMP/nerr" 2>&1; then
        check native_x64_backend native 0 "$TMP/native_x64.out" "$TMP/native_x64_bin"
    else
        echo "FAIL  native_x64_backend [compile]: failed"; cat "$TMP/nerr" | head -8 | sed 's/^/      /'
        fail=$((fail+1))
    fi
fi

# --- `ys test` runner and `ys fmt` formatter
cat >"$TMP/runner_test.y" <<'EOF'
fn test_math() {
    assert_eq(2 + 3, 5)
}
EOF
if $YS test "$TMP/runner_test.y" >/dev/null 2>&1; then
    pass=$((pass+1))
else
    echo "FAIL  ys_test_runner [test]: failed"
    fail=$((fail+1))
fi

printf 'fn main(){y.println(7)}\n' >"$TMP/fmt_test.y"
printf '7\n' >"$TMP/fmt_test.out"
if $YS fmt "$TMP/fmt_test.y" >/dev/null 2>&1; then
    check ys_fmt_run interp 0 "$TMP/fmt_test.out" $YS "$TMP/fmt_test.y"
else
    echo "FAIL  ys_fmt [fmt]: failed"
    fail=$((fail+1))
fi

# --- process.spawn rejects shell metacharacters (injection hardening)
cat >"$TMP/spawn_inj.y" <<'EOF'
try {
    y.println(process.spawn("echo ok; echo pwned"))
} catch (e) {
    y.println("blocked")
}
EOF
printf 'blocked\n' >"$TMP/spawn_inj.out"
check spawn_no_shell_inject interp 0 "$TMP/spawn_inj.out" $YS "$TMP/spawn_inj.y"

# --- ys.toml project workflow (`ys init` / `ys build` / `ys run`)
YS_ABS=$(cd "$(dirname "$YS")" && pwd)/$(basename "$YS")
mkdir -p "$TMP/proj"
(
    cd "$TMP/proj" &&
    "$YS_ABS" init demo_app >/dev/null 2>&1 &&
    "$YS_ABS" run >"$TMP/proj_run.out" 2>"$TMP/proj_err" &&
    "$YS_ABS" build >"$TMP/proj_bld.out" 2>>"$TMP/proj_err" &&
    ./demo_app >"$TMP/proj_bin.out" 2>>"$TMP/proj_err"
)
if [ -f "$TMP/proj/ys.toml" ] && grep -q "Hello from demo_app!" "$TMP/proj_run.out" && grep -q "Hello from demo_app!" "$TMP/proj_bin.out"; then
    pass=$((pass+1))
else
    echo "FAIL  ys_toml_project [init/run/build]: failed"
    cat "$TMP/proj_err" | head -5 | sed 's/^/      /'
    fail=$((fail+1))
fi

# --- C11 backend networking (`y.net.listen` / `connect` / `send` / `recv` / `close`)
cat >"$TMP/c_net.y" <<'EOF'
let s = y.net.listen("127.0.0.1", 0)
y.println(s > 0)
y.net.close(s)
let bad = y.http.get("https://invalid.local")
y.println(bad.status)
EOF
printf 'true\n0\n' >"$TMP/c_net.out"
if $YS -c --backend c "$TMP/c_net.y" -o "$TMP/c_net_bin" >"$TMP/cnerr" 2>&1; then
    check c11_net_backend c11 0 "$TMP/c_net.out" "$TMP/c_net_bin"
else
    echo "FAIL  c11_net_backend [compile]: failed"; cat "$TMP/cnerr" | head -8 | sed 's/^/      /'
    fail=$((fail+1))
fi

echo "$pass passed, $fail failed"
[ "$fail" -eq 0 ]
