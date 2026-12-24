# Compiler, VM, Capabilities & Limitations

## 17. Capability System

Every resource access in Yolish requires an explicit capability token. You cannot accidentally open, read, or write a file without declaring intent.

### Permission flags

| Value | Meaning |
|-------|---------|
| `1` | Read (`CAP_READ`) |
| `2` | Write (`CAP_WRITE`) |
| `3` | Read + Write |
| `4` | Execute (`CAP_EXEC`) |

### Functions

| Function | Description |
|----------|-------------|
| `cap.open(path, perm)` | Open resource, returns capability token |
| `cap.read(cap)` | Read from capability (requires CAP_READ) |
| `cap.write(cap, data)` | Write to capability (requires CAP_WRITE) |
| `cap.close(cap)` | Close and revoke the capability |
| `cap.perm(cap)` | Returns current permission flags |

### Example

```yolish
fn main() {
    let r = cap.open("/input.txt", 1)
    let data = cap.read(r)
    y.print(data)
    cap.close(r)

    let w = cap.open("/log.txt", 2)
    cap.write(w, "Log entry\n")
    cap.close(w)
}
```

### Safe copy pattern

```yolish
fn copy_file(src, dst) {
    let r = cap.open(src, 1)
    let w = cap.open(dst, 2)
    cap.write(w, cap.read(r))
    cap.close(r)
    cap.close(w)
}
```

### Capability annotations

```yolish
@cap(net.read, fs.write)
fn fetch_and_save(url, path) {
    -- only runs if the current program holds BOTH capabilities;
    -- otherwise this throws before the body runs at all (catchable
    -- with try/catch — see below)
}
```

### Granting capabilities

On Exploidus OS, the kernel grants (and can revoke) capabilities — see
"Why this matters" below. Outside that kernel, on an ordinary
development machine, something has to grant a capability before any
`@cap`-gated function can use it:

```yolish
y.grant("fs.write")     -- now fs.write is available for the rest of
                         -- this program's run
```

Nothing is granted by default — a `@cap`-gated function called with no
matching grant throws:

```yolish
try {
    fetch_and_save("http://example.com", "out.txt")
} catch(e) {
    y.println(e)   -- "capability denied: fn 'fetch_and_save' requires
                    --  'net.read,fs.write' (not granted)"
}
```

### Runtime capability check

```yolish
let caps = y.capabilities()
if y.has_cap(caps, "fs.read") {
    -- safe to read files
}
```

### Why this matters

In C or Python, any code can open any file. In Yolish, capabilities are typed values: they can be passed, stored, and inspected. On Exploidus OS, the kernel validates the capability before granting access. When a capability goes out of scope, it is automatically revoked.

---

## 19. Annotations

Annotations attach metadata to functions. Declared on the line immediately before `fn`.

### Syntax

```yolish
@annotation_name("argument")
fn function_name(params) { ... }
```

### @intent

Signals resource intent to the Exploidus OS scheduler. Emitted to `stderr` once per outermost call; recursive calls do not repeat it.

```yolish
@intent("io")
fn read_config(path) {
    let f = cap.open(path, 1)
    let data = cap.read(f)
    cap.close(f)
    return data
}

@intent("compute")
fn fibonacci(n) {
    if n <= 1 { return n }
    return fibonacci(n-1) + fibonacci(n-2)
}
```

Common intent values:

| Value | Meaning |
|-------|---------|
| `"io"` | File or device access |
| `"compute"` | CPU-intensive work |
| `"network"` | Network access |
| `"memory"` | Large allocation |

Scheduler output (stderr):
```
[scheduler] intent=compute fn=fibonacci
```

### @audit

Logs every call: tag, function name, and argument count. Output goes to `stderr`.

```yolish
@audit("auth")
fn login(user, pass) {
    if user == "admin" && pass == "1234" { return true }
    return false
}

@audit("write")
fn save_log(msg) {
    let f = cap.open("/var/log/app.log", 2)
    cap.write(f, msg)
    cap.close(f)
}
```

Audit output (stderr):
```
[audit] tag=auth fn=login args=2
[audit] tag=write fn=save_log args=1
```

