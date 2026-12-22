-- huge allocations are refused with a catchable error instead of aborting the process
fn run() {
  try {
    y.println(y.len(y.range(0, 100000000000)))
  } catch(e) {
    y.println("range: " + e)
  }
  try {
    y.println(y.len(y.repeat("abc", 4000000000)))
  } catch(e) {
    y.println("repeat: " + e)
  }
  y.println(y.len(y.range(0, 1000)))
  y.println(y.len(y.repeat("ab", 5)))
}
run()
