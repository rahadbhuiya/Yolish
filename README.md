<p align="center">
  <img src="icons/logo.svg" width="120" height="120" alt="Yolish Logo"/>
</p>

<h1 align="center">Yolish</h1>

<p align="center">
  <strong>A general-purpose, capability-aware systems &amp; AI programming language.</strong><br/>
  Fast, expressive, sandboxable, with an interpreter, bytecode VM, and native compiler (also powers Exploidus OS).
</p>

<p align="center">
  <img src="https://img.shields.io/badge/version-v2.49-00e5ff?style=flat-square"/>
  <img src="https://img.shields.io/badge/platform-Linux%20%7C%20Windows%20%7C%20macOS-7b2fff?style=flat-square"/>
  <img src="https://img.shields.io/badge/compiler-x86--64%20native-00e5ff?style=flat-square"/>
  <a href="LICENSE"><img src="https://img.shields.io/badge/license-AGPL_v3_with_Exception-blue?style=flat-square"/></a>
</p>

---

| | |
|--|--|
| **Author** | .Bhuiya |
| **Version** | v2.49 |
| **Extension** | `.y` |
| **Compiler/Interpreter** | `ys` / `ys.exe` |
| **Targets** | Linux ELF64 · Windows PE32+ · macOS Mach-O |

---

## Install

**No dependencies required.** Download the binary and run.

### Windows

**Option 1: GUI installer (recommended)**

1. Download [`yolish-setup.exe`](../../releases/latest/download/yolish-setup.exe)
2. Double-click → Next → Next → Finish
3. Open any new terminal and type `ys`

The installer automatically adds Yolish to your PATH and creates a
Start Menu shortcut that opens the Yolish REPL in a terminal window.
An entry in Add/Remove Programs is also created for clean uninstallation.

**Option 2: manual (no installer)**

1. Download [`ys.exe`](../../releases/latest/download/ys.exe)
2. Put it anywhere (e.g. `C:\Tools\ys.exe`)
3. Add that folder to your PATH, or run the PowerShell auto-installer:

```powershell
# Run once as Administrator
powershell -ExecutionPolicy Bypass -File .\install.ps1
```

After that: open any terminal and type `ys`.

### Linux

```sh
curl -fsSL https://raw.githubusercontent.com/rahadbhuiya/yolish/master/install.sh | sh
```

Or manually:
```sh
curl -L https://github.com/rahadbhuiya/yolish/releases/latest/download/ys-linux -o ys
chmod +x ys
sudo mv ys /usr/local/bin/
```

### macOS

```sh
curl -fsSL https://raw.githubusercontent.com/rahadbhuiya/yolish/master/install.sh | sh
```

### Build from source (optional)

Only needed if you want to hack on Yolish itself:

```bash
git clone https://github.com/rahadbhuiya/yolish
cd yolish
make        # requires gcc or clang, no other dependencies
```

See [BUILD.md](BUILD.md) for detailed build instructions.

---

## Quick Start

```yolish
-- hello.y
fn main() {
    y.println("Hello from Yolish!")
}
-- main() is called automatically if defined — no need to call it explicitly
```

```bash
ys hello.y              # interpret
ys -c hello.y           # compile to native binary
./hello                 # run the native binary
```

---

## Usage

```
ys                              Start interactive REPL
ys <file.y>                     Interpret a file
ys -c <file.y>                  Compile for current OS
ys -c <file.y> -o <name>        Compile with custom output name
ys -c <file.y> --target linux   Compile → Linux ELF64
ys -c <file.y> --target windows Compile → Windows PE32+
ys -c <file.y> --target macos   Compile → macOS Mach-O
ys test <file.y>                Run test blocks
ys fmt  <file.y>                Format source (prints to stdout)
ys check <file.y>               Static check without running
ys vm <file.y>                   Run via the bytecode VM (faster; constructs it cannot compile fall back to the interpreter)
ys --sandbox --grant fs.read <file.y>   Run with capability enforcement (see "Sandbox mode")
ys --help                       Show help
```

---

## Language at a Glance

