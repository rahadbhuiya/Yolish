# Yolish Standard Library

## 12. String Builtins

| Function | Returns | Description |
|----------|---------|-------------|
| `y.len(s)` | `int` | String length |
| `y.upper(s)` | `str` | Convert to uppercase |
| `y.lower(s)` | `str` | Convert to lowercase |
| `y.trim(s)` | `str` | Remove leading/trailing whitespace |
| `y.substr(s, start, len)` | `str` | Slice a substring |
| `y.contains(s, sub)` | `bool` | Check if `sub` is in `s` |
| `y.starts_with(s, prefix)` | `bool` | Prefix check |
| `y.ends_with(s, suffix)` | `bool` | Suffix check |
| `y.split(s, sep)` | `array` | Split by separator |
| `y.replace(s, from, to)` | `str` | Replace first match |
| `y.index_of(s, sub)` | `int` | Index of substring (-1 if not found) |
| `y.reverse(s)` | `str` | Reverse the string |
| `y.repeat(s, n)` | `str` | Repeat string n times |
| `y.join(arr, sep)` | `str` | Join array elements with separator |
| `y.format(fmt, ...)` | `str` | Positional string formatting |

### Examples

```yolish
y.upper("hello")                   -- "HELLO"
y.lower("WORLD")                   -- "world"
y.trim("  hi  ")                   -- "hi"
y.substr("Exploidus", 0, 5)        -- "Explo"
y.contains("Yolish", "oli")        -- true
y.starts_with("Yolish", "Yo")      -- true
y.ends_with("Yolish", "ish")       -- true
y.split("a,b,c", ",")              -- ["a", "b", "c"]
y.replace("Hi World", "World", "Yolish")   -- "Hi Yolish"
y.index_of("hello", "ll")          -- 2
y.reverse("Yolish")                -- "hsiloY"
y.repeat("ha", 3)                  -- "hahaha"
y.join(["a", "b", "c"], "-")       -- "a-b-c"
```

Also available as `y.string.*` namespace:

```yolish
y.string.repeat("ha", 3)
y.string.starts_with("Yolish", "Yo")
y.string.ends_with("Yolish", "ish")
y.string.replace("Hi World", "World", "Yolish")
y.string.reverse("Yolish")
y.string.pad_left("42", 6)         -- "    42"
y.string.pad_right("42", 6)        -- "42    "
```

---

## 13. I/O Builtins

### Output

| Function | Description |
|----------|-------------|
| `y.print(val)` | Print value without newline |
| `y.println(val)` | Print value with newline |

### Input

| Function | Returns | Description |
|----------|---------|-------------|
| `y.input()` | `str` | Read a line from stdin |
| `y.input(prompt)` | `str` | Print prompt, then read a line |
| `y.input_int()` | `int` | Read and parse as integer |
| `y.input_int(prompt)` | `int` | Print prompt, read and parse as integer |
| `y.input_float()` | `float` | Read and parse as float |
| `y.input_float(prompt)` | `float` | Print prompt, read and parse as float |

```yolish
let name  = y.input("Your name: ")
let age   = y.input_int("Your age: ")
let score = y.input_float("Score: ")

y.println(y.format(r"Hello {0}, age {1}", name, age))
```

---

## 14. Type Conversion Builtins

| Function | Description |
|----------|-------------|
| `y.str(val)` | Convert int / float / bool / nil / array to string |
| `y.int(val)` | Parse string to int, or truncate float to int |
| `y.float(val)` | Parse string to float, or convert int to float |
| `y.bool(val)` | `"true"/"1"/"yes"` → `true`; `"false"/"0"` → `false`; int `0` → `false` |

```yolish
y.str(42)           -- "42"
y.str(-3.14)        -- "-3.14"
y.str(true)         -- "true"
y.str([1, 2, 3])    -- "[1, 2, 3]"

y.int("42")         -- 42
y.int("-17")        -- -17
y.int(3.9)          -- 3

y.float("3.14")     -- 3.14
y.float(42)         -- 42.0

y.bool("true")      -- true
y.bool("0")         -- false
y.bool(1)           -- true
```

