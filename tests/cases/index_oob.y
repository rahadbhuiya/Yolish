-- writing outside an array is an error; reading outside yields nil
fn run() {
  var a = [1, 2, 3]
  y.println(a[10])
  try {
    a[10] = 1
    y.println("no error")
  } catch(e) {
    y.println("caught: " + e)
  }
  try {
    a[-1] = 1
    y.println("no error")
  } catch(e) {
    y.println("caught: " + e)
  }
  a[1] = 99
  y.println(a[1])
}
run()
