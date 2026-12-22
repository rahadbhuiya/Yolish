-- struct field names must survive creating many structs (the name pool used to wrap around
-- after ~256 instances and silently overwrite the names of earlier structs)
struct P { x, y }
struct Q { a, b }
let first = P { x: 1, y: 2 }
var i = 0
while i < 600 {
  let t = P { x: i, y: i }
  i = i + 1
}
let q = Q { a: 5, b: 6 }
y.println(first.x)
y.println(first.y)
y.println(q.a)
y.println(q.b)
