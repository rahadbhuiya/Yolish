-- Yolish Micro HTTP Server Demo & Verification (v2.49)

let payload = y.map.new()
y.map.set(payload, "status", "ok")
y.map.set(payload, "engine", "yolish")
y.map.set(payload, "port", 18080)

let jresp = y.http.json(payload)
assert(y.map.get(jresp, "status") == 200)
assert(y.map.get(jresp, "content_type") == "application/json")
println("JSON body: " + y.map.get(jresp, "body"))

let tresp = y.http.text("hello from yolish", 201)
assert(y.map.get(tresp, "status") == 201)
assert(y.map.get(tresp, "body") == "hello from yolish")

let hresp = y.http.html("<h1>Yolish HTTP</h1>")
assert(y.map.get(hresp, "content_type") == "text/html; charset=utf-8")

println("y.http response helpers verified!")
