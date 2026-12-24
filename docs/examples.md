# Examples & Quick Reference

## 30. Full Example Programs

### FizzBuzz

```yolish
for i in 1..101 {
    if i % 15 == 0      { y.println("FizzBuzz") }
    else if i % 3 == 0  { y.println("Fizz") }
    else if i % 5 == 0  { y.println("Buzz") }
    else                 { y.println(i) }
}
```

### Fibonacci

```yolish
fn fib(n) {
    if n <= 1 { return n }
    return fib(n-1) + fib(n-2)
}

for i in 0..10 {
    y.print(fib(i))
    y.print(" ")
}
y.println("")
-- 0 1 1 2 3 5 8 13 21 34
```

### Stack struct

```yolish
struct Stack { items }
impl Stack {
    fn push(self, val) {
        y.push(self.items, val)
        return self
    }
    fn pop(self)  { return y.pop(self.items) }
    fn size(self) { return y.len(self.items) }
    fn peek(self) { return self.items[self.size() - 1] }
}

let s = Stack { items: [] }
s.push(1).push(2).push(3)
y.println(s.size())    -- 3
y.println(s.peek())    -- 3
y.println(s.pop())     -- 3
y.println(s.size())    -- 2
```

### Array pipeline

```yolish
-- sum of squares of odd numbers from 1 to 10
let result = y.reduce(
    y.map(
        y.filter(y.range(1, 11), fn(x){ return x % 2 == 1 }),
        fn(x){ return x * x }
    ),
    fn(acc, x){ return acc + x },
    0
)
y.println(result)    -- 165
```

### Error handling with error objects

```yolish
fn safe_divide(a, b) {
    if b == 0 { throw y.error("division by zero", 400) }
    return a / b
}

try {
    y.println(safe_divide(10, 2))     -- 5
    y.println(safe_divide(10, 0))
} catch(e) {
    y.println("Error " + y.str(e.code) + ": " + e.message)
}
-- Error 400: division by zero
```

### Module usage

```yolish
-- mathlib.y
fn square(x) { return x * x }
fn cube(x)   { return x * x * x }
```

```yolish
-- main.y
import "mathlib.y" as math
y.println(math.square(5))    -- 25
y.println(math.cube(3))      -- 27
```

---

## 31. Quick Reference

```yolish
-- Variables
let x = 10
var y2 = 20

-- if / else if / else
if x > 5 { ... } else if x == 5 { ... } else { ... }

-- loops
while i < 10 { i = i + 1 }
for i in 0..10 { ... }
for item in arr { ... }
for ch in "str" { ... }

-- break / continue
while true { if done { break } if skip { continue } }

-- match
match x {
    1       => "one"
    2..5    => "two to four"
    "hello" => "greeting"
    true    => "yes"
    n if n > 100 => "big"
    _       => "default"
}

-- functions
fn add(a, b) { return a + b }
let r = add(3, 4)

-- closures
let double = fn(x) { return x * 2 }
fn make_adder(n) { return fn(x) { return x + n } }

-- arrays
let arr = [1, 2, 3]
arr[0]                y.len(arr)
y.push(arr, 4)        y.pop(arr)
y.array.slice(arr, 1, 3)

-- structs
struct Point { x, y }
let p = Point { x: 1, y: 2 }
p.x

-- impl methods
impl Point {
    fn to_str(self) { return "{self.x},{self.y}" }
}
p.to_str()

-- strings
y.upper(s)   y.lower(s)   y.trim(s)   y.reverse(s)
y.substr(s, 0, 5)          y.contains(s, "hi")
y.split(s, ",")             y.join(arr, ", ")
y.replace(s, "old", "new")  y.repeat(s, 3)
y.format(r"{0} is {1}", name, age)
"Hello {name}, age {age}!"   -- interpolation

-- capabilities
let f = cap.open("/file", 1)
cap.read(f)    cap.write(f, data)    cap.close(f)

-- import
import "utils.y" as util
util.greet("Diaz")

-- try / catch / throw
try { throw "oops" } catch(e) { y.println(e) }
try { throw y.error("fail", 500) } catch(e) { y.println(e.message) }

-- types
y.typeof(42)         -- "int"
y.is_str("hi")       -- true
y.str(42)    y.int("5")    y.float("3.14")    y.bool("true")

-- higher-order
y.map(arr, fn(x) { return x * 2 })
y.filter(arr, fn(x) { return x % 2 == 0 })
y.reduce(arr, fn(acc, x) { return acc + x }, 0)
y.sort(arr)    y.range(0, 10)    y.sum(arr)

-- y.math
y.math.sqrt(144)    y.math.pow(2, 10)    y.math.pi
y.math.min(a, b)    y.math.max(a, b)    y.math.clamp(v, lo, hi)
y.math.floor(n)     y.math.ceil(n)      y.math.sign(n)

-- y.string
y.string.pad_left(s, 10)    y.string.pad_right(s, 10)
y.string.starts_with(s, p)  y.string.ends_with(s, p)

-- y.array
y.array.find(arr, fn)       y.array.contains(arr, v)
y.array.index_of(arr, v)    y.array.join(arr, ", ")

-- native compiler
ys -c file.y
ys -c file.y --target linux|windows|macos
```

---

*Release history: see [CHANGELOG.md](../CHANGELOG.md)*  
*Build instructions: see [BUILD.md](../BUILD.md)*