```yolish
-- Variables
let name  = "Yolish"     -- immutable
var count = 0            -- mutable

-- Functions + recursion
fn factorial(n) {
    if n <= 1 { return 1 }
    return n * factorial(n - 1)
}

-- Loops
for i in 0..10 { y.print(i) }

var i = 0
while i < 5 { i = i + 1 }

-- Match expression with guards
let grade = match score {
    90..100      => "A"
    80..90       => "B"
    n if n >= 60 => "C"
    _            => "F"
}

-- Enums (v2.2)
enum Direction { North  South  East  West }
let dir = Direction.North
match dir {
    Direction.North => y.println("going north")
    _               => y.println("other direction")
}

-- Structs + impl methods
struct Circle { radius }
impl Circle {
    fn area(self) {
        return y.math.pi * self.radius * self.radius
    }
}
let c = Circle { radius: 5 }
y.println(c.area())

-- Arrays + functional builtins
let nums    = [1, 2, 3, 4, 5]
let evens   = y.filter(nums, fn(x){ return x % 2 == 0 })
let doubled = y.map(nums, fn(x){ return x * 2 })
let total   = y.sum(nums)

-- String interpolation
let msg = "Hello {name}, score = {score}"

-- Backtick strings (raw, no interpolation, perfect for JSON/templates)
let json = `{"name": "Yolish", "version": 1}`

-- File I/O (v1.2)
y.fs.write("log.txt", "started\n")
let content = y.fs.read("log.txt")
y.println(y.fs.exists("log.txt"))

-- JSON (v1.7)
let obj = y.json.parse(`{"lang": "yolish", "stable": true}`)
y.println(obj.lang)
y.println(y.json.stringify(obj))

-- Process & System (v1.3)
let out = process.spawn("uname -s")
y.println(sys.platform())

-- Time (v1.7)
let now = y.time.now()
y.println(y.time.format(now, "%Y-%m-%d %H:%M:%S"))

-- Module import (v1.6: relative path, cached)
import "./utils.y"

-- Error handling
try {
    throw "oops"
} catch(e) {
    y.println("caught: " + e)
}

-- Closures
let square = fn(x) { return x * x }

-- Capability annotations (Exploidus OS)
@cap(net.read, fs.write)
fn fetch_and_save(url, path) { ... }
```

---

## Feature Table

| Feature | Status |
|---------|--------|
| Variables (`let` / `var`) | Done |
| Functions + recursion | Done |
| `if` / `else if` / `else` | Done |
| `while` loop + `break` / `continue` | Done |
| `for i in lo..hi` range loop | Done |
| `for item in array` loop | Done |
| `for ch in string` character loop | Done |
| `match` expression + guards + binding | Done |
| **Enums** (`enum Direction { N S E W }`) | Done **v2.2** |
| Arrays (dynamic, O(1) amortized push; array *literals* up to 1024 elements, `y.range` up to 10,000,000) | Done |
| Strings (dynamic heap-allocated, unlimited size) | Done **v2.4** |
| Structs + `impl` methods + `self` | Done |
| Method chaining | Done |
| Closures / first-class functions | Done |
| `try` / `catch` / `throw` | Done |
| String interpolation `"Hello {name}"` | Done |
| Backtick strings (raw, multiline) | Done |
| Raw strings `r"..."` | Done |
| `y.map` / `y.filter` / `y.reduce` / `y.each` | Done |
| `y.sort` / `y.zip` / `y.flatten` / `y.sum` / `y.range` | Done |
| `y.math.*`: sqrt, pow, sin, cos, pi, ... | Done |
| `y.string.*`: upper, lower, split, join, trim, ... | Done |
| `y.input` / `y.input_int` / `y.input_float` | Done |
| Type system: `y.typeof`, `y.is_*`, conversions | Done |
| Capability system `@cap`, `@intent`, `@audit` | Done |
| Module / import system + relative paths + caching | Done **v1.6** |
| Error objects `y.error(msg, code)` | Done |
| Better errors: `file:line:col` + typo suggestion | Done **v1.4** |
| REPL with colored banner | Done |
| **Float arithmetic** (SSE2 native) | Done **v1.1** |
| **Arrays in native compiler** | Done **v1.1** |
| **File I/O** (`y.fs.*`, 10 functions) | Done **v1.2** |
| **Process & System** (`process.*`, `sys.*`) | Done **v1.3** |
| **JSON** (`y.json.parse`, `y.json.stringify`) | Done **v1.7** |
| **Time** (`y.time.now`, `sleep`, `format`) | Done **v1.7** |
| **Path** (`y.path.join`, `basename`, `ext`, ...) | Done **v1.7** |
| **Env** (`y.env.get`, `y.env.set`) | Done **v1.7** |
| **Native x86-64 compiler** | Done **v1.0** |
| Native → Linux ELF64 | Done |
| Native → Windows PE32+ (with icon) | Done |
| Native → macOS Mach-O | Done |
| Native → Exploidus | Pending v1.8 |
| **Garbage Collector** (mark-and-sweep, `gc.collect`, `gc.stats`) | Done **v1.5** |
| **Built-in test runner** (`ys test`, `test` blocks, `assert*`) | Done **v2.1** |
| **Static checker** (`ys check`, undefined vars, type hints) | Done **v2.1** |
| **Code formatter** (`ys fmt`, prints formatted source) | Done **v2.1** |
| **Bytecode VM** (`ys vm`, full language coverage) | Done **v2.6** |
| Self-hosting (Yolish compiles Yolish) | Pending |

