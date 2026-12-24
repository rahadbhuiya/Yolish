# Yolish Roadmap

Current implementation status across the three execution tiers and upcoming engineering work.

## Execution Tiers Today

| Tier | Command | Coverage | Notes |
|---|---|---|---|
| Interpreter | `ys file.y` | Full | Tree-walking AST evaluator, REPL, sandbox mode |
| Bytecode VM | `ys vm file.y` | Nearly full | Faster loops/recursion; falls back to AST for string interpolation and annotations |
| C11 Backend | `ys -c --backend c file.y` | Broad | Structs, enums, `match`, `impl`, closures, `try`/`catch`, `y.map.*`, `y.buf.*`, `y.tensor.*`, `y.fs.*`, `y.json.*`, `extern fn` |
| Direct x86-64 | `ys -c file.y` | Subset | Arithmetic, control flow, Linux raw sockets/DNS/TLS; no structs/closures/maps |

## Near-Term Engineering Priorities

1. **C11 Backend Parity (`src/codegen/c_emit.c`)**
   - Add `y.array.push`/`pop`/`slice`, `y.net.*`, `y.http.*`, and string interpolation so real applications compile cleanly with `-O2`.
   - Emit clean `ys_runtime.h` / library separation rather than embedding the runtime preamble in every emitted `.c` file.

2. **Runtime Value Representation (`Val`)**
   - Replace the 304-byte by-value `Val` struct in `eval.c` with a 16–24 byte tagged union and heap-allocated objects.
   - Eliminate remaining global evaluator state (`g_throwing`, `g_returning`) for thread-safe reentrancy.

3. **Process & Sandbox Hardening**
   - Replace `popen()` in `process.spawn` with `fork`/`execvp` (`CreateProcess` on Windows) to eliminate shell injection.
   - Enforce `--sandbox` uniformly in both the VM and C11 backend.

4. **Cross-Platform CI & Tooling**
   - Run `make test` across Linux, macOS, and Windows MinGW in CI.
   - Add a minimal package manifest (`ys.toml`) for multi-file dependencies and native C FFI libraries.

## Longer-Term

- **Compiler Consolidation:** Deprecate the 5k-line hand-assembled machine code networking path in `compiler.c` in favor of the C11 backend + `megh.h` runtime.
- **Structured Concurrency:** Expand `spawn`/`chan` (`eval_chan.c`) into a safe work-stealing runtime across interpreter, VM, and C11.
- **Self-Hosting:** Port lexer, parser, and C11 emitter to Yolish once `Val` performance and `y.array`/`y.fs` parity are complete.
