# Yolish Language Reference

## 1. Variables

```yolish
let x = 42          -- immutable: cannot be reassigned
var count = 0       -- mutable: can be reassigned
```

Optional type annotation (does not change behaviour):

```yolish
let name: str   = "Diaz"
let age:  int   = 22
let pi:   float = 3.14
let on:   bool  = true
```

Reassignment (`var` only):

```yolish
var i = 0
i = i + 1
```

---

## 2. Types

| Type | Literal | Notes |
|------|---------|-------|
| `int` | `42`, `-7` | 64-bit signed integer |
| `float` | `3.14`, `-0.5` | IEEE 754 double precision (~15 significant digits) |
| `str` | `"hello"` | Heap-allocated, GC-tracked. Escapes: `\n` `\t` `\\` `\"` |
| `bool` | `true`, `false` | |
| `array` | `[1, 2, 3]` | Dynamic, mixed types allowed. Max 1024 elements |
| `struct` | `Point { x: 1, y: 2 }` | User-defined |
| `nil` | (none) | Zero value, unset variable |

---

## 3. Operators

### Arithmetic

```yolish
let a = 10 + 3    -- 13
let b = 10 - 3    -- 7
let c = 10 * 3    -- 30
let d = 10 / 3    -- 3  (integer division for ints)
let e = 10 % 3    -- 1
```

### Comparison

```yolish
x == y    x != y
x <  y    x >  y
x <= y    x >= y
```

### Logical

```yolish
a && b    -- and
a || b    -- or
!a        -- not
```

### String concatenation

```yolish
let s = "Hello" + ", " + "world"
```

### Range

```yolish
0..10    -- inclusive start, exclusive end (used in for loops and match)
```

---

## 4. Control Flow

### if / else if / else

```yolish
if score >= 90 {
    y.println("A")
} else if score >= 80 {
    y.println("B")
} else if score >= 70 {
    y.println("C")
} else {
    y.println("F")
}
```

`if` is also an expression:

```yolish
let label = if x > 0 { "positive" } else { "non-positive" }
```

---

## 5. Loops

### while

```yolish
var i = 0
while i < 5 {
    y.print(i)
    i = i + 1
}
```

### for: range

```yolish
for i in 0..10 {
    y.print(i)    -- 0 1 2 3 4 5 6 7 8 9
}
```

### for: array

```yolish
let arr = [10, 20, 30]
for item in arr {
    y.println(item)
}

-- with index using range
for i in 0..y.len(arr) {
    y.println(arr[i])
}
```

### for: string characters

```yolish
for ch in "hello" {
    y.print(ch)
    y.print("-")
}
-- output: h-e-l-l-o-
```

### break

Exits the innermost loop immediately.

```yolish
for n in 0..100 {
    if n * n > 50 { break }
    y.print(n)    -- 0 1 2 3 4 5 6 7
}
```

```yolish
var i = 0
while i < 10 {
    if i == 5 { break }
    y.print(i)
    i = i + 1
}
-- prints: 0 1 2 3 4
```

### continue

Skips the rest of the current iteration and moves to the next.

```yolish
for n in 1..11 {
    if n % 2 == 0 { continue }
    y.print(n)    -- 1 3 5 7 9
}
```

```yolish
for w in ["a", "skip", "b", "skip", "c"] {
    if w == "skip" { continue }
    y.println(w)    -- a, b, c
}
```

### Nested loops

`break` and `continue` only affect the **innermost** loop:

```yolish
for i in 0..3 {
    for j in 0..5 {
        if j == 3 { break }    -- only exits inner loop
        y.print(j)
    }
    y.print("|")
}
-- 012|012|012|
```

### Notes

- `break` and `continue` work in `while`, `for item in array`, and `for i in range` loops.
- They do **not** escape function boundaries.
- Using `break` or `continue` outside a loop has no effect.

---

## 6. Match Expressions

