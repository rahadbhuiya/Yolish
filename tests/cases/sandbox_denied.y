-- tiers: interp vm
-- flags: --sandbox
-- with --sandbox, I/O builtins are denied and y.grant cannot grant them
fn attempt(tag, op) {
  try {
    op()
    y.println(tag + " allowed")
  } catch(e) {
    y.println(tag + " denied")
  }
}
attempt("fs.read", fn() { return y.fs.read("/etc/hostname") })
attempt("spawn", fn() { return process.spawn("echo hi") })
attempt("grant", fn() { return y.grant("fs.read") })
attempt("fs.read again", fn() { return y.fs.read("/etc/hostname") })
y.println(y.math.sqrt(16))
