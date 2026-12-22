-- integer arithmetic wraps (defined behaviour) instead of invoking C undefined behaviour
y.println(9223372036854775807 + 1)
y.println(-9223372036854775807 - 1)
y.println((-9223372036854775807 - 1) / -1)
y.println((-9223372036854775807 - 1) % -1)
y.println(1 << 100)
y.println(1 >> 100)
y.println(99999999999999999999999999999)