`match` is a full expression. It returns a value and can appear anywhere a value is expected.

### Syntax

```yolish
match value {
    pattern1 => expr
    pattern2 => { block }
    _        => expr
}
```

### Integer patterns

```yolish
match code {
    200 => y.println("OK")
    404 => y.println("Not Found")
    500 => y.println("Internal Server Error")
    _   => y.println("Unknown")
}
```

### Range patterns

```yolish
match score {
    100     => y.println("Perfect")
    90..100 => y.println("A")
    80..90  => y.println("B")
    70..80  => y.println("C")
    _       => y.println("F")
}
```

Range is inclusive on the left, exclusive on the right (`90..100` matches 90–99).

### String patterns

```yolish
match lang {
    "Yolish" => y.println("capability-aware OS language")
    "C"      => y.println("systems language")
    "Python" => y.println("scripting language")
    _        => y.println("unknown")
}
```

### Bool patterns

```yolish
match flag {
    true  => y.println("enabled")
    false => y.println("disabled")
}
```

### Block body

```yolish
match x {
    1 => {
        y.println("one")
        y.println("confirmed")
    }
    _ => y.println("other")
}
```

### Match as expression

```yolish
-- direct assignment
let label = match status {
    200 => "OK"
    404 => "Not Found"
    _   => "Unknown"
}

-- in function return
fn grade(score) {
    return match score {
        90..100 => "A"
        80..90  => "B"
        70..80  => "C"
        _       => "F"
    }
}

-- nested match
let result = match a {
    1 => match b { 3 => "1-3"  _ => "1-x" }
    _ => "other"
}
```

### Match guards

Add `if <condition>` after a pattern. The arm only matches if the pattern matches **and** the guard is true:

```yolish
fn classify(n) {
    return match n {
        0            => "zero"
        n if n < 0   => "negative"
        n if n < 10  => "small"
        n if n < 100 => "medium"
        _            => "large"
    }
}
y.println(classify(-5))    -- "negative"
y.println(classify(7))     -- "small"
```

### Pattern binding

A bare identifier as a pattern always matches and binds the subject to that name inside the guard and body:

```yolish
fn fizzbuzz(n) {
    return match n {
        n if n % 15 == 0 => "FizzBuzz"
        n if n % 3  == 0 => "Fizz"
        n if n % 5  == 0 => "Buzz"
        n                => y.str(n)
    }
}
```

The binding name is only visible inside that arm. It does not leak out.

### Notes

- Arms are evaluated in order; first match wins.
- Up to 16 arms per match expression.
- If no arm matches and there is no `_`, returns `nil`.
- Guards are only evaluated if the pattern matches.

---

## 7. Functions

### Definition

```yolish
fn add(a, b) {
    return a + b
}
```

Optional return type annotation (documentation only, not enforced):

```yolish
fn multiply(a, b) -> int {
    return a * b
}
```

### Call

```yolish
let result = add(10, 20)
```

### Recursion

```yolish
fn factorial(n) {
    if n <= 1 { return 1 }
    return n * factorial(n - 1)
}
```

### Notes

- Max 8 parameters per function.
- `return` exits immediately at any depth.
- Functions are first-class values. They can be stored in variables and passed as arguments.

---

## 8. Closures and First-Class Functions

Functions are first-class values in Yolish. They can be stored in variables, passed as arguments, and returned from other functions.

### Anonymous functions

```yolish
let double = fn(x) { return x * 2 }
y.println(double(5))    -- 10
```

### Pass as argument

```yolish
fn apply(f, x) { return f(x) }
y.println(apply(double, 7))    -- 14
```

### Closures: capture environment

```yolish
fn make_adder(n) {
    return fn(x) { return x + n }    -- captures n
}

let add5  = make_adder(5)
let add10 = make_adder(10)
y.println(add5(3))     -- 8
y.println(add10(3))    -- 13
```

### Higher-order builtins

