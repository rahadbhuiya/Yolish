enum State { Idle, Running, Done }

let nums = [1, 2, 3, 4, 5]
let doubled = y.map(nums, fn(x) { return x * 2 })
let evens = y.filter(doubled, fn(x) { return x > 4 })
let total = y.reduce(evens, fn(acc, x) { return acc + x }, 0)
y.println(total)

let s = State.Running
let code = match s {
    State.Idle => 0,
    State.Running if total == 24 => 200,
    _ => 500
}
y.println(code)