---

## Platforms

| Platform | Interpreter | Native Compiler Output |
|----------|-------------|------------------------|
| Linux       | Done | ELF64 static binary     |
| macOS       | Done | Mach-O 64-bit           |
| Windows     | Done | PE32+ with icon         |
| Exploidus OS| Done | coming v1.8             |

---

## Standard Library Overview

| Module | Functions |
|--------|-----------|
| **I/O** | `y.print`, `y.println`, `y.input`, `y.input_int`, `y.input_float` |
| **String** | `y.len`, `y.upper`, `y.lower`, `y.trim`, `y.split`, `y.join`, `y.contains`, `y.replace`, `y.substr`, `y.reverse`, `y.repeat`, `y.starts_with`, `y.ends_with`, `y.index_of` |
| **Array** | `y.push`, `y.pop`, `y.slice`, `y.len`, `y.reverse`, `y.sort`, `y.map`, `y.filter`, `y.reduce`, `y.each`, `y.zip`, `y.flatten`, `y.sum`, `y.range` |
| **Math** | `y.math.sqrt`, `y.math.pow`, `y.math.abs`, `y.math.floor`, `y.math.ceil`, `y.math.round`, `y.math.min`, `y.math.max`, `y.math.pi`, `y.math.log`, `y.math.sin`, `y.math.cos`, `y.math.tan` |
| **File I/O** | `y.fs.read`, `y.fs.write`, `y.fs.append`, `y.fs.exists`, `y.fs.list`, `y.fs.mkdir`, `y.fs.delete`, `y.fs.rename`, `y.fs.size`, `y.fs.is_dir` |
| **JSON** | `y.json.parse(str)`, `y.json.stringify(val)` |
| **Time** | `y.time.now()`, `y.time.unix()`, `y.time.sleep(ms)`, `y.time.format(ms, fmt)` |
| **Path** | `y.path.join(...)`, `y.path.basename(p)`, `y.path.dirname(p)`, `y.path.ext(p)`, `y.path.stem(p)`, `y.path.abs(p)` |
| **Env** | `y.env.get(key)`, `y.env.set(key, val)`, `y.env.unset(key)` |
| **Process** | `process.spawn(cmd)`, `process.spawn_code(cmd)`, `process.env(key)`, `process.pid()` |
| **System** | `sys.exit(code)`, `sys.platform()` |
| **Type** | `y.typeof`, `y.is_int`, `y.is_str`, `y.is_float`, `y.is_bool`, `y.is_array`, `y.is_nil`, `y.int`, `y.str`, `y.float`, `y.bool` |
| **Error** | `y.error(msg, code)` |
| **Capability** | `y.capabilities()`, `y.has_cap(caps, name)` |
| **GC** | `gc.collect()`, `gc.stats()` |
| **Test** | `assert(expr)`, `assert_eq(a,b)`, `assert_neq(a,b)`, `assert_true(v)`, `assert_false(v)`, `assert_nil(v)` |

---

## Documentation & Engineering Logs