---

## 16. Array Functional Builtins

### y.range

```yolish
y.range(n)                     -- [0, 1, ..., n-1]
y.range(start, end)            -- [start, ..., end-1]
y.range(start, end, step)      -- with step (can be negative)
```

```yolish
y.range(5)             -- [0, 1, 2, 3, 4]
y.range(2, 7)          -- [2, 3, 4, 5, 6]
y.range(0, 10, 2)      -- [0, 2, 4, 6, 8]
y.range(10, 0, -3)     -- [10, 7, 4, 1]
```

### y.sort

```yolish
y.sort(arr)                           -- ascending (numbers or strings)
y.sort(arr, fn(a, b){ return ... })   -- custom comparator: return true if a before b
```

```yolish
y.sort([5, 2, 8, 1])                           -- [1, 2, 5, 8]
y.sort(["b", "a", "c"])                        -- ["a", "b", "c"]
y.sort([5, 2, 8], fn(a, b){ return a > b })    -- [8, 5, 2]  (descending)
```

Returns a **sorted copy**; original is unchanged.

### y.map

```yolish
y.map(arr, fn(item) { ... })
y.map(arr, fn(item, index) { ... })    -- index available as 2nd param
```

```yolish
y.map([1,2,3,4,5], fn(x){ return x * x })       -- [1, 4, 9, 16, 25]
y.map(["hi","bye"], fn(s){ return y.upper(s) })  -- ["HI", "BYE"]
```

### y.filter

```yolish
y.filter(arr, fn(item) { ... })    -- keep items where fn returns true
```

```yolish
y.filter(y.range(1, 11), fn(n){ return n % 2 == 0 })    -- [2, 4, 6, 8, 10]
```

### y.reduce

```yolish
y.reduce(arr, fn(acc, item) { ... }, initial)
```

```yolish
y.reduce([1,2,3,4,5], fn(acc, x){ return acc + x }, 0)           -- 15
y.reduce([3,7,2,9], fn(m, x){ if x > m { return x } return m }, 0) -- 9
```

### y.each

```yolish
y.each(arr, fn(item) { ... })    -- run fn for side effects, returns nil
```

### y.zip

```yolish
y.zip(arr1, arr2)    -- array of Pair{first, second} structs, length = min(len1, len2)
```

```yolish
let pairs = y.zip(["a","b","c"], [1, 2, 3])
for p in pairs {
    y.println(y.format(r"{0} = {1}", p.first, p.second))
}
-- a = 1
-- b = 2
-- c = 3
```

### y.sum

```yolish
y.sum([1, 2, 3, 4, 5])    -- 15  (works with ints and floats)
```

### y.flatten

```yolish
y.flatten([[1,2],[3,4],[5]])    -- [1, 2, 3, 4, 5]
```

### Pipeline pattern

```yolish
-- sum of squares of odd numbers 1..10
let result = y.reduce(
    y.map(
        y.filter(y.range(1, 11), fn(x){ return x % 2 == 1 }),
        fn(x){ return x * x }
    ),
    fn(acc, x){ return acc + x },
    0
)
y.println(result)    -- 165  (1 + 9 + 25 + 49 + 81)
```

Also available as `y.array.*` namespace:

```yolish
y.array.sort(arr)
y.array.reverse(arr)
y.array.slice(arr, start, end)
y.array.join(arr, sep)
y.array.find(arr, fn(x){ return x > 5 })      -- first matching element
y.array.index_of(arr, val)                     -- index of value (-1 if not found)
y.array.contains(arr, val)                     -- true / false
```

---

## 25. Standard Library

For `y.fs`, `y.json`, `y.time`, `y.path`, `y.env`, and `process`, see
sections 33–38 below for full documentation.


### y.math