### Separating output from logs

```bash
ys program.y                           -- both in terminal
ys program.y 2>/dev/null               -- program output only
ys program.y 2>audit.log               -- save audit log
ys program.y >out.txt 2>audit.log      -- save both separately
```

### Notes

- Annotation must be on the line directly before `fn`.
- Only one annotation per function.
- Both `@intent` and `@audit` accept an optional string argument.
- On Exploidus OS, `@intent` integrates with the kernel scheduler directly.

---

## 26. Native Compiler

Compile Yolish source to a standalone native binary; no interpreter needed at runtime.

```bash
ys -c program.y                      -- compile for current OS
ys -c program.y -o myprogram         -- custom output name
ys -c program.y --target linux       -- Linux ELF64
ys -c program.y --target windows     -- Windows PE32+
ys -c program.y --target macos       -- macOS Mach-O
```

### Currently supported in native compiler

| Feature | Native |
|---------|--------|
| Integer arithmetic (`+` `-` `*` `/` `%`) | Yes |
| Comparisons (`<` `<=` `>` `>=` `==` `!=`) | Yes |
| `if` / `else` | Yes |
| `while` loop + `break` / `continue` | Yes |
| `for i in lo..hi` | Yes |
| Functions + recursion | Yes |
| `y.print` / `y.println` (int + string) | Yes |
| Local variables | Yes |
| String literals | Yes |
| Float, arrays, structs | [ ] v1.1 |
| File I/O | [ ] v1.2 |

### Binary output formats

| Target | Format | Notes |
|--------|--------|-------|
| `linux` | ELF64 | Static, runs without libc |
| `windows` | PE32+ | kernel32.dll imports |
| `macos` | Mach-O 64-bit | LC_MAIN entry |
| `exploidus` | (v1.1) | Native Exploidus syscalls |

---

## 28. Known Limitations

### String length
Heap-allocated and garbage-collected (no fixed 1023-char limit since v2.4).

### Array size
Max **1024 elements** per array literal (larger arrays can be built dynamically).

### Float precision
Floats use native `double` (IEEE 754, ~15 significant digits):
```yolish
y.println(0.1 + 0.2)    -- 0.30000000000000004  (standard float behaviour)
```
For exact decimal arithmetic, use integers and scale manually (e.g. store cents, not dollars).

### Function parameters
Max **8 parameters** per function.

### Struct fields
Max **8 fields** per struct.

### Match arms
Max **16 arms** per `match` expression.

### Native compiler
The direct x86-64 compiler (`ys -c`) supports integers, floats, strings, arithmetic, `if`/`else`, `while`, `for`, recursion, and raw Linux networking (`y.net.*`). For full language support (structs, `impl`, enums, `match`, closures, `try`/`catch`, `y.map.*`, `y.buf.*`, `y.tensor.*`, `y.json.*`, `y.fs.*`, C FFI), use the C11 backend: `ys -c --backend c`.

---

## 43. Bytecode VM: ys vm

```bash
ys vm file.y
```

The bytecode VM is a stack-based execution path that runs alongside the
AST interpreter. Source is compiled to bytecode once, then run by a tight
dispatch loop, so there is no tree-walking per statement and no
environment-chain allocation per scope. On recursion-heavy workloads this
is dramatically faster:

```
fib(27), recursive Fibonacci, about 832K calls

  ys file.y      10.8s   (AST interpreter)
  ys vm file.y    0.3s   (bytecode VM), about 36x faster
```

### What's supported

The VM now compiles the full language, not just a subset:

