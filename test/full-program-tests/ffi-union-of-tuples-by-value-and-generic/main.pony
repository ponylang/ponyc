// C gets and returns a pointer to a boxed tuple for a union of tuples that Pony
// stores in place. A call with a `\by_value\` declaration goes through a C
// function that ponyc makes, and returns the pointer too. In Generic, a type
// argument gives the union.

use @save[None](t: ((C ref, U64, U64) | (C val, U64, U64)))
use @saved[((C ref, U64, U64) | (C val, U64, U64))](s: Shift \by_value\)
use @union_first[U64](count: I32, ...)

struct Shift
  var by: U64 = 0
  new create(by': U64) => by = by'

class C
  let n: U64
  new create(n': U64) => n = n'

primitive Generic[A: Any #read, B: Any #read]
  fun first(t: (A | B)): U64 => @union_first(I32(1), t)

actor Main
  new create(env: Env) =>
    let t: ((C ref, U64, U64) | (C val, U64, U64)) = (C(3), 11, 22)
    @save(t)
    match @saved(Shift(1))
    | (let c: C box, let a: U64, let b: U64) =>
      env.out.print(c.n.string() + " " + a.string() + " " + b.string())
    end
    env.out.print(
      Generic[(C ref, U64, U64), (C val, U64, U64)].first((C(4), 5, 6))
        .string())