| Function | Description | Example |
|----------|-------------|---------|
| `y.math.sqrt(n)` | Square root | `y.math.sqrt(144)` → `12` |
| `y.math.pow(base, exp)` | Power | `y.math.pow(2, 10)` → `1024` |
| `y.math.abs(n)` | Absolute value | `y.math.abs(-42)` → `42` |
| `y.math.min(a, b)` | Minimum | `y.math.min(3, 5)` → `3` |
| `y.math.max(a, b)` | Maximum | `y.math.max(3, 5)` → `5` |
| `y.math.clamp(v, lo, hi)` | Clamp to range | `y.math.clamp(15, 0, 10)` → `10` |
| `y.math.floor(n)` | Floor | `y.math.floor(3.7)` → `3` |
| `y.math.ceil(n)` | Ceiling | `y.math.ceil(3.2)` → `4` |
| `y.math.round(n)` | Round to nearest | `y.math.round(3.5)` → `4` |
| `y.math.sign(n)` | Sign (-1, 0, 1) | `y.math.sign(-5)` → `-1` |
| `y.math.log(n)` | Natural logarithm | `y.math.log(2.718)` → `≈1` |
| `y.math.sin(n)` | Sine (radians) | `y.math.sin(0)` → `0` |
| `y.math.cos(n)` | Cosine (radians) | `y.math.cos(0)` → `1` |
| `y.math.tan(n)` | Tangent (radians) | |
| `y.math.pi` | π constant | `3.141592653589793` |

### y.string

| Function | Description | Example |
|----------|-------------|---------|
| `y.string.repeat(s, n)` | Repeat string | `y.string.repeat("ha", 3)` → `"hahaha"` |
| `y.string.starts_with(s, p)` | Prefix check | `y.string.starts_with("Yolish", "Yo")` → `true` |
| `y.string.ends_with(s, p)` | Suffix check | `y.string.ends_with("Yolish", "ish")` → `true` |
| `y.string.replace(s, from, to)` | Replace first match | `y.string.replace("Hi World", "World", "Yolish")` → `"Hi Yolish"` |
| `y.string.reverse(s)` | Reverse string | `y.string.reverse("Yolish")` → `"hsiloY"` |
| `y.string.pad_left(s, w)` | Left-pad with spaces | `y.string.pad_left("42", 6)` → `"    42"` |
| `y.string.pad_right(s, w)` | Right-pad with spaces | `y.string.pad_right("42", 6)` → `"42    "` |

### y.array

| Function | Description | Example |
|----------|-------------|---------|
| `y.array.sort(arr)` | Sort ascending (copy) | `y.array.sort([3,1,2])` → `[1,2,3]` |
| `y.array.reverse(arr)` | Reverse (copy) | `y.array.reverse([1,2,3])` → `[3,2,1]` |
| `y.array.slice(arr, s, e)` | Slice | `y.array.slice(arr, 1, 3)` |
| `y.array.join(arr, sep)` | Join to string | `y.array.join([1,2,3], ", ")` → `"1, 2, 3"` |
| `y.array.find(arr, fn)` | First matching element | `y.array.find(arr, fn(x){return x>5})` |
| `y.array.index_of(arr, val)` | Index of value | `y.array.index_of(arr, 4)` → `2` |
| `y.array.contains(arr, val)` | Check membership | `y.array.contains(arr, 9)` → `true` |

### y.bytes

Raw binary byte buffer subsystem for low-level protocol encoding, packet parsing, hex conversion, binary file I/O, and compiler self-hosting.

