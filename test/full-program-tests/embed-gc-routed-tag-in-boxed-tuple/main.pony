// Main sends a tag reference to C inside a tuple, in a union that holds the
// tuple boxed. C is embedded at the start of S, so it can share S's address.
// The trace of the tuple's element falls back to the whole union, which must
// still be traced as a type that can share an address. A wrong trace trips the
// pony_assert in pony_traceunknown (trace.c).
class C
  var x: U64 = 1

  new create() =>
    None

class D
  var y: U64 = 2

  new create() =>
    None

struct S
  embed c: C = C
  var d: U64 = 3

  new create() =>
    None

actor Receiver
  be take(v: (None | (U64, (C tag | D tag)))) =>
    match v
    | (let n: U64, _) => None
    end

actor Main
  new create(env: Env) =>
    let s = S
    env.out.print(s.d.string())
    let r = Receiver
    let c: C tag = C
    r.take((U64(7), c))
