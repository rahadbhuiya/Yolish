-- rc: 1
-- an uncaught throw prints to stderr and fails the run
y.println("before")
throw "boom"
y.println("never printed")