| Function | Description | Example |
|----------|-------------|---------|
| `y.bytes.new(size)` | Allocate zero-initialized byte array of length `size` | `y.bytes.new(16)` → `[0, 0, ...]` |
| `y.bytes.from_str(s)` | Convert string into byte array | `y.bytes.from_str("AB")` → `[65, 66]` |
| `y.bytes.to_str(b)` | Convert byte array to string | `y.bytes.to_str([65, 66])` → `"AB"` |
| `y.bytes.len(b)` | Byte length of buffer or string | `y.bytes.len(b)` |
| `y.bytes.get(b, idx)` | Get unsigned byte value (0..255) at index | `y.bytes.get(b, 0)` |
| `y.bytes.set(b, idx, val)` | Set byte at index (val masked with 0xFF) | `y.bytes.set(b, 0, 72)` |
| `y.bytes.slice(b, s, e)` | Extract sub-slice from `s` to `e` | `y.bytes.slice(b, 0, 4)` |
| `y.bytes.concat(b1, b2)` | Concatenate two byte buffers | `y.bytes.concat(b1, b2)` |
| `y.bytes.to_hex(b)` | Format buffer into lowercase hex string | `y.bytes.to_hex(b)` → `"48656c6c6f"` |
| `y.bytes.from_hex(hex)` | Decode hex string into byte array | `y.bytes.from_hex("4865")` → `[72, 101]` |
| `y.bytes.read_file(path)` | Read binary file directly into byte array | `y.bytes.read_file("data.bin")` |
| `y.bytes.write_file(path, b)` | Write byte buffer to binary file | `y.bytes.write_file("data.bin", b)` |

### Safe Fallback & Guard Builtins

| Function | Description | Example |
|----------|-------------|---------|
| `y.or(val, fallback)` | Returns `val` if not nil/error, else `fallback` | `y.or(v, "default")` |
| `y.default(val, fallback)` | Alias for `y.or` | `y.default(v, 42)` |
| `y.env.get_or(key, fallback)` | Read environment variable with safe fallback | `y.env.get_or("PORT", "8080")` |

---

## 29. String Formatting Reference

`y.format` supports two styles:

### Positional arguments

```yolish
y.format("Hello {0}!", "World")              -- "Hello World!"
y.format("{0} + {1} = {2}", 1, 2, 3)        -- "1 + 2 = 3"
y.format("repeat: {0} {0} {0}", "ha")       -- "repeat: ha ha ha"
y.format(r"OS: {0}  v{1}", "Exploidus", 3)  -- "OS: Exploidus  v3"
```

### Inline expression interpolation

```yolish
let name = "Yolish"
let ver  = 1
let s = "Welcome to {name} v{ver}"           -- "Welcome to Yolish v1"

let x = 10
let s2 = "double = {x * 2}"                  -- "double = 20"
```

---

## 33. File I/O: y.fs.*

```yolish
y.fs.write(path, data)     -- write string to file (creates or overwrites)
y.fs.append(path, data)    -- append string to file
y.fs.read(path)            -- read entire file as string
y.fs.exists(path)          -- bool: file or directory exists
y.fs.size(path)            -- int: file size in bytes (-1 on error)
y.fs.is_dir(path)          -- bool: path is a directory
y.fs.list(dir)             -- array of filenames in directory
y.fs.mkdir(path)           -- create directory (bool: success)
y.fs.delete(path)          -- delete file or empty directory (bool)
y.fs.rename(old, new)      -- rename/move file (bool)
```

> `y.fs.read/write/append` are binary-safe (as of v2.9) — strings with
> embedded NUL bytes round-trip correctly, and `y.fs.read` reads the
> whole file regardless of size (older versions truncated writes at the
> first NUL byte and truncated reads at 8191 bytes).

**Examples:**
```yolish
-- Write and read
y.fs.write("notes.txt", "Hello Yolish!
")
y.fs.append("notes.txt", "Second line.
")
let text = y.fs.read("notes.txt")
y.print(text)

-- Check and inspect
y.println(y.fs.exists("notes.txt"))   -- true
y.println(y.fs.size("notes.txt"))     -- 26
y.println(y.fs.is_dir("."))           -- true

-- Directory operations
y.fs.mkdir("output")
let files = y.fs.list(".")
for f in files { y.println(f) }

-- Rename and delete
y.fs.rename("notes.txt", "notes_v2.txt")
y.fs.delete("notes_v2.txt")
```

**Note:** File paths are relative to the script's directory.

---

## 34. JSON: y.json.*

```yolish
y.json.parse(str)       -- parse JSON string → value
y.json.stringify(val)   -- convert value → JSON string
```