| Function | Description |
|----------|-------------|
| `y.map(arr, fn)` | Apply fn to each element, return new array |
| `y.filter(arr, fn)` | Keep elements where fn returns true |
| `y.reduce(arr, fn, init)` | Fold array to single value |
| `y.each(arr, fn)` | Run fn for side effects |

```yolish
let nums = [1, 2, 3, 4, 5]
y.map(nums, fn(x) { return x * 2 })              -- [2, 4, 6, 8, 10]
y.filter(nums, fn(x) { return x % 2 == 0 })      -- [2, 4]
y.reduce(nums, fn(acc, x) { return acc + x }, 0) -- 15
y.each(nums, fn(x) { y.print(x)  y.print(" ") })
```

---

## 9. Arrays

`y.push` and `y.pop` always return a **new array**; the original is never mutated.
Arrays use capacity-doubling internally (v2.3), so repeated pushes are O(1) amortized.

```yolish
let a = [1, 2, 3]
let b = y.push(a, 4)
y.println(y.len(a))   -- 3  (a is unchanged)
y.println(y.len(b))   -- 4
```

**Strings have no size limit (v2.4).** They are heap-allocated and
garbage-collected, so file contents, JSON payloads, and large concatenations
all work without truncation, both as literals in source code and as
values built at runtime.

```yolish
let big = "x" * 1   -- conceptually: any length works
let s = y.fs.read("large_file.txt")   -- no truncation, however large the file is
```


### Create

```yolish
let arr = [10, 20, 30, 40, 50]
```

### Read

```yolish
y.print(arr[0])    -- 10
y.print(arr[2])    -- 30
```

### Write

```yolish
arr[1] = 99
```

### Length

```yolish
y.print(y.len(arr))    -- 5
```

### Iterate

```yolish
for item in arr {
    y.print(item)
}
```

### Push / Pop

```yolish
y.push(arr, 60)    -- append
y.pop(arr)         -- remove and return last element
```

### Slice

```yolish
y.array.slice(arr, 1, 3)    -- elements at index 1 and 2
```

### Notes

- Max 1024 elements per array literal (v2.3).
- Element types can be mixed.

---

## 10. Structs

### Define

```yolish
struct Point  { x, y }
struct Person { name, age }
```

### Instantiate

```yolish
let p      = Point  { x: 10, y: 20 }
let person = Person { name: "Diaz", age: 22 }
```

### Field access

```yolish
y.print(p.x)           -- 10
y.print(person.name)   -- Diaz
```

### Structs in functions

```yolish
fn make_point(px, py) {
    return Point { x: px, y: py }
}
let p2 = make_point(5, 15)
```

### Notes

- Struct names must start with an uppercase letter.
- Max 8 fields per struct.
- Field values can be any type including other structs.

---

## 11. Impl: Struct Methods

Use `impl StructName { }` to attach methods to a struct. The first parameter must be `self`.

```yolish
struct Point { x, y }

impl Point {
    fn distance(self) {
        return y.math.sqrt(self.x * self.x + self.y * self.y)
    }
    fn scale(self, factor) {
        return Point { x: self.x * factor, y: self.y * factor }
    }
    fn to_str(self) {
        return y.format(r"Point({0}, {1})", self.x, self.y)
    }
}

let p = Point { x: 3, y: 4 }
y.println(p.distance())          -- 5
y.println(p.scale(2).to_str())   -- Point(6, 8)
```

### Method chaining

```yolish
struct Counter { value }
impl Counter {
    fn inc(self)    { return Counter { value: self.value + 1 } }
    fn add(self, n) { return Counter { value: self.value + n } }
    fn get(self)    { return self.value }
}

let c = Counter { value: 0 }
y.println(c.inc().inc().add(5).get())    -- 7
```

### Notes

- `self` is a **copy** of the struct (value type). Return a new struct to represent mutation.
- Put all methods for a struct in a single `impl` block.
- Methods are resolved by struct name at runtime.

---

