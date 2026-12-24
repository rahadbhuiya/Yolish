# Yolish Milestones

Tracking the path from C11 bootstrap (`v2.x`) to production systems tooling (`v3.0`).

## Milestone 1: C11 Backend & Language Parity (`v2.5x`)

- [x] Core expressions, control flow, functions, closures, `struct`, `impl`, `enum`, `match`
- [x] `try`/`catch`/`throw`, `y.buf.*`, `y.map.*`, `y.tensor.*`, `y.fs.*`, `extern fn` / `@link`
- [x] `y.str`/`y.int`/`y.float`, `y.math.*`, `y.string.*`, `y.json.parse`/`stringify`
- [ ] `y.array.push`/`pop`/`slice`, `y.net.*`, `y.http.*`, string interpolation
- [ ] Top-level `try`/`catch` variable scoping parity in `ys vm`

## Milestone 2: Memory Layout & Safety (`v2.6x`)

- [ ] Shrink `Val` from 304 bytes by-value to a 16–24 byte tagged union
- [ ] Replace `popen` in `process.spawn` with direct `execvp` / `CreateProcess`
- [ ] Make `eval.c` and `net_runtime.c` reentrant (remove global interpreter state)
- [ ] Extend ASan/UBSan + libFuzzer coverage across lexer, parser, checker, and JSON runtime

## Milestone 3: Concurrency & Native Runtime (`v3.0`)

- [ ] Unify `spawn`/`chan` across interpreter, VM, and C11 backend (pthreads / OS threads)
- [ ] Non-blocking I/O event loop integration (`megh.h`)
- [ ] `ys.toml` project manifest and C FFI library linking workflow
- [ ] Self-hosted lexer and parser verification against the C11 reference test suite