**Supported types:** `int`, `float`, `bool`, `nil`/`null`, `str`, arrays, structs/objects.

**Important:** Use backtick strings `` `...` `` for JSON with `{}` braces,
since `{expr}` triggers string interpolation in regular `"..."` strings.

```yolish
-- Parse a JSON object
let obj = y.json.parse(`{"name": "Yolish", "version": 1, "stable": true}`)
y.println(obj.name)             -- Yolish
y.println(obj.version)          -- 1
y.println(obj.stable)           -- true

-- Parse a JSON array
let arr = y.json.parse("[10, 20, 30]")
y.println(arr)

-- Parse primitives
let n = y.json.parse("42")
let f = y.json.parse("3.14")
let b = y.json.parse("true")

-- Stringify
y.println(y.json.stringify(42))         -- 42
y.println(y.json.stringify("hello"))    -- "hello"
y.println(y.json.stringify(true))       -- true

-- Read JSON config file
y.fs.write("config.json", `{"debug": false, "port": 8080}`)
let cfg = y.json.parse(y.fs.read("config.json"))
y.println(cfg.port)                     -- 8080
```

---

## 35. Time: y.time.*

```yolish
y.time.now()              -- int: milliseconds since Unix epoch
y.time.unix()             -- int: seconds since Unix epoch
y.time.sleep(ms)          -- sleep for N milliseconds
y.time.format(ms, fmt)    -- format timestamp as string
```

**Format strings** follow `strftime` conventions:
`%Y` year, `%m` month, `%d` day, `%H` hour, `%M` minute, `%S` second.

```yolish
let now = y.time.now()
y.println(y.time.format(now, "%Y-%m-%d %H:%M:%S"))   -- 2026-06-09 14:30:00
y.println(y.time.format(now, "%Y-%m-%d"))             -- 2026-06-09
y.println(y.time.unix())                              -- 1780967333

-- Measure elapsed time
let start = y.time.now()
y.time.sleep(500)
let elapsed = y.time.now() - start
y.println(elapsed)                                    -- ~500
```

---

## 36. Path: y.path.*

```yolish
y.path.join(a, b, ...)    -- join path segments with /
y.path.basename(path)     -- filename with extension
y.path.dirname(path)      -- parent directory
y.path.ext(path)          -- extension including dot (e.g. ".y")
y.path.stem(path)         -- filename without extension
y.path.abs(path)          -- absolute path
```

```yolish
let p = "/home/bhuiya/projects/hello.y"

y.println(y.path.basename(p))         -- hello.y
y.println(y.path.dirname(p))          -- /home/bhuiya/projects
y.println(y.path.ext(p))              -- .y
y.println(y.path.stem(p))             -- hello
y.println(y.path.join("/home", "bhuiya", "code"))  -- /home/bhuiya/code

-- Check file type
let ext = y.path.ext("script.y")
if ext == ".y" {
    y.println("Yolish file!")
}
```

---

## 37. Env: y.env.*

```yolish
y.env.get(key)         -- string or nil: get environment variable
y.env.set(key, val)    -- set environment variable
y.env.unset(key)       -- remove environment variable
```

```yolish
let home = y.env.get("HOME")
y.println(home)                      -- /home/bhuiya

y.env.set("MY_APP_MODE", "debug")
let mode = y.env.get("MY_APP_MODE")
y.println(mode)                      -- debug

y.env.unset("MY_APP_MODE")
y.println(y.env.get("MY_APP_MODE"))  -- nil
```

---

## 38. Process & System

```yolish
-- Run a shell command, capture stdout
process.spawn(cmd)          -- string (stdout output)
process.spawn_code(cmd)     -- int (exit code)
process.env(key)            -- string or nil (environment variable)
process.pid()               -- int (current process ID)
process.fork()              -- 0 in the child, child's pid in the
                             -- parent, -1 on failure/unsupported
                             -- (POSIX only — see §44 for the
                             -- fork-per-connection server pattern)
process.wait(pid)           -- blocks for a specific child, returns
                             -- its exit code, or -1

-- System
sys.exit(code)              -- exit with given code
sys.platform()              -- "linux" | "windows" | "macos"
```