## 15. Multiline and Raw Strings

### Multiline (backtick)

Use `` ` `` to write strings that span multiple lines. Newlines are included literally. `{expr}` interpolation works normally.

```yolish
let name = "Diaz"
let banner = `Hello {name}!
Welcome to Yolish.
Have a great day.`
y.println(banner)
```

```yolish
fn sql_query(table, limit) {
    return `SELECT *
FROM {table}
WHERE active = 1
LIMIT {limit}`
}
```

### Raw strings

Prefix with `r` to disable both escape sequences and `{expr}` interpolation. Everything is taken literally.

```yolish
let path = r"C:\Users\Diaz\file.txt"
y.println(path)    -- C:\Users\Diaz\file.txt

let pat = r"\d+\.\d+"
y.println(pat)     -- \d+\.\d+

let tmpl = r"Dear {name}, code {0}"
y.println(tmpl)    -- Dear {name}, code {0}  (no substitution)
```

Raw strings are the recommended way to write `y.format` templates:

```yolish
y.println(y.format(r"Hello {0}! You have {1} messages.", "Diaz", 5))
```

### String syntax summary

| Syntax | Newlines | `\n` `\t` escapes | `{expr}` interpolation |
|--------|----------|-------------------|------------------------|
| `"..."` | `\n` only | Yes | Yes |
| `` `...` `` | literal | No | Yes |
| `r"..."` | `\n` only | No | No |

---

## 18. Import / Modules

### Simple import (shared env)

```yolish
import "mathlib.y"

fn main() {
    y.print(square(7))    -- calls fn defined in mathlib.y
}
```

### Named import (isolated namespace)

```yolish
-- utils.y
fn greet(name) { return "Hello, {name}!" }
fn double(n)   { return n * 2 }
```

```yolish
-- main.y
import "utils.y" as util

fn main() {
    y.println(util.greet("Diaz"))    -- Hello, Diaz!
    y.println(util.double(21))       -- 42
}
```

### Notes

- Path is relative to the importing file's directory.
- `import "file.y" as name` runs in an isolated env, so symbols do not pollute the caller.
- `import "file.y"` (without `as`) shares the caller's env.
- Circular imports are not detected; avoid them manually.

---

## 20. Error Handling

### throw

Raises an error. Execution stops and unwinds to the nearest `catch`.

```yolish
throw "division by zero"
throw "invalid input"
throw y.error("not found", 404)    -- structured error object
```

### try / catch

```yolish
try {
    -- code that might throw
} catch(e) {
    -- e is the thrown value (string or error object)
    y.println("error: " + y.str(e))
}
```

`catch` without a variable is also valid:

```yolish
try {
    throw "oops"
} catch {
    y.println("something went wrong")
}
```

### Example

```yolish
fn divide(a, b) {
    if b == 0 { throw "division by zero" }
    return a / b
}

fn safe_divide(a, b) {
    try {
        return divide(a, b)
    } catch(e) {
        y.print("caught: ")
        y.println(e)
        return -1
    }
}