| Feature | Supported |
|---------|-----------|
| Literals, arithmetic, comparison, logical operators | Yes |
| `let` / `var`, local and global scope | Yes |
| `if` / `else`, `while` | Yes |
| `for` in (range and array/string iteration) | Yes |
| `break` / `continue` | Yes |
| `match` / `match` guards | Yes |
| User-defined functions, recursion, implicit last-expression return | Yes |
| Closures (`fn(x) { ... }`, capturing outer variables) | Yes |
| `try` / `catch` / `throw` | Yes |
| `enum` | Yes |
| `import "file.y"` (merges into current scope) | Yes |
| `import "file.y" as name` (namespace struct) | Yes |
| `impl` blocks and struct methods | Yes |
| Array literals, indexing, index assignment (`arr[i] = x`) | Yes |
| Structs, struct literals, field access | Yes |
| All existing builtins (`y.*`, `process.*`, `sys.*`, `gc.*`, `cap.*`, test assertions) | Yes |
| Auto-calling `fn main()` | Yes |

Closures and `try`/`catch`/`throw` use two different strategies internally.
Closures are compiled as a bridge into the tree-walking interpreter (so a
closure can be handed to `y.map`, `y.filter`, `y.reduce`, `y.sort`, or
`y.each` and behave the same either way). `try`/`catch`/`throw` is native
VM control flow, meaning a `throw` several function calls deep is caught
correctly by an enclosing `try`, without going through the tree-walking
interpreter at all.

### What still falls back to the AST interpreter

A small number of things aren't compiled by the VM yet:

| Feature | Status |
|---------|--------|
| String interpolation (`"Hello {name}"`) | Falls back |
| `@intent` / `@audit` annotations | Falls back |

When a fallback happens, `ys vm` prints which construct triggered it to
stderr, then transparently runs the whole file through the AST
interpreter. The program's output is identical either way, only the
execution path differs, so a fallback never produces wrong results, just
a slower run.

```yolish
-- runs entirely on the VM
fn fib(n) {
    if n <= 1 { return n }
    return fib(n-1) + fib(n-2)
}
y.println(fib(27))
```

```yolish
-- also runs entirely on the VM: structs, impl methods, closures,
-- try/catch, enums, and match all compile now
struct Point { x  y }
impl Point {
    fn dist(self) { return y.math.sqrt(self.x*self.x + self.y*self.y) }
}
let p = Point { x: 3  y: 4 }
y.println(p.dist())

fn make_adder(n) {
    return fn(x) { return x + n }
}
let add5 = make_adder(5)
y.println(add5(10))
```

### Notes

- `ys vm` is stable enough for everyday use, but the AST interpreter
  remains the reference implementation. If the two ever disagree on a
  program's output, that is a bug in the VM, not a language difference.
- The VM shares the same GC, `Val` representation, and the complete
  builtin table with the AST interpreter, so there is only one
  implementation of the builtins to keep correct.
- String interpolation is the main remaining gap. It needs a small
  amount of runtime support to compile, and is the next thing planned
  for the bytecode compiler.

## 47. C11 Backend (`--backend c`) and C FFI

`ys -c --backend c <file.y> [-o out]` emits standalone C11 code backed by `include/megh.h` and compiles it via the host C compiler with `-O2`.

```sh
ys -c --backend c app.y -o app
./app
```

### Supported Language Features

- Variables, functions, recursion, and closures (`fn(x) { ... }`)
- `struct`, `impl` methods, `enum`, `match` (including range and guard clauses)
- `try` / `catch` / `throw` (including division-by-zero traps)
- `import` modules
- Builtins: `y.println`, `y.print`, `y.len`, `y.str`, `y.int`, `y.float`, `y.math.*`, `y.string.*`, `y.buf.*`, `y.map.*`, `y.tensor.*`, `y.fs.*`, `y.json.parse`, `y.json.stringify`

### Calling C Libraries (`extern fn` & `@link`)

Declare C functions with `extern fn` and link system libraries with `@link("lib")`:

```yolish
@link("m")
extern fn cos(x: float) -> float
extern fn strlen(s: str) -> usize

y.println(cos(0.0))
y.println(strlen("yolish"))
```

Supported FFI parameter and return types:

| Yolish FFI Type | C Type |
|---|---|
| `int`, `i64` | `int64_t` |
| `i32`, `c_int` | `int` |
| `usize`, `size_t` | `size_t` |
| `float`, `f64` | `double` |
| `f32` | `float` |
| `str` | `const char *` |
| `ptr` | `void *` |
| `bool` | `int` |
| `void` | `void` |