```yolish
-- Run command and capture output
let kernel = process.spawn("uname -s")
y.print(kernel)                         -- Linux

let code = process.spawn_code("true")
y.println(code)                         -- 0

-- Read environment
let home = process.env("HOME")
y.println(home)                         -- /home/bhuiya

-- System info
y.println(sys.platform())               -- linux
y.println(process.pid())                -- 1234

-- Exit with code
if some_error {
    sys.exit(1)
}
```

---

## 39. Garbage Collector: gc.*

Yolish v1.5 ships a **mark-and-sweep garbage collector**. All array and struct
field allocations are automatically tracked. The GC runs periodically between
statements and frees unreachable objects.

### How it works

1. **Allocate**: every `alloc_arr` / `alloc_fld` call goes through the GC allocator
2. **Mark**: scan all live environments, mark every reachable array/struct block
3. **Sweep**: free all unmarked allocations from previous cycles
4. **Cycle protection**: objects allocated in the current cycle are never freed prematurely

The GC triggers automatically every ~128 allocations. You can also control it manually.

### Builtins

```yolish
gc.collect()   -- force a full mark-and-sweep cycle
gc.stats()     -- returns a struct with GC diagnostics
```

`gc.stats()` returns a struct with these fields:

| Field | Type | Description |
|-------|------|-------------|
| `alloc` | int | total allocations since start |
| `freed` | int | total objects freed so far |
| `live` | int | currently live (tracked) objects |
| `threshold` | int | allocs before next auto-collect |
| `cycle` | int | number of GC cycles completed |

### Examples

```yolish
-- Check GC state
let s = gc.stats()
y.print("live: ")  y.println(s.live)
y.print("freed: ") y.println(s.freed)
y.print("cycle: ") y.println(s.cycle)

-- Force a collection
gc.collect()

-- Memory-intensive loop, GC automatically reclaims old arrays
var i = 0
while i < 1000 {
    let data = [i, i+1, i+2, i+3, i+4]
    -- previous iteration's 'data' is overwritten → freed by GC
    i = i + 1
}

-- Verify collection happened
let after = gc.stats()
y.print("freed: ") y.println(after.freed)     -- significant number
y.print("reclaim %: ")
y.println((after.freed * 100) / after.alloc)  -- > 50%
```

### What the GC reclaims

| Situation | Reclaimed? |
|-----------|------------|
| Array overwritten by new assignment |  Yes |
| Struct created in loop, overwritten |  Yes |
| Temporary arrays inside functions |  Yes (after function returns) |
| Array stored in a live variable |  No (correctly kept alive) |
| Array returned from a function |  No (correctly kept alive) |

### Notes

- The GC is **conservative**: it may keep some objects alive longer than necessary,
  but it will never free a live object
- For long-running programs, call `gc.collect()` explicitly at natural checkpoints
- `gc.stats().freed` resets to 0 on each collection cycle

---

## 46. Hashmap: y.map.*

An open-addressing hash table with automatic growth. Keys must be
`string`, `int`, or `bool`; values can be anything.

```yolish
y.map.new()             -- creates a new, empty map
y.map.set(m, k, v)      -- inserts/updates a key, returns the map
y.map.get(m, k)         -- returns the value, or nil if absent
y.map.has(m, k)         -- bool: does the key exist?
y.map.delete(m, k)      -- removes a key, returns bool (did it exist?)
y.map.keys(m)           -- array of all keys
y.map.values(m)         -- array of all values
y.map.len(m)            -- number of entries
```

```yolish
let m = y.map.new()
m = y.map.set(m, "name", "Yolish")
m = y.map.set(m, "version", 29)

y.println(y.map.get(m, "name"))      -- Yolish
y.println(y.map.has(m, "missing"))   -- false
y.println(y.map.len(m))              -- 2

for k in y.map.keys(m) {
    y.println(k)
}
```

