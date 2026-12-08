-- Yolish Milestone 2 Demo: spawn, chan, and or-fallback

-- 1. Ergonomic safe guarding (val or fallback, val or return)
let port = y.env.get("YOLISH_NONEXISTENT_PORT") or 8080
assert(port == 8080)

fn read_or_default(flag) {
    let val = flag or return "early_fallback"
    return "got:" + val
}
assert(read_or_default(nil) == "early_fallback")
assert(read_or_default("ok") == "got:ok")

-- 2. Thread-safe channels + spawn { ... } concurrency
let ch = chan.new(4)
spawn {
    let i = 1
    while (i <= 5) {
        ch.send(i * 10)
        i = i + 1
    }
    ch.close()
}

let sum = 0
let v = ch.recv()
while (v != nil) {
    sum = sum + v
    v = ch.recv()
}
assert(sum == 150)

let str_ch = chan.new()
spawn {
    str_ch.send("hello-from-worker")
}
assert(str_ch.recv() == "hello-from-worker")

println("spawn + chan + or-fallback verified! sum = " + str(sum))
