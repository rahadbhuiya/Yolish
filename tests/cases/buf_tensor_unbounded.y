let long_text = y.repeat("x", 10000)
let interp = "len={y.len(long_text)}"
y.println(interp)
let j = y.json.stringify(long_text)
y.println(y.len(j))
let p = y.json.parse(j)
y.println(y.len(p))

let b = y.buf.from_str("hello")
y.buf.set(b, 0, 72)
y.println(y.buf.to_str(b))
y.println(y.len(b))

let t1 = y.tensor.from_array([1.0, 2.0, -3.0, 4.0])
let t2 = y.tensor.from_array([2.0, 0.5, 1.0, 0.25])
y.println(y.tensor.dot(t1, t2))
let r = y.tensor.relu(t1)
y.println(y.tensor.sum(r))

let m1 = y.tensor.from_array([1.0, 2.0, 3.0, 4.0])
let m2 = y.tensor.from_array([5.0, 6.0, 7.0, 8.0])
let prod = y.tensor.matmul(m1, m2, 2, 2, 2)
y.println(y.tensor.get(prod, 0))
y.println(y.tensor.get(prod, 3))

let sm = y.tensor.softmax(y.tensor.from_array([1.0, 1.0]))
y.println(y.tensor.sum(sm))