- **[DOCS.md](DOCS.md)**: Full language specification, syntax guide, and standard library API reference.
- **[BUILD.md](BUILD.md)**: Cross-compilation instructions for Linux, Windows, and macOS.
- **[CHANGELOG.md](CHANGELOG.md)**: Full release-by-release technical engineering history, networking milestones, and regression fixes.
- **[ROADMAP.md](ROADMAP.md)**: Architecture milestones, self-hosting progress, and upcoming engine targets.

---

## Sandbox mode

By default a Yolish program can do anything the user running it can: `@cap(...)` annotations on
functions are **advisory** (code can call `y.grant()` to grant itself any capability).

For untrusted code use `--sandbox`. Every builtin that touches the outside world then needs a capability
granted on the command line, and `y.grant()` is disabled:

```sh
ys --sandbox --grant fs.read,net.connect script.y
```

| Capability | Builtins |
|---|---|
| `fs.read` | `y.fs.read/exists/list/size/is_dir`, `y.bytes.read_file` |
| `fs.write` | all other `y.fs.*`, `y.bytes.write_file` |
| `process.spawn` | `process.*` (runs commands through the shell) |
| `net.connect` / `net.listen` | `y.net.*`, `y.http.get/post` / `y.net.listen/accept/udp_bind`, `y.http.serve` |
| `db` | `y.db.*` |
| `env.read` / `env.write` | `y.env.get*` / `y.env.set/unset` |

A denied call throws a catchable error (`capability denied: ...`). `--sandbox` is not a security boundary
against a malicious *interpreter* bug; run untrusted code in an OS sandbox as well.

## Known limitations

- Strings are NUL-terminated: an embedded `\0` truncates the string (use `y.bytes` for binary data).
- `"text" + 5` drops the number; use `"text" + y.str(5)` or interpolation `"{n}"`.
- String interpolation results and `y.json.stringify/parse` strings are limited to 8 KiB and truncate silently.
- Array literals hold at most 1024 elements (a clear error is reported); build larger arrays with `y.push` or `y.range`.
- Values are 304 bytes each, so a 1,000,000-element array needs ~300 MB.
- The native compiler (`ys -c`) supports a subset of the language and refuses to write a binary when it hits an unsupported construct.
- The bytecode VM falls back to the interpreter for some constructs, and a `catch` variable used at *top level* is not visible in VM mode (inside functions it works).
- A user function named like a builtin (`sum`, `len`, ...) is shadowed by the builtin.
- `process.spawn` passes its argument to the shell; never build the command from untrusted input.

## Contributing

Pull requests and issues are welcome! Please ensure all regression tests pass before submitting changes:

```bash
make test        # regression suite: every case runs on the interpreter and the bytecode VM
make test-asan   # same suite on an AddressSanitizer + UBSan build
```

New bug fixes should come with a case in `tests/cases/` (`NAME.y` + expected stdout `NAME.out`; see the header of `tests/run.sh`).

---

## License & Commercial Licensing

`Yolish` is licensed under the **GNU Affero General Public License v3.0 or later (AGPL-3.0-or-later)** with a **Runtime & User Application Code Exception**, alongside a **Commercial Embedding Dual-License**:

### 1. The Yolish Engine (GNU AGPLv3)
The Yolish compiler, bytecode virtual machine, runtime engine, and native code generators are licensed under **AGPL-3.0-or-later**. Modifications to the core Yolish engine must remain open source under compatible copyleft terms.

### 2. User Programs & Application Code Exception (Free for any use)
**As a special exception**, any programs, scripts, applications, and libraries written **IN** or compiled **BY** Yolish are **NOT** subject to copyleft restrictions. Developers, enterprises, and startups are completely free to license, distribute, sell, or keep their Yolish applications proprietary or open-source under any terms they choose.

### 3. Commercial Embedding Dual-License
For enterprises, game engine developers, database vendors, and embedded systems manufacturers who wish to embed the Yolish VM or compiler directly into closed-source commercial software without AGPLv3 copyleft obligations:
- Commercial embedding licenses are available without copyleft terms.
- Includes custom VM runtime tuning, C-FFI integrations, and dedicated support.
- For commercial embedding inquiries and volume licensing, contact: **`rahadbhuiya2021@gmail.com`**.

