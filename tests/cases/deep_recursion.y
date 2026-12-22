-- 3000 nested calls used to segfault the interpreter at ~500
fn total(n) {
  if n == 0 { return 0 }
  return n + total(n - 1)
}
y.println(total(3000))
