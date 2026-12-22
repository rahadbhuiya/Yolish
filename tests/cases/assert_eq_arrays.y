-- tiers: interp
-- assert_eq used to treat any two arrays as equal
assert_eq([1, 2, 3], [1, 2, 3])
assert_eq(1.5, 1.5)
assert_eq("a", "a")
try {
  assert_eq([1, 2, 3], [1, 2, 4])
  y.println("BUG: arrays compared equal")
} catch(e) {
  y.println("caught mismatch")
}
try {
  assert_eq(1.5, 1.2)
  y.println("BUG: floats compared equal")
} catch(e) {
  y.println("caught float mismatch")
}
