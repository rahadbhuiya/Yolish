# Building Yolish

If you only want to run Yolish programs, download a prebuilt binary from Releases. Follow this guide to build from source or run the test suite.

## Prerequisites

- **Linux:** `gcc` 9+ or `clang` 10+, `make` (`libssl-dev` optional for `make tls`)
- **macOS:** Xcode Command Line Tools (`xcode-select --install`), `make`
- **Windows:** MinGW-w64 (`x86_64-w64-mingw32-gcc`) or MSYS2

## Linux / macOS

```sh
git clone https://github.com/rahadbhuiya/Yolish
cd Yolish
make
```

Output: `./ys`

Run tests:

```sh
make test
make test-asan   # builds with -fsanitize=address,undefined
```

With OpenSSL TLS (`y.net.tls_*`):

```sh
make tls
```

## Windows (MinGW / MSYS2)

```sh
mingw32-make
```

Or compile directly:

```sh
gcc -std=c11 -Wall -O2 -Iinclude -o ys.exe \
  src/core/*.c src/interp/*.c src/codegen/*.c src/vm/*.c src/cli/*.c \
  -lws2_32 -lm
```

Cross-compile `ys.exe` from Linux:

```sh
make windows
```

## Makefile Targets

- `make` — release build (`./ys`)
- `make tls` — release build with OpenSSL (`-DYS_WITH_TLS -lssl -lcrypto`)
- `make debug` — debug build with ASan + UBSan (`./ys_debug`)
- `make test` — build `./ys` and run `tests/run.sh`
- `make test-asan` — build `./ys_debug` and run `tests/run.sh`
- `make windows` — cross-compile `ys.exe` via `x86_64-w64-mingw32-gcc`
- `make clean` — remove build artifacts
