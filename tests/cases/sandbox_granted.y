-- tiers: interp vm
-- flags: --sandbox --grant fs.read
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
