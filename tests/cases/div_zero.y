-- division / modulo by zero is a catchable error, not a silent 0
fn attempt(tag, op) {
  try {
    y.println(tag + " -> " + y.str(op()))
  } catch(e) {
    y.println(tag + " caught: " + e)
  }
}
attempt("int div", fn() { return 1 / 0 })
attempt("int mod", fn() { return 5 % 0 })
attempt("float div", fn() { return 1.0 / 0.0 })
attempt("ok div", fn() { return 7 / 2 })