### Important: maps mutate in place — unlike arrays

`y.push`/`y.pop` are explicitly **immutable** — they always return a new
array and never touch the original. Maps are the opposite, deliberately:
**`y.map.set` and `y.map.delete` mutate the map in place**, through its
internal shared storage, which is the usual hashmap contract and needed
for reasonable performance (an immutable map would have to copy the whole
table on every insert).

- **`y.map.set`** — still reassign the result (`m = y.map.set(m, k, v)`).
  A set can trigger the table to grow, which allocates a new internal
  buffer; reassigning is what carries that new buffer back into your
  variable. If you forget to reassign, small maps will often *appear* to
  work anyway (since nothing grew yet) and then mysteriously stop working
  once they cross the growth threshold — always reassign to be safe.
- **`y.map.delete`** — do **not** reassign. It returns a `bool` (whether
  the key existed), not the map. `y.map.delete(m, k)` as a bare statement
  is correct and already mutates `m`; writing `m = y.map.delete(m, k)`
  will overwrite your map variable with `true`/`false`.

### Notes

- Available in the tree-walking interpreter, bytecode VM, and C11 backend (`--backend c`). Not yet supported in direct x86-64 (`ys -c`).
- `y.len(m)` also works on maps (in addition to `y.map.len(m)`).
- Load factor is capped at 70%; the table doubles in size automatically.

## 47. Binary Buffers: `y.buf.*`

Contiguous byte arrays (`uint8_t`) supported in the interpreter, VM, and C11 backend (`--backend c`).

```yolish
let b = y.buf.from_str("megh")
y.buf.set(b, 0, 77)              -- 'M'
y.println(y.buf.to_str(b))       -- "Megh"
y.println(y.buf.len(b))          -- 4
```

| Function | Description |
|---|---|
| `y.buf.new(n)` | Allocate a zero-initialized `n`-byte buffer |
| `y.buf.len(b)` | Byte length (also `y.len(b)`) |
| `y.buf.get(b, i)` | Read byte at index `i` as `int` (`0..255`) |
| `y.buf.set(b, i, val)` | Write `val & 0xFF` at index `i` |
| `y.buf.from_str(s)` | Create buffer from string bytes |
| `y.buf.to_str(b)` | Convert buffer bytes to string |

## 48. Tensors: `y.tensor.*`

Contiguous `float32` vector/matrix storage for numerical and ML workloads (interpreter, VM, and C11 backend).

```yolish
let a = y.tensor.from_array([1.0, 2.0, -3.0, 4.0])
let r = y.tensor.relu(a)
y.println(y.tensor.sum(r))       -- 7.0

let m1 = y.tensor.from_array([1.0, 2.0, 3.0, 4.0])
let m2 = y.tensor.from_array([5.0, 6.0, 7.0, 8.0])
let p = y.tensor.matmul(m1, m2, 2, 2, 2)
y.println(y.tensor.get(p, 3))    -- 50.0
```

| Function | Description |
|---|---|
| `y.tensor.new(n)` | Allocate zero-filled `float32` tensor of length `n` |
| `y.tensor.from_array(arr)` | Create tensor from numeric array |
| `y.tensor.len(t)` | Element count (also `y.len(t)`) |
| `y.tensor.get(t, i)` | Read element `i` as `float` |
| `y.tensor.set(t, i, v)` | Write element `i` |
| `y.tensor.dot(a, b)` | Dot product of two tensors |
| `y.tensor.add(a, b)` | Element-wise sum returning a new tensor |
| `y.tensor.scale(t, s)` | Multiply all elements by scalar `s` |
| `y.tensor.relu(t)` | Element-wise `max(0, x)` |
| `y.tensor.sum(t)` | Sum of all elements |
| `y.tensor.softmax(t)` | Softmax normalization across elements |
| `y.tensor.matmul(a, b, m, k, n)` | Matrix multiply `a (m x k)` by `b (k x n)` |
