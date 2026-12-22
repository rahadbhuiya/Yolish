-- tiers: interp
-- `spawn` is a keyword but must still be usable as a field name: process.spawn
let out = process.spawn("echo spawn-ok")
y.println(y.trim(out))
