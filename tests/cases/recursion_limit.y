-- tiers: interp
-- infinite recursion becomes a catchable error instead of a segfault
fn forever(n) {
  return forever(n + 1)
}
try {
  forever(0)
} catch(e) {
  y.println("caught: " + e)
}
y.println("still alive")
