-- flags: --sandbox --grant process.spawn
let out = process.spawn_exec("echo", ["hello; echo injected"])
y.println(y.trim(out))