y.println(safe_divide(10, 2))    -- 5
y.println(safe_divide(10, 0))    -- caught: division by zero / -1
```

### Notes

- `throw` accepts any value (string, int, error object).
- Uncaught throws propagate up through function calls.
- `throw` inside a `for` or `while` loop works correctly, unwinding to the nearest `try`.

---

## 21. Type System

### y.typeof

```yolish
y.typeof(42)               -- "int"
y.typeof(3.14)             -- "float"
y.typeof("hello")          -- "str"
y.typeof(true)             -- "bool"
y.typeof([1,2,3])          -- "array"
y.typeof(fn(x){return x})  -- "fn"
y.typeof(nil)              -- "nil"
```

### Type check predicates

| Function | Returns |
|----------|---------|
| `y.is_int(v)` | true if int |
| `y.is_float(v)` | true if float |
| `y.is_str(v)` | true if str |
| `y.is_bool(v)` | true if bool |
| `y.is_array(v)` | true if array |
| `y.is_fn(v)` | true if function |
| `y.is_nil(v)` | true if nil |
| `y.is_err(v)` | true if error object |

### Example

```yolish
fn print_typed(v) {
    match y.typeof(v) {
        "int"   => { y.print("int: ")   y.println(v) }
        "str"   => { y.print("str: ")   y.println(v) }
        "array" => { y.print("array: ") y.println(v) }
        _       => { y.print("other: ") y.println(v) }
    }
}
```

---

## 22. String Interpolation

Embed expressions directly inside string literals using `{expr}` syntax.

```yolish
let name = "Diaz"
let age  = 22
y.println("Hello {name}!")                      -- Hello Diaz!
y.println("You are {age} years old.")           -- You are 22 years old.
y.println("Next year: {age + 1}")               -- Next year: 23
y.println("Array has {y.len(arr)} elements.")
y.println("Upper: {y.upper(name)}")             -- Upper: DIAZ
```

Any valid Yolish expression works inside `{}`. Use `\{` for a literal brace.

---

## 23. Error Objects

`y.error(message, code)` creates a structured error value with `.message` and `.code` fields.

```yolish
fn divide(a, b) {
    if b == 0 {
        throw y.error("division by zero", 400)
    }
    return a / b
}

try {
    y.println(divide(10, 0))
} catch(e) {
    y.println(e.message)    -- division by zero
    y.println(e.code)       -- 400
}
```

You can also throw plain strings:

```yolish
throw "something went wrong"    -- catch(e): e is a string
throw y.error("msg", 500)       -- catch(e): e is a struct with .message and .code
```

---

## 27. Comments

```yolish
-- This is a single-line comment
let x = 10    -- inline comment
```

Multi-line block comments:

```yolish
--[
   This is a multi-line comment.
   Everything here is ignored.
   Useful for disabling blocks of code.
]--
```

---

## 32. Enums

Enums define a fixed set of named values. Each variant is an integer under the hood
but prints with its qualified name.

```yolish
enum Direction { North  South  East  West }
enum Status    { Loading  Ready  Error  Done }
enum HttpMethod { GET  POST  PUT  DELETE }
```

**Access variants** using `EnumName.Variant`:
```yolish
let dir = Direction.South
y.println(dir)            -- Direction.South
```

**Match on enum values:**
```yolish
match dir {
    Direction.North => y.println("Heading North")
    Direction.South => y.println("Heading South")
    Direction.East  => y.println("Heading East")
    Direction.West  => y.println("Heading West")
}
```

**Compare enum values:**
```yolish
let a = Direction.East
let b = Direction.East
y.println(a == b)                    -- true
y.println(a == Direction.West)       -- false
```

---

## 45. Bitwise Operators

```yolish
a & b     -- bitwise AND
a | b     -- bitwise OR
a ^ b     -- bitwise XOR
a << n    -- shift left
a >> n    -- shift right (arithmetic, sign-preserving)
~a        -- bitwise NOT (unary)
```

```yolish
y.println(5 & 3)    -- 1
y.println(5 | 2)    -- 7
y.println(5 ^ 1)    -- 4
y.println(1 << 4)   -- 16
y.println(256 >> 4) -- 16
y.println(~0)       -- -1
```

Operands are coerced to integers. Precedence (highest to lowest binds
tighter): `* / %`  >  `+ -`  >  `<< >>`  >  comparisons  >  `&`  >  `^`
`>` `|`  >  `&&`  >  `||`  — matching C's precedence ordering. Use
parentheses when mixing bitwise and comparison/logical operators in the
same expression if you're not sure, since this differs from some other
languages (e.g. Python).

Supported everywhere: lexer, parser, tree-walking interpreter, bytecode VM,
and C11 backend (`ys -c --backend c`). Not yet supported in direct x86-64 (`ys -c`).

---
