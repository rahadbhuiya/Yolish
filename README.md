# Yolish

A capability-aware programming language with an AST interpreter, bytecode VM, and native compilation (C11 and direct x86-64).

- **Extension:** `.y`
- **Binary:** `ys` (`ys.exe` on Windows)
- **Targets:** Linux (ELF64), Windows (PE32+), macOS (Mach-O), and C11 (`--backend c`)
- **License:** AGPL-3.0 with runtime exception ([LICENSE](LICENSE))

## Build & Test

Requires `gcc` or `clang` and `make`:

```sh
git clone https://github.com/rahadbhuiya/Yolish
cd Yolish
make
make test
```

For ASan/UBSan builds:

```sh
make test-asan
```

For TLS (`y.net.tls_*`) support on Linux/macOS (requires OpenSSL headers):

```sh
make tls
```

See [BUILD.md](BUILD.md) for Windows, MinGW cross-compilation, and release binaries.

## Quick Start

```yolish
-- hello.y
fn fib(n) {
    if n <= 1 { return n }
    return fib(n - 1) + fib(n - 2)
}

fn main() {
    y.println(fib(10))
}
```

Run with any execution tier:

```sh
ys hello.y                  # AST interpreter
ys vm hello.y               # bytecode VM
ys -c --backend c hello.y   # C11 backend (-O2 native binary)
ys -c hello.y               # direct x86-64 backend
```

## CLI Commands

- `ys` — interactive REPL
- `ys <file.y>` — run with the AST interpreter
- `ys vm <file.y>` — compile and run on the stack bytecode VM
- `ys -c --backend c <file.y> [-o out]` — emit C11 and compile via host `cc`
- `ys -c <file.y> [--target linux|windows|macos]` — direct x86-64 machine code emitter
- `ys check <file.y>` — static syntax, arity, and unreachable-code checks
- `ys fmt <file.y>` — code formatter
- `ys test [dir]` — run `test_*` functions

## Sandboxing

Pass `--sandbox --grant <caps>` to enforce capability checks on filesystem, process, and network builtins:

```sh
ys --sandbox --grant fs.read,net.connect app.y
```

Without `--sandbox`, builtins run with normal process privileges.

## Documentation

- [Language Reference](docs/language.md) — syntax, types, `match`, structs, `impl`, enums, closures, `try`/`catch`, modules
- [Standard Library](docs/stdlib.md) — strings, math, arrays, `y.fs.*`, `y.json.*`, `y.map.*`, `y.buf.*`, `y.tensor.*`, `process.*`
- [Networking & HTTP](docs/networking.md) — TCP, UDP, OpenSSL TLS, `y.http.*`
- [Compiler, VM & FFI](docs/compiler-and-vm.md) — execution tiers, C11 backend, `extern fn`, GC, known limitations
- [Tooling](docs/tooling.md) — REPL, `ys check`, `ys fmt`, `ys test`
- [Examples & Quick Reference](docs/examples.md) — full programs and syntax cheat sheet
- [Roadmap](ROADMAP.md) & [Milestones](MILESTONES.md) & [Changelog](CHANGELOG.md)
