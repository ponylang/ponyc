// A struct isn't a subtype of `Any`, so neither is a tuple that holds one.
struct S
  var d: U64 = 0

actor Sink
  be take(a: Any val) => None

actor Main
  new create(env: Env) =>
    Sink.take((recover val S end, U64(3)))
